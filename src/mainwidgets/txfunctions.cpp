/***************************************************************************
 *   Copyright (C) 2000-2014 by Johan Maes                                 *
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

#include "applog.h"
#include "txfunctions.h"
#include "appglobal.h"
#include "sstv/sstvtx.h"
#include "cw.h"


#include "configparams.h"
#include <qmutex.h>
#include "synthes.h"
#include "modes/modes.h"
#include "dispatcher.h"
#include "cw.h"
#include <QApplication>
#include <assert.h>
#include "txwidget.h"
#include "soundbase.h"
#include "waterfalltext.h"
#include "hybridcrypt.h"
#include "rigcontrol.h"
#include "drm.h"
#include "drmtx.h"
#include "fixform.h"
#include "mainwindow.h"
#include "gpsconfig.h"
#include "mice.h"
#include "afskrx.h"
#include "uimode.h"



QMutex txMutex;

int templateIndex;
bool useTemplate;

const QString txStateStr[txFunctions::TXTEST+1]=
{
  "IDLE",
  "ACTIVE",
  "SENDTONE",
  "SENDWFID",
  "SENDCWID",
  "SENDDRM",
  "SENDDRMPIC",
  "SENDDRMBINARY",
  "SENDDRMBSR",
  "SENDDRMFIX",
  "SENDDRMTXT",
  "SSTVIMAGE",
  "SSTVPOST",
  "RESTART",
  "PREPARESSTV",
  "PREPAREDRMPIC",
  "PREPAREDRMBINARY",
  "TXTEST"
};


txFunctions::txFunctions(QObject *parent) : QThread(parent)
{

  txState=TXIDLE;
  started=false;
  sstvTxPtr=new sstvTx;
  drmTxPtr=new drmTx;
}

txFunctions::~txFunctions()
{
  delete synthesPtr;
  delete sstvTxPtr;
  delete drmTxPtr;
}



void txFunctions::init()
{
  synthesPtr=new synthesizer(txClock);
  switchTxState(TXIDLE);
  addToLog("txFunc: Init",LOGTXFUNC);
  drmTxPtr->init();

}

void txFunctions::run()
{
  double waterfallTime;
  bool cwAtEnd=false;
  bool micEAtEnd=false;
  QString startWFTxt,endWFTxt;


  abort=false;
  init();
  while(!abort)
    {

      started=true;
      switch (txState)
        {
        case TXIDLE:
          msleep(10);
          break;
        case TXACTIVE:
          msleep(1);
          break;
        case TXSENDTONE:
          waitTxOn();
          addToLog("txFunc: entered TXSENDTONE",LOGTXFUNC);
          startProgress(toneDuration);
          synthesPtr->sendTone(toneDuration,toneLowerFrequency,toneUpperFrequency,false);
          addToLog("txFunc: TXSENDTONE waiting for end",LOGTXFUNC);
          waitEnd();
          switchTxState(TXIDLE);
          break;

        case TXPREPAREDRMBINARY:
          {
            bool ok=true;
            if (useHybrid)
              ok=drmTxPtr->ftpDRMHybrid(binaryFilename, drmTxPtr->getTxFileName(binaryFilename));
            switchTxState(TXIDLE);
            prepareTXComplete(ok);
          }
          break;
        case TXPREPAREDRMPIC:
          {
            bool ok=true;
            if (useHybrid)
              ok=drmTxPtr->ftpDRMHybrid("", drmTxPtr->getTxFileName(""));
            switchTxState(TXIDLE);
            prepareTXComplete(ok);
          }
          break;

        case TXSENDDRMPIC:
          if(repeaterEnabled)
            {
              startWFTxt = startRepeaterWF;
              endWFTxt   = endRepeaterWF;
            }
          else
            {
              startWFTxt = startPicWF;
              endWFTxt   = endPicWF;
            }

          if (drmTxPtr->initDRMImage(false,""))
            {
              drmTxPtr->updateTxList();
              switchTxState(TXSENDDRM);
            }
          else
            startFailed();
          break;

        case TXSENDDRMBINARY:
          startWFTxt = startBinWF;
          endWFTxt   = endBinWF;
          if (drmTxPtr->initDRMImage(true,binaryFilename))
            {
              drmTxPtr->updateTxList();
              switchTxState(TXSENDDRM);
            }
          else
            startFailed();
          break;

        case TXSENDDRMBSR:
          startWFTxt = bsrWF;
          endWFTxt   = "";
          switchTxState(TXSENDDRM);
          break;

        case TXSENDDRMFIX:
          startWFTxt = fixWF;
          endWFTxt   = "";
          switchTxState(TXSENDDRM);
          break;

        case TXSENDDRM:
          waitTxOn();
          waterfallTime=waterfallPtr->getDuration(endWFTxt);
          waterfallTime+=waterfallPtr->getDuration(startWFTxt);
          cwAtEnd=useCW && !endWFTxt.isEmpty();
          if(cwAtEnd)
            {
              initCW(cwText);
              waterfallTime+=0.5+getCWDuration(); // silence gap + morse
            }
          micEAtEnd=!endWFTxt.isEmpty();   // a picture or a file, not the BSR and FIX frames
          if(micEAtEnd) waterfallTime+=micEDuration();

          startProgress(drmTxPtr->calcTxTime(waterfallTime+(useVOX?1.:0.))); // VOX: the 1 s tone below is sent after the bar has started
          addToLog("start of wf",LOGTXFUNC);
          if(useVOX) synthesPtr->sendTone(1.,1700.,0,false);
          waterfallPtr->setText(startWFTxt);
          synthesPtr->sendWFText();
          addToLog("start of txDrm",LOGTXFUNC);
          drmTxPtr->start();

          addToLog("end of txDrm",LOGTXFUNC);
          if(txState==TXSENDDRM) // abort if txState is idle
            {
              waterfallPtr->setText(endWFTxt);
              synthesPtr->sendWFText();
              addToLog("end of wf",LOGTXFUNC);
              if(cwAtEnd) sendCW();
              if(micEAtEnd) sendMicE();
              addToLog("txFunc: TXSENDDRM waiting for end",LOGTXFUNC);
              waitEnd();
            }
          switchTxState(TXIDLE);
          break;

        case TXSENDDRMTXT:
          waitTxOn();
          break;

        case TXSENDWFID:
          addToLog("Entered TXSENDID",LOGTXFUNC);
          waitTxOn();
          addToLog("after txon TXSENDID",LOGTXFUNC);
          startProgress(waterfallPtr->getDuration());
          if(useVOX) synthesPtr->sendTone(1.,1700.,0,false);
          synthesPtr->sendWFText();
          addToLog("TXSENDID waiting for end",LOGTXFUNC);
          waitEnd();
          addToLog("TXSENDID  end",LOGTXFUNC);
          switchTxState(TXIDLE);
          break;

        case TXSENDCWID:
          waitTxOn();
          if(useVOX) synthesPtr->sendTone(1.,1700.,0,false);
          sendCW();
          waitEnd();
          switchTxState(TXIDLE);
          break;

        case TXPREPARESSTV:
          switchTxState(TXIDLE);
          prepareTXComplete(true);
          break;

        case TXSSTVIMAGE:
          waitTxOn();
          addToLog("Entered SSTVTXIMAGE",LOGTXFUNC);
          startProgress(sstvTxPtr->calcTxTime(0));
          addToLog("Entered before SSTVTXIMAGE",LOGTXFUNC);
          if(sstvTxPtr->sendImage(txWidgetPtr->getImageViewerPtr()))
            {
              switchTxState(TXSSTVPOST);
            }
          else
            {
              switchTxState(TXIDLE);
            }
          break;
        case TXSSTVPOST:
          {
            addToLog("Entered TXSSTVPOST ",LOGTXFUNC);
            // The FSK ID has a lead-in of its own that ends the picture; without it the usual closing tones are sent. With both IDs
            // the FSK ID comes first (receivers read it right behind the picture) and the CW follows.
            const bool fskId=useFSKID && !myCallsign.isEmpty();
            if (!fskId)
              {
                sendPostamble();
              }
            if (fskId)
              {
                sendFSKID();
              }
            if (useCW)
              {
                sendCW();
              }
            sendMicE();
            waitEnd();
            switchTxState(TXRESTART);
            break;
          }
        case TXRESTART:
          switchTxState(TXIDLE);
          break;
        case TXTEST:
          sendTestPattern();
          break;

        }
    }
  started=false;
  addToLog("txFunc stopped",LOGTXFUNC);
  abort=false;
  txState=TXIDLE;
}

int txFunctions::calcTxTime(bool binary, int overhead)
{
  bool ok=false;
  int txTime=0;
  if(transmissionModeIndex==TRXSSTV)
    {
      txTime=sstvTxPtr->calcTxTime(0);
    }
  else
    {
  // Asking for the time sets up the transmitter again (initDRMImage -> drmTransmitter::init). While a DRM transmission runs,
  // that is the generator of the transmission itself, and the transmission ends a frame or so later with the closing text
  // still sent: a position from the GPS, a place lookup or a box that lost the focus asks for the time (#229).
  if (txState==TXSENDDRM)
    {
      addToLog(QString("calcTxTime during a DRM transmission: keeping %1").arg(lastDrmTxTime), LOGTXFUNC);
      return lastDrmTxTime;
    }
  if (binary)
    {
      ok=drmTxPtr->initDRMImage(true, binaryFilename);
    }
  else
    {
      ok=drmTxPtr->initDRMImage(false, "");
    }
  if (ok) txTime = drmTxPtr->calcTxTime(overhead);
  lastDrmTxTime=txTime;
  addToLog(QString("ok=%1, time=%2").arg(ok).arg(txTime), LOGTXFUNC);
}
  return txTime;



}


void txFunctions::startProgress(double duration)
{
  progressTXEvent *ce;
  ce=new progressTXEvent(duration+rigControllerPtr->getTxDelay()+SILENCEDELAY);
  QApplication::postEvent( dispatcherPtr, ce );  // Qt will delete it when done
}

void txFunctions::stopThread()
{
  abort=true;
  if(!isRunning()) return;
  while(abort && isRunning())
    {
      qApp->processEvents();
    }
}

bool txFunctions::txBusy()
{
  if(isRunning() && txState!=TXIDLE)
    {
      return true;
    }
  return false;
}

void txFunctions::startTX(etxState state)
{
  switchTxState(state);
}

/*!
  The picture could not be prepared once the transmission had been started (dispatcher::startTX() had stopped the receiver, keyed the
  PTT and started the sound output). The thread goes back to idle, and the GUI is told: nothing else ends this transmission, so the
  Transmit tab stayed locked, the receiver stopped and the PTT keyed until somebody pressed Stop (#166).
*/
void txFunctions::startFailed()
{
  const QString why=drmTxPtr->initError();
  switchTxState(TXIDLE);
  QApplication::postEvent(dispatcherPtr,new txStartFailedEvent(why));   // Qt will delete it when done
}

void txFunctions::prepareTXComplete(bool ok)
{
  txPrepareCompleteEvent *ce;
  ce=new txPrepareCompleteEvent(ok);
  QApplication::postEvent( dispatcherPtr, ce );  // Qt will delete it when done
}

void txFunctions::prepareTX(etxState state)
{
  if (txState != TXIDLE)
    {
      addToLog("txState is not TXIDLE",LOGTXFUNC);
      return;
    }

  switch (state)
    {
    case TXPREPARESSTV:
    case TXSSTVIMAGE:
      switchTxState(TXPREPARESSTV);
      break;

    case TXPREPAREDRMPIC:
    case TXSENDDRMPIC:
      switchTxState(TXPREPAREDRMPIC);
      break;

    case TXPREPAREDRMBINARY:
    case TXSENDDRMBINARY:
      switchTxState(TXPREPAREDRMBINARY);
      break;

    default:
      addToLog(QString("Invalid prepareTX state:%1").arg(state),LOGTXFUNC);
    }
}

void txFunctions::waitTxOn()
{
  double txDelay;
  txDelay=rigControllerPtr->getTxDelay();
  if(txDelay!=0)
    {
      synthesPtr->sendSilence(txDelay);
    }
}

// End-of-image tones, matching MMSSTV's SendSSTV() footer when no FSK ID is
// sent: a trailing tone one line long (capped at 0.5 s), then
// 1900/1500/1900/1500 at 100 ms each. With VOX the whole footer is 1900 Hz.
// (With an FSK ID the 300 ms lead-in in sendFSKID() plays that role.)
void txFunctions::sendPostamble()
{
  double lineTime=0.1;
  if (txSSTVParam.numberOfDataLines>0 && txSSTVParam.imageTime>0)
    {
      lineTime=txSSTVParam.imageTime/txSSTVParam.numberOfDataLines;
    }
  if (lineTime>0.5) lineTime=0.5;
  if (useVOX)
    {
      synthesPtr->sendTone(lineTime,1900.,0,true);
      return;
    }
  synthesPtr->sendTone(lineTime,1500.,0,true);
  synthesPtr->sendTone(0.1,1900.,0,true);
  synthesPtr->sendTone(0.1,1500.,0,true);
  synthesPtr->sendTone(0.1,1900.,0,true);
  synthesPtr->sendTone(0.1,1500.,0,true);
}

void txFunctions::waitEnd()
{
  if(synthesPtr->abortTone) return; // stopped by the user: the caller is already tearing TX down
  synthesPtr->sendTone(SILENCEDELAY,00,0,true); // send silence
  soundBase::txFileDone=true;   // --encode: everything is queued now, an empty buffer means the end
  addToLog("waitEnd() posting endTXImage",LOGTXFUNC);
  endImageTXEvent *ce=new endImageTXEvent;
  QApplication::postEvent(dispatcherPtr, ce );  // Qt will delete it when done
}

void txFunctions::stopAndWait()
{
  APPLOG("qsstv-tx","stopAndWait in state %d",int(txState));
  stopDRM=true;
  if(txState==TXSENDTONE) synthesPtr->abortTone=true;
  // abort based on what is actually running, not on the (possibly already changed) mode index
  if(transmissionModeIndex==TRXSSTV || txState==TXPREPARESSTV || txState==TXSSTVIMAGE || txState==TXSSTVPOST)
    {
      sstvTxPtr->abort();
      switchTxState(TXRESTART);
      while(txState!=TXIDLE)
        {
          qApp->processEvents();
        }
    }
  addToLog("txFunc: stop initiated",LOGTXFUNC);
  switchTxState(TXIDLE);
  while(txState!=TXIDLE)
    {
      qApp->processEvents();
    }
  synthesPtr->abortTone=false;
  if(soundIOPtr) soundIOPtr->idleTX();
  addToLog("txFunc: stop executed",LOGTXFUNC);
}


void txFunctions::sendTestPattern()
{
  syncBurst();
}


/** send a burst of syncs */
void txFunctions::syncBurst()
{
  // send 5msec 1200Hz followed by 50 msec silence
  //	synthesPtr->sendTone(0.005,1200.);
  for (int i=0;i<50;i++)
    {
      synthesPtr->sendTone(0.005,1200,0,true);
      synthesPtr->sendTone(0.020,1700,0,true);
    }
  synthesPtr->sendSilence(0.100);;
}


void txFunctions::sendCW()
{
  addToLog("txFunc:sendCW",LOGTXFUNC);
  float tone;
  float duration;
  initCW(cwText);
  synthesPtr->sendSilence(0.5);
  while(sendTextCW(tone,duration))
    {
      synthesPtr->sendTone(duration,tone,0,true);
    }
}


void txFunctions:: sendFSKChar(int IDChar)
{
  int TxBit;

  for (int i=0;i<6;i++)
    {
      TxBit = IDChar & 0x01;
      IDChar = IDChar >> 1;
      if (TxBit == 0x01)
        synthesPtr->sendTone(0.022,1900.,0,true);
      else
        synthesPtr->sendTone(0.022,2100.,0,true);
    }
}

// sendFSKID by DL3YAP






void txFunctions:: sendFSKID()
{
  int idx;
  int l;
  int IDChar;
  int Checksum;


  if (myCallsign.isEmpty()) return;
  // addToLog("txFunc:sendFSKID",LOGFSKID);

  l=myCallsign.size();
  idx=0;

  // synthesPtr->sendTone(2.0,00,0,false);
  synthesPtr->sendTone(0.3,1500.,0,false);
  synthesPtr->sendTone(0.1,2100.,0,true);
  synthesPtr->sendTone(0.022,1900.,0,true);

  IDChar = 0x2A;
  sendFSKChar(IDChar);

  QChar IDText=	QChar(myCallsign[idx]);
  IDChar=int(IDText.toLatin1());

  IDChar = (IDChar - 0x20);
  Checksum = IDChar;

  while (idx < l)
    {
      sendFSKChar(IDChar);
      idx++;

      if (idx < l)
        {
          QChar IDText=QChar(myCallsign[idx].toUpper());
          IDChar=int(IDText.toLatin1());
          IDChar = (IDChar - 0x20);
          Checksum = Checksum ^ IDChar;
        }
    }

  IDChar = 0x01;

  sendFSKChar(IDChar);

  IDChar = Checksum & 0x3F ;

  sendFSKChar(IDChar);
  synthesPtr->sendTone(0.1,2100.,0,true);
}

/*!
  The Mic-E position burst at the end of a transmission (#84): an APRS packet (call sign and SSID of Configuration > Operator and
  > GPS, the position of the Transmit tab as it was when the transmission started, message, symbol and path of Configuration >
  GPS, the text QSSTV-E) as 1200 baud AFSK. false when it is not sent: it is off, there is no usable call sign or position, or the
  path cannot be sent.
*/
bool txFunctions::micEBurst(QVector<bool> &tones,QString *why)
{
  if(why) why->clear();
  if(!miceEnabled) return false;
  auto skip=[&](const QString &reason)
    {
      addToLog("Mic-E burst not sent: "+reason,LOGTXFUNC);
      if(why) *why=reason;
      return false;
    };
  miceInfo info;
  const QString problem=miceCallsignProblem(myCallsign);
  if(!problem.isEmpty()) return skip(problem);
  info.source.call=myCallsign.trimmed().toUpper().section('-',0,0);
  info.source.ssid=miceSsid;
  if(!micePosValid) return skip("there is no position (fill in Lat and Long on the Transmit tab)");
  if(!ax25ParsePath(micePath,info.path)) return skip(QString("the path %1 cannot be sent (Configuration > GPS)").arg(micePath));
  info.lat=micePosLat;
  info.lon=micePosLon;
  info.message=miceMessage;
  // two characters (the table or overlay character, then the symbol), a pair that cannot be sent is a car; no text: the burst is as short as it gets (#242)
  const QByteArray sym=miceSymbolChars.toLatin1();
  const bool symOk=sym.size()==2 && miceSymbolValid(sym.at(0),sym.at(1));
  info.symbolTable=symOk ? sym.at(0) : MICE_DEFAULT_SYMBOL[0];
  info.symbolCode=symOk ? sym.at(1) : MICE_DEFAULT_SYMBOL[1];
  QByteArray frame;
  QString err;
  if(!miceEncode(info,frame,&err)) return skip(err);
  tones=ax25Tones(frame,afskPreambleFlags(miceBaud));
  return true;
}

#define MICEGAP 0.2   // silence between the ID and the burst

double txFunctions::micEDuration()
{
  QVector<bool> tones;
  if(!micEBurst(tones)) return 0;
  return MICEGAP+tones.size()/(double)afskModeFor(miceBaud).baud;
}

void txFunctions::sendMicE()
{
  QVector<bool> tones;
  QString why;
  if(synthesPtr->abortTone) return;
  if(!micEBurst(tones,&why))
    {
      // said once, here (micEDuration() only wants the time): the person can fix a missing position or call sign (#84)
      if(!why.isEmpty()) QApplication::postEvent(dispatcherPtr,new statusBarMsgEvent("Mic-E burst not sent: "+why,20000,true));   // Qt will delete it when done
      return;
    }
  addToLog(QString("txFunc: Mic-E burst, %1 bits at %2 baud").arg(tones.size()).arg(miceBaud),LOGTXFUNC);
  synthesPtr->sendSilence(MICEGAP);
  const afskMode md=afskModeFor(miceBaud);
  int i=0;
  while(i<tones.size())
    {
      int j=i;
      while(j<tones.size() && tones[j]==tones[i]) j++;
      synthesPtr->sendTone((j-i)/(double)md.baud,tones[i]?md.spaceHz:md.markHz,0,true);   // phase continuous, the clock error is carried over by sendTone
      i=j;
    }
}

void txFunctions::sendBSR(QByteArray *p,drmTxParams dp)
{
  if(p==NULL) return;
  drmTxPtr->sendBSR(p,dp);
}


//void txFunctions::sendHybrid(QString fn)
//{
//  drmTxPtr->sendHybrid(fn);
//}

bool txFunctions::prepareFIX(QByteArray bsrByteArray)
{
  int trID;
  displayMBoxEvent *stce;
  txSession *sessionPtr;
  static bool asking=false;   // the dialog below runs its own event loop: a second request must not open another over it
  if(asking) return false;
  fixForm fx(mainWindowPtr);
  trID=drmTxPtr->processFIX(bsrByteArray);
  if(trID<0)  return false;
  sessionPtr=drmTxPtr->getSessionPtr((uint)trID);
  if (sessionPtr==NULL)
    {
      stce= new displayMBoxEvent("BSR Received","This BSR is not for you");
      QApplication::postEvent( dispatcherPtr, stce );  // Qt will delete it when done
      return false;
    }
  else
    {
      if(uiMode::qml())   // the dialog is a desktop one, and nothing goes on the air without being asked
        {
          stce= new displayMBoxEvent("BSR Received","A repair was requested for a picture you sent. Sending repairs is not possible here yet.");
          QApplication::postEvent( dispatcherPtr, stce );
          return false;
        }
      // take it from the transmitlist
      fx.setInfoInternal(paramsToMode(sessionPtr->drmParams),sessionPtr->filename,fixBlockList.count(),&sessionPtr->ba);
      asking=true;
      const int answer=fx.exec();
      asking=false;
      if(answer==QDialog::Rejected) return false;
      drmTxPtr->initDRMFIX(sessionPtr);
    }
  return true;
}

bool txFunctions::prepareBinary(QString fileName)
{
  binaryFilename=fileName;
  return true;
}


void txFunctions::applyTemplate(imageViewer *ivPtr,QString templateFilename)
{
  if(transmissionModeIndex==TRXSSTV)
    {
      sstvTxPtr->applyTemplate(templateFilename,useTemplate,ivPtr);
    }
  else
    {
      drmTxPtr->applyTemplate(templateFilename,useTemplate,ivPtr);
    }
}

void txFunctions::forgetTxFileName()
{
  drmTxPtr->forgetTxFileName();
}

void txFunctions::switchTxState(etxState newState)
{
  addToLog(QString("%1 to %2").arg(txStateStr[txState]).arg(txStateStr[newState]),LOGTXFUNC);
  APPLOG("qsstv-tx","tx state %s -> %s",qPrintable(QString(txStateStr[txState])),qPrintable(QString(txStateStr[newState])));
  txState=newState;
}

void txFunctions::txTestPattern(imageViewer *ivPtr,etpSelect sel)
{
  sstvTxPtr->createTestPattern(ivPtr,sel);
}
