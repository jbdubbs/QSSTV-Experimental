/**************************************************************************
*   Copyright (C) 2000-2019 by Johan Maes                                 *
*   on4qz@telenet.be                                                      *
*   https://www.qsl.net/o/on4qz                                           *
*                                                                         *
*   This program is free software; you can redistribute it and/or modify  *
*   it under the terms of the GNU General Public License as published by  *
*   the Free Software Foundation; either version 2 of the License, or     *
*   (at your option) any later version.                                   *
*                                                                         *
*   This program is distributed in the hope that it will be useful,       *
*   but WITHOUT ANY WARRANTY; without even the implied warranty of        *
*   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the         *
*   GNU General Public License for more details.                          *
*                                                                         *
*   You should have received a copy of the GNU General Public License     *
*   along with this program; if not, write to the                         *
*   Free Software Foundation, Inc.,                                       *
*   59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.             *
***************************************************************************/
#include "rigcontrol.h"
#include "appglobal.h"

#include "mainwindow.h"
#include "txwidget.h"
#include "sound/soundbase.h"
#include "configparams.h"
#include "dispatcher.h"
#include "dispatch/filedecoder.h"
#include "supportfunctions.h"
#include "serialports.h"
#include "uimode.h"


#include <QMessageBox>
#include <QApplication>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#ifdef Q_OS_ANDROID
#include "androidusb.h"
#include "usbportname.h"
#endif


#ifndef HAMLIB_FILPATHLEN
#define HAMLIB_FILPATHLEN FILPATHLEN
#endif


QList<const rig_caps *> capsList;
bool radiolistLoaded=false;


static const char *notAnswering="CAT Error: the radio does not answer. Check the model, port, baud rate and handshake.";

// what a connection attempt found, carried from the CAT thread to the GUI thread
struct catResult
{
  bool open=false;
  QString error;
  bool canSetFreq=false,canGetFreq=false,canSetMode=false,canSetPTT=false;
  bool frequencyOk=false;
  double frequency=0;
};

// Hamlib repeats a command itself. It is repeated here too only while the radio refuses quickly: after a time-out, trying again
// would multiply the time the commands behind this one wait. \a keepOn says when to go on even then.
template<typename F,typename G> static int catTry(F call,G keepOn)
{
  QElapsedTimer spent;
  spent.start();
  int retcode=-RIG_EINVAL;
  for(int i=0;i<RIGCMDTRIES;i++)
    {
      retcode=call();
      if(retcode==RIG_OK || (spent.elapsed()>1000 && !keepOn())) break;
    }
  return retcode;
}

template<typename F> static int catTry(F call) {return catTry(call,[]{return false;});}

static void catError(int errorCode,const QString &command)
{
  if(!dispatcherPtr) return;
  displayMBoxEvent *stmb=new displayMBoxEvent("Cat interface",QString("Error in connection: %1\n%2").arg(QString(rigerror(errorCode)),command));
  QApplication::postEvent( dispatcherPtr, stmb );
}

// The Hamlib handle and what goes with it. All of it belongs to the CAT thread, except what is marked.
struct catRadio
{
  RIG *rig=nullptr;
  QString usbKey;        // Android: the USB adapter whose CAT bridge Hamlib is talking through (usbportname.h), or empty
  int bridgePtt=0;       // Android: RTS or DTR of that adapter keys the radio (Hamlib has no serial port to set them on): 0 none, 1 RTS, 2 DTR
  int modelNumber=0;
  bool canSetPTT=false;
  QString error;         // why the last connection attempt failed
  std::atomic<int> wanted{0};            // any thread: the generation of the connection asked for last
  std::atomic<bool> maybeKeyed{false};   // any thread: keyed, or asked to and not released since
  std::atomic<bool> offLost{false};      // any thread: a PTT off got no answer and is still owed to the radio
  std::mutex ownerMutex;
  rigControl *owner=nullptr;             // under ownerMutex: where answers go; none once it is shutting down

  ~catRadio() {close();}

  // \a f runs on the GUI thread, unless the rigControl is gone by then
  void answer(std::function<void(rigControl *)> f)
  {
    std::lock_guard<std::mutex> lock(ownerMutex);
    if(rigControl *o=owner) QMetaObject::invokeMethod(o,[o,f]{f(o);},Qt::QueuedConnection);
  }

  // Lets go of the Hamlib handle (and, on Android, of the USB adapter behind it): a handle that is neither closed nor cleaned up
  // keeps the serial port, so after a failed start (wrong model, wrong port) a corrected one found the port busy (#211).
  void close()
  {
    if(rig)
      {
        rig_close(rig); /* close port; harmless when rig_open() did not succeed */
        rig_cleanup(rig); /* if you care about memory */
        rig=nullptr;
      }
#ifdef Q_OS_ANDROID
    if(!usbKey.isEmpty()) androidUsbClose(usbKey);   // the CAT bridge and the adapter
    usbKey.clear();
    bridgePtt=0;
#endif
    canSetPTT=false;
  }

  catResult failed(const QString &why)
  {
    close();
    error=why;
    addToLog(why,LOGALL);
    catResult result;
    result.error=why;
    return result;
  }

  catResult open(const scatParams &cp);
  bool key(bool on,QString &why);
};

catResult catRadio::open(const scatParams &cp)
{
  close();
  error.clear();
  modelNumber=cp.radioModelNumber;
  rig=rig_init(cp.radioModelNumber);
  if(!rig) return failed(QString("Error in connection using radio model %1").arg(cp.radioModel));

  hamlib_port_t *rigport = (hamlib_port_t *)rig_data_pointer(rig, RIG_PTRX_RIGPORT);
  hamlib_port_t *pttport = (hamlib_port_t *)rig_data_pointer(rig, RIG_PTRX_PTTPORT);

  if(QString(rig->caps->mfg_name)=="Icom")
    {
      if(!cp.civAddress.isEmpty())
        {
          rig_set_conf(rig, rig_token_lookup(rig, "civaddr"), cp.civAddress.toLatin1());
        }
    }
  // "Default" keeps what rig_init() took from the radio's capabilities (hardware handshake for many Yaesu radios; on Windows
  // "None" switches the RTS line off, and such a radio then never answers). The other choices replace it.
  if(cp.handshake=="None") rigport->parm.serial.handshake = RIG_HANDSHAKE_NONE;
  else if(cp.handshake=="Hardware") rigport->parm.serial.handshake = RIG_HANDSHAKE_HARDWARE;
  else if(cp.handshake=="XOn/XOff") rigport->parm.serial.handshake = RIG_HANDSHAKE_XONXOFF;
  // PTT by RTS on this port needs the line that hardware handshake would take
  else if(cp.pttType==RIG_PTT_SERIAL_RTS && rigport->parm.serial.handshake==RIG_HANDSHAKE_HARDWARE)
    rigport->parm.serial.handshake = RIG_HANDSHAKE_NONE;
  QString catPath=cp.serialPort;
#ifdef Q_OS_ANDROID
  if(isUsbPortName(catPath))
    {
      // a USB adapter has no device node: Hamlib is given a TCP port that is the adapter (it takes "host:port" for a serial radio).
      // The system's permission for it was asked for by rigControl::init().
      QString why;
      const int parity=(cp.parity=="Even") ? 2 : (cp.parity=="Odd") ? 1 : 0;
      const int flow=(rigport->parm.serial.handshake==RIG_HANDSHAKE_HARDWARE) ? 1 : (rigport->parm.serial.handshake==RIG_HANDSHAKE_XONXOFF) ? 2 : 0;
      const int tcp=androidUsbStartBridge(catPath,cp.baudrate,cp.databits,cp.stopbits>=2 ? 2 : 1,parity,flow,why);
      if(tcp<=0) return failed(QString("CAT Error: the USB adapter %1 cannot be used (%2)").arg(catPath,why));
      usbKey=catPath;
      catPath=QString("127.0.0.1:%1").arg(tcp);
    }
#endif
  if(!catPath.isEmpty())
    {
      strncpy(rigport->pathname,(const char *)catPath.toLatin1().data(),HAMLIB_FILPATHLEN-1);
    }
  rigport->parm.serial.rate = cp.baudrate;
  rigport->parm.serial.data_bits=cp.databits;
  rigport->parm.serial.stop_bits=cp.stopbits;
  if(cp.parity=="Even") rigport->parm.serial.parity= RIG_PARITY_EVEN;
  else if (cp.parity=="Odd") rigport->parm.serial.parity = RIG_PARITY_ODD;
  else  rigport->parm.serial.parity = RIG_PARITY_NONE;
  pttport->type.ptt = cp.pttType;
#ifdef Q_OS_ANDROID
  if(!usbKey.isEmpty() && (cp.pttType==RIG_PTT_SERIAL_RTS || cp.pttType==RIG_PTT_SERIAL_DTR))
    {
      // the lines of the adapter are set by us (Hamlib's are those of a serial port, and the port it has is a TCP one)
      bridgePtt=(cp.pttType==RIG_PTT_SERIAL_RTS) ? 1 : 2;
      pttport->type.ptt=RIG_PTT_NONE;
      androidUsbSetLines(usbKey,bridgePtt==1 ? 0 : -1,bridgePtt==2 ? 0 : -1);   // off until the first transmission
    }
#endif

  addToLog(QString("rigcontrol:init rigport.pathname: %1").arg(rigport->pathname),LOGRIGCTRL);
  const int retcode = rig_open(rig);
  if (retcode != RIG_OK ) return failed(QString("CAT Error: %1").arg(QString(rigerror(retcode))));
  addToLog("rigcontroller successfully opened",LOGRIGCTRL);

  catResult result;
  result.open=true;
  result.canSetFreq=(rig->caps->set_freq != NULL);
  result.canGetFreq=(rig->caps->get_freq != NULL);
  result.canSetMode=(rig->caps->set_mode != NULL);
  // with PTT type None there is nothing to send: Hamlib answers every PTT command with "not available"
  result.canSetPTT=canSetPTT=(bridgePtt!=0) || (pttport->type.ptt != RIG_PTT_NONE &&
          (rig->caps->set_ptt != NULL || pttport->type.ptt == RIG_PTT_SERIAL_DTR || pttport->type.ptt == RIG_PTT_SERIAL_RTS));
  // test if we can contact the transceiver
  if(result.canGetFreq)
    {
      freq_t f=0;
      result.frequencyOk=catTry([&]{return rig_get_freq(rig,RIG_VFO_CURR,&f);})==RIG_OK;
      result.frequency=f;
      // The port opened but the radio says nothing. The connection stays (keying may still work), and initError says so:
      // the Restart CAT button turns red.
      if(!result.frequencyOk)
        {
          result.error=error=notAnswering;
          addToLog(error,LOGALL);
        }
    }
  return result;
}

bool catRadio::key(bool on,QString &why)
{
  if(on) maybeKeyed=true;
  if(!rig)
    {
      if(!on && maybeKeyed) offLost=true;
      why="The radio is not connected (CAT)";
      if(!error.isEmpty()) why+=": "+error;
      why+=".";
      return false;
    }
  if(!canSetPTT)
    {
      why="The chosen radio has no PTT command for the chosen PTT type.";
      return false;
    }
#ifdef Q_OS_ANDROID
  if(bridgePtt!=0)
    {
      if(androidUsbSetLines(usbKey,bridgePtt==1 ? (on ? 1 : 0) : -1,bridgePtt==2 ? (on ? 1 : 0) : -1))
        {
          if(!on) maybeKeyed=false;
          return true;
        }
      why="The USB adapter did not accept the PTT line (RTS or DTR).";
      return false;
    }
#endif
  /* Hamlib will fall back to RIG_PTT_ON if RIG_PTT_ON_DATA is not available in current hamlib configuration */
  const ptt_t ptt=on ? RIG_PTT_ON_DATA : RIG_PTT_OFF;
  // PTT off is tried to the end, a radio left keyed is worse than a wait (nothing but the commands behind it waits)
  const int retcode=catTry([&]{return rig_set_ptt(rig,RIG_VFO_CURR,ptt);},[on]{return !on;});
  if(retcode==RIG_OK)
    {
      if(!on) {maybeKeyed=false; offLost=false;}
      return true;
    }
  // A refusal is an answer, and asking again changes nothing. Anything else: the command may or may not have reached the radio.
  const bool silent=(retcode!=-RIG_ENAVAIL && retcode!=-RIG_ENIMPL && retcode!=-RIG_ERJCTED && retcode!=-RIG_EINVAL);
  const bool owedBefore=offLost;
  if(on) maybeKeyed=silent;
  else offLost=silent;
  why=QString("The radio did not accept the PTT command (%1).").arg(QString(rigerror(retcode)));
  // keying down is reported by activatePTT() in a box that stays; a PTT off once, not again for every attempt that follows
  if(!on && !owedBefore) catError(retcode,"setPTT");
  return false;
}

// what a PTT on waits for
struct pttAnswer
{
  std::mutex mutex;
  std::condition_variable there;
  bool done=false;
  bool ok=false;
  QString error;
};



int collect(const rig_caps *caps,rig_ptr_t)
{
  capsList.append(caps);
  return 1;
}

rigControl::rigControl(int radioIndex):radio(std::make_shared<catRadio>())
{
  rigControlEnabled=false;
  radio->owner=this;
  catParams.configLabel=QString("radio%1").arg(radioIndex);
  rig_set_debug(RIG_DEBUG_NONE);
  getRadioList();
  pttLines=nullptr;
  lastFrequency=0.0;
  xmlModes<<"USB"<<"LSB"<<"FM"<<"AM";
}

rigControl::~rigControl()
{
  shutdown();
  releaseSerialPTT();
  releaseCM108();
}

bool rigControl::idle() const {return queue.idle();}

// Forgets what the radio could do and queues the closing of the connection. The destructor, disable() and init() all end here.
void rigControl::closeRig()
{
  radio->wanted=++generation;
  connectPending=false;
  rigControlEnabled=false;
  frequencyValid=frequencyAsked=frequencyFailed=false;
  releaseCM108();   // the next transmission opens it again, with whatever the settings say by then
  canSetFreq=canGetFreq=canSetMode=canSetPTT=false;
  queue.post(catQueue::ORDINARY,[radio=radio]{radio->close();});
}

void rigControl::init()
{
  if(shutDown) return;
  closeRig();       // a restart begins from nothing, whatever the last start left behind
  initError.clear();
#ifdef Q_OS_ANDROID
  // a USB adapter for the PTT lines: the system's question (may the program use it) is asked now, not when the first picture is
  // being sent
  if(catParams.enableSerialPTT && isUsbPortName(catParams.pttSerialPort) && pttLines==nullptr)
    {
      serialLines *lines=serialLines::create(catParams.pttSerialPort);
      QString why;
      if(lines->open(why))
        {
          pttLines=lines;
          pttOpenPort=catParams.pttSerialPort;
          if(!setSerialPTTLines(false,why))
            {
              addToLog(QString("PTT serial port %1: %2").arg(catParams.pttSerialPort,why),LOGALL);
              releaseSerialPTT();
            }
        }
      else
        {
          addToLog(QString("PTT serial port %1: %2").arg(catParams.pttSerialPort,why),LOGALL);
          delete lines;
        }
    }
  // a CM108 interface: the same, the system's question is asked now
  if(catParams.enableCM108PTT && cm108==nullptr)
    {
      QString why;
      if(!openCM108(why)) addToLog(QString("CM108 PTT: %1").arg(why),LOGALL);
    }
#endif
  if(!catParams.enableCAT)
    {
      emit connectionFinished();
      return;
    }

  const int modelIndex=getRadioModelIndex();
  if(modelIndex<0)
    {
      // not a radio of the list (a name from an older Hamlib in the settings): rig_init(0) makes Hamlib load its backends a second
      // time, and it ends the program ("Hash collision!!! Fatal error!!")
      initError=QString("Error in connection using radio model %1: the radio is not in the list").arg(catParams.radioModel);
      addToLog(initError,LOGALL);
      emit connectionFinished();
      return;
    }
  catParams.radioModelNumber=getModelNumber(modelIndex);
  const int gen=generation;
  connectPending=true;
#ifdef Q_OS_ANDROID
  if(isUsbPortName(catParams.serialPort))
    {
      // the system's question has to be asked from here, the thread that has the window
      QString why;
      const bool allowed=androidUsbAllow(catParams.serialPort,30,why);
      if(gen!=generation) return;   // started again, or switched off, while the question was up
      if(!allowed)
        {
          connectPending=false;
          initError=QString("CAT Error: the USB adapter %1 cannot be used (%2)").arg(catParams.serialPort,why);
          addToLog(initError,LOGALL);
          emit connectionFinished();
          return;
        }
    }
#endif
  queue.post(catQueue::ORDINARY,[radio=radio,cp=catParams,gen]
    {
      if(gen!=radio->wanted) return;   // overtaken by another start
      const catResult result=radio->open(cp);
      radio->answer([gen,result](rigControl *o){o->connectDone(gen,result);});
    });
}

void rigControl::connectDone(int gen,const catResult &result)
{
  if(gen!=generation) return;
  connectPending=false;
  initError=result.error;
  rigControlEnabled=result.open;
  canSetFreq=result.canSetFreq;
  canGetFreq=result.canGetFreq;
  canSetMode=result.canSetMode;
  canSetPTT=result.canSetPTT;
  frequencyValid=result.frequencyOk;
  if(result.frequencyOk) lastFrequency=result.frequency;
  frequencyFailed=result.open && result.canGetFreq && !result.frequencyOk;
  if(frequencyFailed) sinceFailure.start();
  if(result.open && canSetPTT && !pttWanted && radio->offLost) setPTT(false);   // a PTT off that never reached the radio
  else if(!result.open) {sinceFailure.start(); owedSince.start();}
  emit connectionFinished();
}

// While the radio is owed a PTT off, a new connection is made every retryMs and the PTT off sent over it (connectDone()). The old
// connection is not trusted for that: the one to a rigctld that was closed and started again stays dead, and Hamlib goes on
// giving the frequency it remembers over it.
void rigControl::reconnectIfLeftKeyed()
{
  if(connectPending || pttWanted || !catParams.enableCAT || !radio->offLost || queue.pttOffPending()) return;
  if(owedSince.isValid() && owedSince.elapsed()>=retryMs) init();
}

bool rigControl::getFrequency(double &frequency)
{
  if(catParams.enableXMLRPC)
    {
      frequency=xmlIntfPtr->getFrequency();
      return true;
    }

  reconnectIfLeftKeyed();
  if(!rigControlEnabled || !canGetFreq) return false;
  // after a failure the next read waits, and while transmitting there is none: PTT off must not queue behind a read that hangs
  if(!frequencyAsked && !(frequencyFailed && (pttWanted || sinceFailure.elapsed()<retryMs)))
    {
      frequencyAsked=true;
      queue.post(catQueue::POLL,[radio=radio,gen=generation]
        {
          freq_t f=0;
          const bool ok=radio->rig && catTry([&]{return rig_get_freq(radio->rig,RIG_VFO_CURR,&f);})==RIG_OK;
          radio->answer([gen,ok,f](rigControl *o){o->frequencyDone(gen,ok,f);});
        });
    }
  if(!frequencyValid) return false;
  frequency=lastFrequency;
  return true;
}

void rigControl::frequencyDone(int gen,bool ok,double frequency)
{
  if(gen!=generation) return;
  frequencyAsked=false;
  frequencyValid=ok;
  frequencyFailed=!ok;
  if(ok)
    {
      lastFrequency=frequency;
      if(initError==notAnswering) initError.clear();
    }
  else sinceFailure.start();
}

bool rigControl::setFrequency(double frequency)
{
  if(catParams.enableXMLRPC)
    {
      xmlIntfPtr->setFrequency(frequency);
      return true;
    }
  if(!rigControlEnabled || !canSetFreq) return false;
  lastFrequency=frequency;   // shown at once; the next read says what the radio did
  frequencyValid=true;
  queue.post(catQueue::ORDINARY,[radio=radio,frequency]
    {
      if(!radio->rig) return;
      const int retcode=catTry([&]{return rig_set_freq(radio->rig,RIG_VFO_CURR,frequency);});
      if(retcode!=RIG_OK) catError(retcode,"setFrequency");
    });
  return true;
}

void rigControl::disable()
{
  const bool waiting=connectPending;
  closeRig();
  if(waiting) emit connectionFinished();
}

void rigControl::shutdown()
{
  if(shutDown) return;
  closeRig();
  shutDown=true;
  if(!queue.stop(radio->maybeKeyed ? 10000 : 3000)) addToLog("CAT: the radio did not answer in time; not waiting for it",LOGALL);
  std::lock_guard<std::mutex> lock(radio->ownerMutex);
  radio->owner=nullptr;
}

bool rigControl::setMode(QString mode,QString passBand)
{
  QString orgMode;
  int i;
  int pos=-1;
  if(catParams.enableXMLRPC)
    {
      orgMode=xmlIntfPtr->getMode();
      for(i=0;i<xmlModes.count();i++)
        {
          pos=orgMode.indexOf(xmlModes.at(i),Qt::CaseInsensitive);
          if(pos>=0)
            {
              orgMode.replace(xmlModes.at(i),mode);
              break;
            }
        }
      if(pos>=0) xmlIntfPtr->setMode(orgMode);
      return true;
    }

  if(!rigControlEnabled || !canSetMode) return false;
  queue.post(catQueue::ORDINARY,[radio=radio,mode,passBand]
    {
      if(!radio->rig) return;
      const rmode_t rmode=rig_parse_mode(mode.toLatin1().data());
      pbwidth_t pb;
      if(passBand=="Narrow") pb=rig_passband_narrow(radio->rig,rmode);
      else if(passBand=="Wide") pb=rig_passband_wide(radio->rig,rmode);
      else pb=rig_passband_normal(radio->rig,rmode);
      const int retcode=catTry([&]{return rig_set_mode(radio->rig,RIG_VFO_CURR,rmode,pb);});
      if(retcode!=RIG_OK) catError(retcode,"setMode");
    });
  return true;
}


// PTT off is queued and not waited for. PTT on waits, up to pttWaitMs, so that the sound does not start before the radio
// transmits; a radio that answers later is still keyed, and released by the PTT off behind it.
bool rigControl::setPTT(bool on)
{
  pttError.clear();
  pttWanted=on;
  if(!connectPending && (!rigControlEnabled || !canSetPTT)) return false;
  std::shared_ptr<pttAnswer> answer=std::make_shared<pttAnswer>();
  queue.post(on ? catQueue::PTT_ON : catQueue::PTT_OFF,[radio=radio,answer,on]
    {
      QString why;
      const bool ok=radio->key(on,why);
      {
        std::lock_guard<std::mutex> lock(answer->mutex);
        answer->done=true;
        answer->ok=ok;
        answer->error=why;
      }
      answer->there.notify_all();
      // keyed after the wait was over: the light in the status bar still has to come on
      if(on && ok) radio->answer([](rigControl *o){if(o->pttWanted && mainWindowPtr) mainWindowPtr->setPTT(true);});
      if(!on && !ok) radio->answer([](rigControl *o){o->owedSince.start();});
    });
  if(!on) return true;
  std::unique_lock<std::mutex> lock(answer->mutex);
  if(!answer->there.wait_for(lock,std::chrono::milliseconds(pttWaitMs),[&]{return answer->done;}))
    {
      pttError="The radio has not answered the PTT command yet; it may still key up late.";
      return false;
    }
  pttError=answer->error;
  return answer->ok;
}



void rigControl::getRadioList()
{
  if(!radiolistLoaded)
    {
      capsList.clear();
      rig_load_all_backends();
      rig_list_foreach(collect,0);
      std::sort(capsList.begin(),capsList.end(),model_Sort);
      radiolistLoaded=true;
    }
}

bool rigControl::getRadioList(QComboBox *cb)
{
  int i;
  if(capsList.count()==0) return false;
  QStringList sl;
  for (i=0;i<capsList.count();i++)
    {
      QString t;
      t= QString::number(capsList.at(i)->rig_model);
      t=t.rightJustified(5,' ')+" ";
      t+= capsList.at(i)->mfg_name;
      t+=",";
      t+=capsList.at(i)->model_name;
      sl << t;
    }
  cb->addItems(sl);
  return true;
}

int rigControl::getModelNumber(int idx)
{
  if(idx<0) return 0;
  return capsList.at(idx)->rig_model;
}

int rigControl::getRadioModelIndex()
{
  int i;
  QString t=catParams.radioModel;
  t=t.remove(0,5);
  t=t.simplified();
  QStringList sl=t.split(",");
  if(sl.count()==1) sl.append("");
  for(i=0;i<capsList.count();i++)
    {
      if((capsList.at(i)->mfg_name==sl.at(0)) && (capsList.at(i)->model_name==sl.at(1)))
        {
          return i;
        }
    }
  return -1;
}

bool model_Sort(const rig_caps *caps1,const rig_caps *caps2)
{
  if(caps1->mfg_name==caps2->mfg_name)
    {
      if (QString::compare(caps1->model_name,caps2->model_name)<0) return true;
      return false;
    }
  if (QString::compare(caps1->mfg_name,caps2->mfg_name)<0) return true;
  return false;
}

// DTR/RTS are independently configurable as active-high (activeDTR/activeRTS) or
// active-low (nactiveDTR/nactiveRTS) for PTT keying -- rigConfig::checkPTT() keeps each
// pair mutually exclusive in the UI, so at most one of the two is ever set per line.
// A line whose pair is both unset is left untouched, matching the pre-QSerialPort code.
// False when the port refused a line or is not open any more (\a why says it): the lines are only as good as the port,
// which can be unplugged, in use by something else or a port that has no such lines.
bool rigControl::setSerialPTTLines(bool b,QString &why)
{
  if(pttLines==nullptr)
    {
      why="the port is not open";
      return false;
    }
  bool ok=true;
  if(catParams.activeDTR) ok=pttLines->setDtr(b);
  else if(catParams.nactiveDTR) ok=pttLines->setDtr(!b);

  if(ok)
    {
      if(catParams.activeRTS) ok=pttLines->setRts(b);
      else if(catParams.nactiveRTS) ok=pttLines->setRts(!b);
    }
  if(!ok) why=pttLines->lastError();
  return ok;
}

void rigControl::releaseSerialPTT()
{
  delete pttLines;   // closes the port too, if still open
  pttLines=nullptr;
}

// A CM108 is keyed by a GPIO pin: the pin goes low and the device is let go of, so a program that ends or a changed setting never
// leaves the radio keyed.
void rigControl::releaseCM108()
{
  if(cm108==nullptr) return;
  QString why;
  if(cm108->isOpen()) cm108->setGpio(cm108OpenGpio,false,why);
  delete cm108;
  cm108=nullptr;
}

// Opens the CM108 device of the settings, the pin low as the idle state; false with \a why
bool rigControl::openCM108(QString &why)
{
  cm108Ptt *dev=new cm108Ptt;
  if(!dev->open(catParams.cm108Device,why))
    {
      delete dev;
      return false;
    }
  cm108=dev;
  cm108OpenDevice=catParams.cm108Device;
  cm108OpenGpio=catParams.cm108Gpio;
  QString ignored;
  dev->setGpio(cm108OpenGpio,false,ignored);
  return true;
}

void rigControl::activatePTT(bool b)
{
  if(!soundBase::txFileName.isEmpty()) return;   // --encode writes a wav file: never key a radio
  // --batch / --listen only receive: nothing was keyed, so there is nothing to release, and a port that cannot be opened
  // (it is in use by a window, say) would stop behind a message box that nobody can answer (issue #136)
  if(fileDecoderPtr->isBatch()) return;
  // Why the radio cannot be keyed although the setup says it should be (#162). Keying down is where it matters, so only that
  // says it in a box; letting go of a PTT that was never keyed stays quiet. Nothing is cancelled: the transmission goes on (a
  // radio that is keyed some other way, VOX say, still sends it) and Stop ends it.
  QString problem;
  if(!catParams.enableCM108PTT) releaseCM108();   // switched off while it was open
  if(catParams.enableSerialPTT)
    {
      if(catParams.pttSerialPort.isEmpty())
        {
          problem="Serial PTT is switched on, but no serial port is chosen.";
        }
      else if(catParams.enableCAT && samePort(catParams.serialPort,catParams.pttSerialPort))
        {
          // the CAT connection holds that port; a second handle on it would fight with the radio connection
          releaseSerialPTT();
          problem=QString("The PTT serial port %1 is the port of the CAT connection, which already uses it. Choose another "
                          "port for PTT, or switch Serial PTT off.").arg(catParams.pttSerialPort);
        }
      else
        {
          QString why;
          if(pttLines && (!pttLines->isOpen() || pttOpenPort!=catParams.pttSerialPort)) releaseSerialPTT();   // gone, or another port now
          if(pttLines==nullptr)
            {
              serialLines *lines=serialLines::create(catParams.pttSerialPort);
              if(lines->open(why))
                {
                  pttLines=lines;
                  pttOpenPort=catParams.pttSerialPort;
                  if(!setSerialPTTLines(false,why)) // idle (PTT-off) state as soon as the port is opened
                    {
                      const QString advice=lines->advice();
                      releaseSerialPTT();   // deletes lines
                      problem=QString("The PTT serial port %1 did not accept the RTS/DTR lines (%2). %3").arg(catParams.pttSerialPort,why,advice);
                    }
                }
              else
                {
                  problem=QString("The PTT serial port %1 cannot be opened (%2). %3").arg(catParams.pttSerialPort,why,lines->advice());
                  delete lines;
                }
            }
          if(pttLines && !setSerialPTTLines(b,why))
            {
              // an unplugged or refusing port is found again, or not, by the next transmission
              const QString advice=pttLines->advice();
              releaseSerialPTT();
              problem=QString("The PTT serial port %1 did not accept the RTS/DTR lines (%2). %3").arg(catParams.pttSerialPort,why,advice);
            }
        }
    }
  else if(catParams.enableCM108PTT)
    {
      if(cm108 && (cm108OpenDevice!=catParams.cm108Device || cm108OpenGpio!=catParams.cm108Gpio)) releaseCM108();   // another device or pin
      if(cm108==nullptr)
        {
          QString why;
          if(!openCM108(why)) problem=QString("The CM108 device cannot be opened (%1). %2").arg(why,cm108Ptt::advice());
        }
      if(cm108)
        {
          QString why;
          if(!cm108->setGpio(cm108OpenGpio,b,why))
            {
              problem=QString("The CM108 device did not accept the PTT command (%1). %2").arg(why,cm108Ptt::advice());
              releaseCM108();   // an unplugged device is found again, or not, by the next transmission
            }
        }
    }
  else if(catParams.enableXMLRPC)
    {
      xmlIntfPtr->activatePTT(b);
    }
  else if(catParams.enableCAT && catParams.pttType!=RIG_PTT_NONE)
    {
      // the radio is meant to key the transmitter (PTT type None leaves that to VOX). While a connection is being made, the
      // command waits for it.
      if(!rigControlEnabled && !connectPending)
        {
          problem="The radio is not connected (CAT)";
          if(!initError.isEmpty()) problem+=": "+initError;
          problem+=".";
        }
      else if(!canSetPTT && !connectPending)
        {
          problem="The chosen radio has no PTT command for the chosen PTT type.";
        }
      else if(!setPTT(b))
        {
          problem=pttError;
        }
    }
  else setPTT(b); // does nothing if rigController is disabled
  mainWindowPtr->setPTT(b && problem.isEmpty());   // lit while the radio is keyed
  if(b)
    {
      addToLog(problem.isEmpty() ? "dispatcher: PTT activated" : "dispatcher: PTT not activated: "+problem,LOGDISPATCH);
      if(!problem.isEmpty())
        {
          showProblem("PTT problem",pttProblemText(problem));
        }
    }
  else
    {
      addToLog("dispatcher: PTT deactivated",LOGDISPATCH);
      if(!problem.isEmpty()) addToLog("dispatcher: PTT release problem: "+problem,LOGALL);   // quiet in the window, see above
    }
}


QString rigControl::pttProblemText(const QString &problem)
{
  // the Qt Quick interface has no Configuration dialog: its PTT settings are on the Audio and radio page
  const QString where=uiMode::qml() ? QStringLiteral("Settings > Audio and radio > Push to talk has the PTT settings.")
                                    : QStringLiteral("Configuration > CAT has the PTT settings.");
  return QString("The radio was not keyed: %1\n\nThe picture is being sent anyway, but the radio only transmits it if something "
                 "else keys it, VOX for one. Stop ends the transmission. %2").arg(problem,where);
}

void rigControl::rawCommand(QByteArray ba)
{
  if(!rigControlEnabled) return;
  queue.post(catQueue::ORDINARY,[radio=radio,ba,hex=additionalCommandHex]
    {
      if(!radio->rig) return;
      hamlib_port_t *rigport = (hamlib_port_t *)rig_data_pointer(radio->rig, RIG_PTRX_RIGPORT);
      char rxBuffer[100];
      QByteArray out=ba;
      // check if backend via rigctld: it needs this as a command string
      if(radio->modelNumber==2)
        {
          QString command="w ";
          if(hex)
            {
              for(int i=0;i<ba.size();i++)
                {
                  command+="\\0x";
                  command+=QString::number((unsigned char)ba.at(i),16);
                }
            }
          else command+=ba;
          command+="\n";
          out=command.toLatin1();
        }
      write_block(rigport,out.constData(),out.size());
      read_block(rigport,rxBuffer,99);
    });
}
