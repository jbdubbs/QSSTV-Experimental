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


#include <QSplashScreen>
#include <QMessageBox>
#include <QApplication>
#ifdef Q_OS_ANDROID
#include "androidusb.h"
#include "usbportname.h"
#endif


#ifndef HAMLIB_FILPATHLEN
#define HAMLIB_FILPATHLEN FILPATHLEN
#endif


QList<const rig_caps *> capsList;
bool radiolistLoaded=false;




int collect(const rig_caps *caps,rig_ptr_t)
{
  capsList.append(caps);
  return 1;
}

rigControl::rigControl(int radioIndex)
{
  rigControlEnabled=false;
  my_rig=nullptr;   // set by init(); the destructor must not touch an unopened handle
  catParams.configLabel=QString("radio%1").arg(radioIndex);
  rig_set_debug(RIG_DEBUG_NONE);
  getRadioList();
  pttLines=nullptr;
  lastFrequency=0.0;
  xmlModes<<"USB"<<"LSB"<<"FM"<<"AM";
}

rigControl::~rigControl()
{
  closeRig();
  releaseSerialPTT();
  releaseCM108();
}

// Lets go of the Hamlib handle (and, on Android, of the USB adapter behind it) and forgets what the radio could do. The
// destructor, disable() and init() all end here: a handle that is neither closed nor cleaned up keeps the serial port, so
// after a failed start (wrong model, wrong port) a corrected one found the port busy until the program was restarted (#211).
void rigControl::closeRig()
{
  if(my_rig)   // never initialised when CAT is off
    {
      rig_close(my_rig); /* close port; harmless when rig_open() did not succeed */
      rig_cleanup(my_rig); /* if you care about memory */
      my_rig=nullptr;
    }
#ifdef Q_OS_ANDROID
  if(!catUsbKey.isEmpty()) androidUsbClose(catUsbKey);   // the CAT bridge and the adapter
  catUsbKey.clear();
  bridgePtt=0;
#endif
  rigControlEnabled=false;
  releaseCM108();   // the next transmission opens it again, with whatever the settings say by then
  canSetFreq=canGetFreq=canSetMode=canGetMode=canSetPTT=canGetPTT=false;
}

bool rigControl::init()
{
  int retcode;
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
  if(!catParams.enableCAT) return false;

  const int modelIndex=getRadioModelIndex();
  if(modelIndex<0)
    {
      // not a radio of the list (a name from an older Hamlib in the settings): rig_init(0) makes Hamlib load its backends a second
      // time, and it ends the program ("Hash collision!!! Fatal error!!")
      initError=QString("Error in connection using radio model %1: the radio is not in the list").arg(catParams.radioModel);
      addToLog(initError,LOGALL);
      return false;
    }
  catParams.radioModelNumber=getModelNumber(modelIndex);
  my_rig = rig_init(catParams.radioModelNumber);
  if(!my_rig)
    {
      addToLog(QString("Error in connection using radio model %1").arg(catParams.radioModel),LOGALL);
      initError=QString("Error in connection using radio model %1").arg(catParams.radioModel);
      closeRig();
      return false;
    }

  hamlib_port_t *rigport = (hamlib_port_t *)rig_data_pointer(my_rig, RIG_PTRX_RIGPORT);
  hamlib_port_t *pttport = (hamlib_port_t *)rig_data_pointer(my_rig, RIG_PTRX_PTTPORT);

  if(QString(my_rig->caps->mfg_name)=="Icom")
    {
      if(!catParams.civAddress.isEmpty())
        {
          rig_set_conf(my_rig, rig_token_lookup(my_rig, "civaddr"), catParams.civAddress.toLatin1());
        }
    }
  // "Default" keeps what rig_init() took from the radio's capabilities (hardware handshake for many Yaesu radios; on Windows
  // "None" switches the RTS line off, and such a radio then never answers). The other choices replace it.
  if(catParams.handshake=="None") rigport->parm.serial.handshake = RIG_HANDSHAKE_NONE;
  else if(catParams.handshake=="Hardware") rigport->parm.serial.handshake = RIG_HANDSHAKE_HARDWARE;
  else if(catParams.handshake=="XOn/XOff") rigport->parm.serial.handshake = RIG_HANDSHAKE_XONXOFF;
  // PTT by RTS on this port needs the line that hardware handshake would take
  else if(catParams.pttType==RIG_PTT_SERIAL_RTS && rigport->parm.serial.handshake==RIG_HANDSHAKE_HARDWARE)
    rigport->parm.serial.handshake = RIG_HANDSHAKE_NONE;
  QString catPath=catParams.serialPort;
#ifdef Q_OS_ANDROID
  catUsbKey.clear();
  bridgePtt=0;
  if(isUsbPortName(catPath))
    {
      // a USB adapter has no device node: Hamlib is given a TCP port that is the adapter (it takes "host:port" for a serial radio)
      QString why;
      int tcp=0;
      if(androidUsbAllow(catPath,30,why))
        {
          const int parity=(catParams.parity=="Even") ? 2 : (catParams.parity=="Odd") ? 1 : 0;
          const int flow=(rigport->parm.serial.handshake==RIG_HANDSHAKE_HARDWARE) ? 1 : (rigport->parm.serial.handshake==RIG_HANDSHAKE_XONXOFF) ? 2 : 0;
          tcp=androidUsbStartBridge(catPath,catParams.baudrate,catParams.databits,catParams.stopbits>=2 ? 2 : 1,parity,flow,why);
        }
      if(tcp<=0)
        {
          initError=QString("CAT Error: the USB adapter %1 cannot be used (%2)").arg(catPath,why);
          addToLog(initError,LOGALL);
          closeRig();
          return false;
        }
      catUsbKey=catPath;
      catPath=QString("127.0.0.1:%1").arg(tcp);
    }
#endif
  if(!catPath.isEmpty())
    {
      strncpy(rigport->pathname,(const char *)catPath.toLatin1().data(),HAMLIB_FILPATHLEN-1);
    }
  rigport->parm.serial.rate = catParams.baudrate;
  rigport->parm.serial.data_bits=catParams.databits;
  rigport->parm.serial.stop_bits=catParams.stopbits;
  if(catParams.parity=="Even") rigport->parm.serial.parity= RIG_PARITY_EVEN;
  else if (catParams.parity=="Odd") rigport->parm.serial.parity = RIG_PARITY_ODD;
  else  rigport->parm.serial.parity = RIG_PARITY_NONE;
  pttport->type.ptt = catParams.pttType;
#ifdef Q_OS_ANDROID
  if(!catUsbKey.isEmpty() && (catParams.pttType==RIG_PTT_SERIAL_RTS || catParams.pttType==RIG_PTT_SERIAL_DTR))
    {
      // the lines of the adapter are set by us (Hamlib's are those of a serial port, and the port it has is a TCP one)
      bridgePtt=(catParams.pttType==RIG_PTT_SERIAL_RTS) ? 1 : 2;
      pttport->type.ptt=RIG_PTT_NONE;
      androidUsbSetLines(catUsbKey,bridgePtt==1 ? 0 : -1,bridgePtt==2 ? 0 : -1);   // off until the first transmission
    }
#endif

  addToLog(QString("rigcontrol:init rigport.pathname: %1").arg(rigport->pathname),LOGRIGCTRL);
  retcode = rig_open(my_rig);

  if (retcode != RIG_OK )
    {
      addToLog(QString("CAT Error: %1").arg(QString(rigerror(retcode))),LOGALL);
      initError=QString("CAT Error: %1").arg(QString(rigerror(retcode)));
      closeRig();
      return false;
    }
  addToLog("rigcontroller successfully opened",LOGRIGCTRL);
  rigControlEnabled=true;



  // int verbose=0;
  // rig_set_debug(verbose<2 ? RIG_DEBUG_NONE: (rig_debug_level_e)verbose);
  // rig_debug(RIG_DEBUG_VERBOSE, "rigctl, %s\n", hamlib_version);
  // test if we can contact the transceiver

  canSetFreq=(my_rig->caps->set_freq != NULL);
  canGetFreq=(my_rig->caps->get_freq != NULL);
  canSetMode=(my_rig->caps->set_mode != NULL);
  canGetMode=(my_rig->caps->get_mode != NULL);
  canSetPTT=(my_rig->caps->set_ptt != NULL) ||
          (pttport->type.ptt == RIG_PTT_SERIAL_DTR) ||
          (pttport->type.ptt == RIG_PTT_SERIAL_RTS) ||
          (bridgePtt!=0);
  canGetPTT=(my_rig->caps->get_ptt != NULL);
  double fr;
  if(canGetFreq && !getFrequency(fr))
    {
      // The port opened but the radio says nothing. The connection stays (keying may still work), and initError says so:
      // the Restart CAT button turns red and the start-up screen shows it.
      initError="CAT Error: the radio does not answer. Check the model, port, baud rate and handshake.";
      addToLog(initError,LOGALL);
    }
  return true;
}


bool rigControl::getFrequency(double &frequency)
{
  int retcode;
  if(catParams.enableXMLRPC)
    {
      frequency=xmlIntfPtr->getFrequency();
      return true;
    }

  if(!rigControlEnabled || !canGetFreq) return false;
  retcode = rig_get_freq(my_rig, RIG_VFO_CURR, &frequency);
  for(int i=0;i<RIGCMDTRIES;i++)
    {
      qDebug() << "getFreq";
      retcode = rig_get_freq(my_rig, RIG_VFO_CURR, &frequency);
      qDebug() << "got Freq";
      if (retcode==RIG_OK)
        {
          return true;
        }
    }
  //  errorMessage(retcode,"getFrequency");
  canGetFreq=false; // too many errors;
  frequency=lastFrequency;
  return false;

}

bool rigControl::setFrequency(double frequency)
{
  int retcode=-1;
  if(catParams.enableXMLRPC)
    {
      xmlIntfPtr->setFrequency(frequency);
      return true;
    }
  if(!rigControlEnabled || !canSetFreq) return false;
  //        retcode = rig_set_vfo(my_rig, RIG_VFO_CURR);
  //        if (retcode != RIG_OK ) {errorMessage(retcode,"setVFO"); return false; }

  for(int i=0;i<RIGCMDTRIES;i++)
    {
      retcode = rig_set_freq(my_rig, RIG_VFO_CURR, frequency);
      if (retcode==RIG_OK)
        {
          return true;
        }
    }
  errorMessage(retcode,"setFrequency");
  canSetFreq=false; // too many errors;
  return false;
}

void rigControl::disable()
{
  closeRig();
}

bool rigControl::getMode(QString &mode)
{
  if(catParams.enableXMLRPC)
    {
      mode =xmlIntfPtr->getMode();
      return true;
    }

  rmode_t rmode;
  pbwidth_t width;
  int retcode;
  if(!rigControlEnabled || !canGetMode) return false;

  for(int i=0;i<RIGCMDTRIES;i++)
    {
      retcode = rig_get_mode(my_rig, RIG_VFO_CURR, &rmode, &width);
      if (retcode==RIG_OK)
        {
          mode=QString(rig_strrmode(rmode));
          return true;
        }
    }
  canGetMode=false; // too many errors
  errorMessage(retcode,"getMode");
  return false;


}

bool rigControl::setMode(QString mode,QString passBand)
{
  QString orgMode;
  int pb;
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

  rmode_t rmode=rig_parse_mode(mode.toLatin1().data());
  if(passBand=="Narrow")
    {
      pb=rig_passband_narrow(my_rig,rmode);
    }
  else if(passBand=="Wide")
    {
      pb=rig_passband_wide(my_rig,rmode);
    }
  else
    {
      pb=rig_passband_normal(my_rig,rmode);
    }
  int retcode;
  if(!rigControlEnabled || !canSetMode) return false;

  for(int i=0;i<RIGCMDTRIES;i++)
    {
      retcode = rig_set_mode(my_rig, RIG_VFO_CURR, rmode, pb);
      if (retcode==RIG_OK)
        {
          mode=QString(rig_strrmode(rmode));
          return true;
        }
    }
  canSetMode=false; // too many errors
  errorMessage(retcode,"setMode");
  return false;
}


bool rigControl::setPTT(bool on)
{
  int retcode;
  ptt_t ptt;
  /* Hamlib will fall back to RIG_PTT_ON if RIG_PTT_ON_DATA is not available in current hamlib configuration */
  if(on) ptt=RIG_PTT_ON_DATA; else ptt=RIG_PTT_OFF;
  pttError.clear();
  if(!rigControlEnabled || !canSetPTT) return false;
#ifdef Q_OS_ANDROID
  if(bridgePtt!=0)
    {
      if(androidUsbSetLines(catUsbKey,bridgePtt==1 ? (on ? 1 : 0) : -1,bridgePtt==2 ? (on ? 1 : 0) : -1)) return true;
      pttError="The USB adapter did not accept the PTT line (RTS or DTR).";
      return false;
    }
#endif

  for(int i=0;i<RIGCMDTRIES;i++)
    {
      retcode = rig_set_ptt (my_rig, RIG_VFO_CURR,ptt);
      if (retcode==RIG_OK)
        {
          return true;
        }
    }
  pttError=QString("The radio did not accept the PTT command (%1).").arg(QString(rigerror(retcode)));
  if(!on) errorMessage(retcode,"setPTT");   // keying down is reported by activatePTT() in a box that stays
  return false;
}



void  rigControl::errorMessage(int errorCode,QString command)
{
  displayMBoxEvent *stmb;
  stmb= new displayMBoxEvent("Cat interface",QString("Error in connection: %1\n%2").arg(QString(rigerror(errorCode))).arg(command));
  QApplication::postEvent( dispatcherPtr, stmb );

  //  QMessageBox::information(0,"Cat interface",QString("Error in connection: %1\n%2").arg(QString(rigerror(errorCode))).arg(command));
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
      // the radio is meant to key the transmitter (PTT type None leaves that to VOX)
      if(!rigControlEnabled)
        {
          problem="The radio is not connected (CAT)";
          if(!initError.isEmpty()) problem+=": "+initError;
          problem+=".";
        }
      else if(!canSetPTT)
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

int  rigControl::rawCommand(QByteArray ba)
{
  int i;
  bool result;
  char rxBuffer[100];

  QString command="w ";
  QByteArray cmdBa;
  if(!rigControlEnabled) return 0;
  hamlib_port_t *rigport = (hamlib_port_t *)rig_data_pointer(my_rig, RIG_PTRX_RIGPORT);
  // check if backend via rigctld
  if(catParams.radioModelNumber==2)
    {
      // we need to send this as a command string
      if(additionalCommandHex)
        {
          for(i=0;i<ba.size();i++)
            {

              command+="\\0x";
              command+=QString::number((unsigned char)ba.at(i),16);
            }
        }
      else
        {
          command+=ba;
        }

      command+="\n";
      cmdBa=command.toLatin1();
      result=write_block(rigport,cmdBa.constData(), cmdBa.size());

    }
  else
    {
      result=write_block(rigport,ba.constData(), ba.size());
    }
  read_block(rigport,rxBuffer,99);
  return result;

}
