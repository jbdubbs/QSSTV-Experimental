/***************************************************************************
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

/*!
  The dispatcher is the central system that routes all messages from the different threads.
It also starts, stops and synchronizes the threads.

*/
#include "applog.h"
#include "dispatcher.h"
#include "noisereduce.h"
#include "qmlui.h"
#include "uimode.h"
#include "platformfiles.h"
#include "appglobal.h"
#include "configparams.h"
#include <QTimeZone>
#include "rxwidget.h"
#include "txwidget.h"
#include "gallerywidget.h"
#include "spectrumwidget.h"
#include "vumeter.h"
#include "rxfunctions.h"
#include "sstvrx.h"
#include "mainwindow.h"
#include "rigcontrol.h"
#include "logbook.h"
#include "dirdialog.h"
#include "ftpfunctions.h"
#include "filedecoder.h"
#include "nmeaparser.h"
#include "pictureposition.h"
#include "kissserver.h"
#include "agwserver.h"
#include "kissserial.h"
#include "gpsconfig.h"
#include "imageviewer.h"
#ifndef Q_OS_ANDROID   // the Qt Quick screens have their own template editor (#215)
#include "templateeditor.h"
#include "editorsetup.h"
#endif

#include <QDir>
#include <QElapsedTimer>
#include <QThread>

#include <QSettings>
#include <QMessageBox>

/*! creates dispatcher instance  */

dispatcher::dispatcher()
{
  mbox=NULL;
  progressFTP=NULL;
  lastFileName.clear();
  prTimerIndex=0;
}

/*! delete dispatcher instance  */

dispatcher::~dispatcher()
{
}

void dispatcher::init()
{
  infoTextPtr=new textDisplay(mainWindowPtr);
  mainWindowPtr->spectrumFramePtr->init(RXSTRIPE,fftNumBlocks,BASESAMPLERATE/SUBSAMPLINGFACTOR);
  infoTextPtr->hide();
  connect(&ff,SIGNAL(listingDone(bool)),SLOT(slotRenameListing(bool)));
  // the KISS port for an APRS program (#241): not in a --decode run (it ends by itself and nobody could connect), but in a --listen run
  if(!fileDecoderPtr->isBatch() || fileDecoderPtr->isListening())
    {
      if(!kissServer::instance().configure(aprsKissEnabled,aprsKissPort))
        addToLog("APRS KISS port: "+kissServer::instance().lastProblem(),LOGDISPATCH);
      if(!agwServer::instance().configure(aprsAgwEnabled,aprsAgwPort))
        addToLog("APRS AGWPE port: "+agwServer::instance().lastProblem(),LOGDISPATCH);
#ifndef Q_OS_ANDROID
      kissSerial::instance().configure(aprsKissSerialEnabled,aprsKissSerialPort,aprsKissSerialBaud);   // tried again by itself while the port is not there
#endif
    }
}


#ifndef Q_OS_ANDROID
void dispatcher::openTemplateEditor(const QString &fileName)
{
  if(!templateEditor)
    {
      templateEditor=new TemplateEditor();   // its own top-level window; deletes itself when closed
      templateEditor->setAttribute(Qt::WA_DeleteOnClose);
      connect(templateEditor,&TemplateEditor::templateSaved,this,&dispatcher::slotTemplateSaved);
      connect(templateEditor,&TemplateEditor::helpRequested,mainWindowPtr,[](){mainWindowPtr->openUserGuide(QStringLiteral("pages/template-editor.html"));});
    }
  configureTemplateEditor(templateEditor);   // folder, mode sizes, macro values and the TX picture as they are now
  templateEditor->show();
  templateEditor->raise();
  templateEditor->activateWindow();
  if(fileName.isEmpty()) templateEditor->newTemplateDialog();
  else templateEditor->openFile(fileName);
}

bool dispatcher::closeTemplateEditor()
{
  if(!templateEditor) return true;
  return templateEditor->close();   // asks about unsaved changes; false when cancelled
}
#else
void dispatcher::openTemplateEditor(const QString &)
{
}

bool dispatcher::closeTemplateEditor()
{
  return true;
}
#endif

#ifndef Q_OS_ANDROID
/*! a template was written: the gallery and the TX template list (and so the TX picture) follow */
void dispatcher::slotTemplateSaved()
{
  galleryWidgetPtr->changedMatrix(imageViewer::TEMPLATETHUMB);
  txWidgetPtr->setupTemplatesComboBox();
}
#endif


#ifdef Q_OS_ANDROID
void dispatcher::appResumed()
{
  if(missedStatus) rxWidgetPtr->setSSTVStatusText(missedSSTVStatus);
  if(missedPicture) rxWidgetPtr->getImageViewerPtr()->displayImage();
  missedStatus=false;
  missedPicture=false;
}
#endif

/*!
  All communication between the threads are passed via this eventhandler.
*/

void dispatcher::customEvent( QEvent * e )
{
  dispatchEventType type;
  QString fn;
  type=(dispatchEventType)e->type();
#ifdef Q_OS_ANDROID
  // With the app out of sight (screen off, another app in front) the event loop keeps running so that receiving goes on
  // (android.app.background_running in the manifest), but there is no surface to draw on and Qt warns that drawing then can
  // crash: skip the events that only draw. The picture itself is written by the receiver; it is shown again when the app returns.
  if(type==displayFFT || type==displaySync || type==rxSSTVStatus || type==lineDisplay || type==displayDRMInfo || type==displayDRMStat)
    {
      const Qt::ApplicationState appState=QGuiApplication::applicationState();
      if(appState!=Qt::ApplicationActive && appState!=Qt::ApplicationInactive)
        {
          // the receiver's state changes only now and then, so what is on the screen must be right when the app returns
          if(type==rxSSTVStatus) {missedSSTVStatus=((rxSSTVStatusEvent*)e)->getStr();missedStatus=true;}
          else if(type==lineDisplay) missedPicture=true;
          ((baseEvent*)e)->setDone();   // the DRM receiver waits for it (drmRx::run): without it the receiver stops for good in the background
          return;
        }
    }
#endif
  if((type!=displayFFT)
     && (type!=displaySync)
     && (type!=rxSSTVStatus)
     && (type!=lineDisplay)
     && (type!=displayDRMInfo)
     && (type!=displayDRMStat)
     )
    {
      addToLog(((baseEvent*)e)->description,LOGDISPATCH);
    }
  switch(type)
    {
    case displayFFT:
      mainWindowPtr->spectrumFramePtr->realFFT(((displayFFTEvent*)e)->data());
      rxWidgetPtr->vMeterPtr()->setValue(soundIOPtr->getVolumeDb());
      break;
    case displaySync:
      uint s;
      ((displaySyncEvent*)e)->getInfo(s);
      rxWidgetPtr->sMeterPtr()->setValue((double)s);
      qmlUi::rxSync(int(s));
      break;
    case rxSSTVStatus:
      rxWidgetPtr->setSSTVStatusText(((rxSSTVStatusEvent*)e)->getStr());
      qmlUi::rxStatus(false,QString(((rxSSTVStatusEvent*)e)->getStr()).replace('\n',"  |  "));   // the phone's status is one line
      break;

    case startImageRX:
      addToLog("dispatcher: clearing RxImage",LOGDISPATCH);
      //      rxWidgetPtr->getImageViewerPtr()->createImage( ((startImageRXEvent*)e)->getSize(),QColor(0,0,128),imageStretch);
      rxWidgetPtr->getImageViewerPtr()->createImage( ((startImageRXEvent*)e)->getSize(),imageBackGroundColor,imageStretch);
      qmlUi::rxImageStarted(((startImageRXEvent*)e)->getSize().width(),((startImageRXEvent*)e)->getSize().height());
      lastCallsign="";
      positionNewPicture();
      break;
    case lineDisplay:
      {
        rxWidgetPtr->getImageViewerPtr()->displayImage();
        uint lineNbr=0;
        ((lineDisplayEvent*)e)->getInfo(lineNbr);
        qmlUi::rxLine(int(lineNbr));
        if(calibrationRx) emit sstvLineReceived();
      }
      break;
    case endSSTVImageRX:
      if(((endImageSSTVRXEvent*)e)->getMode()!=NOTVALID) positionPictureEnded();
      if(calibrationRx)
        {
          // the calibration dialog measures the picture: no saving, repeater or gallery handling
          emit sstvImageReceived((int)((endImageSSTVRXEvent*)e)->getMode());
        }
      else if(fileDecoderPtr && fileDecoderPtr->isBatch())
        {
          // headless decode from file: just keep the picture, none of the gallery / repeater / FTP handling
          fileDecoderPtr->imageDecoded(((endImageSSTVRXEvent*)e)->getMode());
        }
      else if(autoSave)
        {
          addToLog("dispatcher:endImage savingRxImage",LOGDISPATCH);
          saveRxSSTVImage(((endImageSSTVRXEvent*)e)->getMode());
        }
      qmlUi::rxImageEnded();
      break;

    case rxDRMStatus:
      drmStatusText=((rxDRMStatusEvent*)e)->getStr();
      rxWidgetPtr->setDRMStatusText(drmStatusText);
      if(drmStatusText.isEmpty()) {drmMicEText.clear(); positionNewPicture();}   // a new file begins: the burst of the last one is over
      if(drmMicEText.isEmpty()) rxWidgetPtr->setDRMMicEText(QString());
      qmlUi::rxStatus(true,drmMicEText.isEmpty() ? drmStatusText : drmStatusText+"  |  "+QString(drmMicEText).replace('\n',"  |  "));
      break;

    case rxMicE:
      positionBurst(((rxMicEEvent*)e)->getRecord(),((rxMicEEvent*)e)->getFrame());
      break;

    case rxDRMMicE:
      drmMicEText=((rxDRMMicEEvent*)e)->getStr();
      rxWidgetPtr->setDRMMicEText(drmMicEText);
      qmlUi::rxStatus(true,drmStatusText+"  |  "+QString(drmMicEText).replace('\n',"  |  "));
      break;

    case statusBarMsg:
      statusBarPtr->showMessage(((statusBarMsgEvent*)e)->getStr(),((statusBarMsgEvent*)e)->getTimeout());
      if(((statusBarMsgEvent*)e)->isNotice()) qmlUi::notice(((statusBarMsgEvent*)e)->getStr());
      break;
    case callEditor:
      addToLog(QString("editor: filename %1").arg(((callEditorEvent*)e)->getFilename()),LOGDISPATCH);
      openTemplateEditor(((callEditorEvent*)e)->getFilename());
      break;

    case txDRMNotify:
      txWidgetPtr->setDRMNotifyText(((txDRMNotifyEvent*)e)->getStr());
      break;
    case txDRMNotifyAppend:
      txWidgetPtr->appendDRMNotifyText(((txDRMNotifyAppendEvent*)e)->getStr());
      break;
    case txPrepareComplete:
      txWidgetPtr->prepareTxComplete(((txPrepareCompleteEvent *)e)->ok());
      break;
    case txStartFailed:
      txWidgetPtr->txStartFailed(((txStartFailedEvent *)e)->why());
      break;

    case templatesChanged:
      galleryWidgetPtr->changedMatrix(imageViewer::TEMPLATETHUMB);
      txWidgetPtr->setupTemplatesComboBox();
      break;

    case progressTX:
      txTimeCounter=0;
      addToLog(QString("dispatcher: progress duration=%1").arg(((progressTXEvent*)e)->getInfo()),LOGDISPATCH);
      prTimerIndex=startTimer(((progressTXEvent*)e)->getInfo()*10); // time in seconds -> times 1000 for msec,divide by 100 for progress
      break;

    case endImageTX:
      //addToLog("dispatcher: endTXImage",LOGDISPATCH);
      while(soundIOPtr->isPlaying())
        {
          qApp->processEvents();
        }
      addToLog("dispatcher: endTXImage",LOGDISPATCH);
      txWidgetPtr->slotStop();
      // drmTx::start() leaves "Sending <file>" up with no timeout; clear it now that the transmission is over
      if(statusBarPtr->currentMessage().startsWith("Sending ")) statusBarPtr->clearMessage();
      // the sound output lost part of the audio (a device that stopped or stalled, a buffer that ran dry): the transmission went out
      // incomplete, and nothing else would tell the operator (#229)
      if(soundBase::txFileName.isEmpty() && !soundIOPtr->txAborted && soundIOPtr->txLostSeconds()>0.05)
        {
          const QString lost=QString("Audio output problem: about %1 s of the transmission was not sent. The picture is incomplete; send it again.").arg(soundIOPtr->txLostSeconds(),0,'f',1);
          addToLog(QString("%1 (lost %2 frames, dropped %3 frames, %4 underruns, played %5 frames)").arg(lost).arg(soundIOPtr->txFramesLost.load()).arg(soundIOPtr->txFramesDropped.load()).arg(soundIOPtr->txUnderruns.load()).arg(soundIOPtr->txFramesPlayed.load()),LOGDISPATCH);
          statusBarPtr->showMessage(lost,30000);
        }
//      startRX();
      break;

    case displayDRMInfo:
      if(!slowCPU)
        {
          rxWidgetPtr->mscWdg()->setConstellation(MSC);
          rxWidgetPtr->facWdg()->setConstellation(FAC);
        }
      rxWidgetPtr->statusWdg()->setStatus();
      break;

    case displayDRMStat:
      DSPFLOAT s1;
      ((displayDRMStatEvent*)e)->getInfo(s1);
      rxWidgetPtr->sMeterPtr()->setValue(s1);
      break;

    case loadRXImage:
      {
        QString fn=((loadRXImageEvent *)e)->getFilename();
        rxWidgetPtr->getImageViewerPtr()->openImage(fn,false,false,false,true);
      }
      break;
    case moveToTx:
      {
        addToLog(QString("moveToTx: %1").arg(((moveToTxEvent *)e)->getFilename()),LOGDISPATCH);
        txWidgetPtr->setImageToSegment(((moveToTxEvent *)e)->getFilename(),((moveToTxEvent *)e)->getSegment());
      }
      break;
    case previewDRMImage:
      {
        // live preview of a DRM image that is still being received; the finished file replaces it later
        rxWidgetPtr->getImageViewerPtr()->openImage(((previewDRMImageEvent*)e)->getImage());
        qmlUi::rxImageShown();
      }
      break;
    case saveDRMImage:
      {
        QString info;
        ((saveDRMImageEvent*)e)->getFilename(fn);
        ((saveDRMImageEvent*)e)->getInfo(info);
        positionPictureEnded();
        if(fileDecoderPtr && fileDecoderPtr->isBatch())
          {
            // headless decode from file: just keep the file, none of the gallery / repeater / FTP handling
            fileDecoderPtr->drmImageDecoded(fn,info);
            break;
          }
        if(!rxWidgetPtr->getImageViewerPtr()->openImage(fn,false,false,false,false))
          {
            // simply save the file if it is not an image file
            if(uiMode::qml())
              {
                qmlUi::notice(QString("Saved file %1").arg(fn));
                break;
              }
            if(mbox==NULL) delete mbox;
            mbox = new QMessageBox(mainWindowPtr);
            mbox->setWindowTitle("Received file");
            mbox->setText(QString("Saved file %1").arg(fn));
            mbox->show();
            QTimer::singleShot(4000, mbox, SLOT(hide()));
            break;
          }
        saveImage(fn, info);
        qmlUi::rxImageShown();
        if(fileDecoderPtr && fileDecoderPtr->isActive()) fileDecoderPtr->drmImageShown();
        if(repeaterEnabled)
          {
            txWidgetPtr->sendRepeaterImage();
          }
      }
      break;

    case prepareFix:
      addToLog("prepareFix",LOGDISPATCH);
      startDRMFIXTx( ((prepareFixEvent*)e)->getData());
      break;
    case displayText:
      infoTextPtr->clear();
      infoTextPtr->setWindowTitle(QString("Received from %1").arg(drmCallsign));
      infoTextPtr->append(((displayTextEvent*)e)->getStr());
      infoTextPtr->show();
      break;

    case displayMBox:
      if(fileDecoderPtr && fileDecoderPtr->isBatch())
        {
          fileDecoderPtr->reportError(((displayMBoxEvent*)e)->getTitle(),((displayMBoxEvent*)e)->getStr());
          break;
        }
      if(uiMode::qml())
        {
          qmlUi::notice(((displayMBoxEvent*)e)->getTitle()+": "+((displayMBoxEvent*)e)->getStr());
          break;
        }
      if(mbox==NULL) delete mbox;
      mbox = new QMessageBox(mainWindowPtr);
      mbox->setWindowTitle(((displayMBoxEvent*)e)->getTitle());
      mbox->setText(((displayMBoxEvent*)e)->getStr());
      mbox->show();
      QTimer::singleShot(4000, mbox, SLOT(hide()));
      break;

    case displayProgressFTP:
      {
        if(((displayProgressFTPEvent*)e)->getTotal()==0)
          {
            delete progressFTP;
            progressFTP=NULL;
            break;
          }
        if(progressFTP==NULL)
          {
            progressFTP=new QProgressDialog("FTP Transfer","Cancel",0,0,mainWindowPtr);
          }
        progressFTP->show();
        progressFTP->setMaximum(((displayProgressFTPEvent*)e)->getTotal());
        progressFTP->setValue(((displayProgressFTPEvent*)e)->getBytes());
      }
      break;
    case notifyCheck:
      txWidgetPtr->startNotifyCheck(((notifyCheckEvent*)e)->getFilename());
      break;
    default:
      addToLog(QString("unsupported event: %1").arg(((baseEvent*)e)->description), LOGALL);
      break;
    }
  ((baseEvent *)e)->setDone();
}


void dispatcher::idleAll()
{
  APPLOG("qsstv-tx","idleAll");
  if(prTimerIndex>=0)
    {
      killTimer(prTimerIndex);
      prTimerIndex=-1;
    }
  // also when the timer has already run out: the bar then stands at 100 until the transmission really ends (#199)
  txWidgetPtr->setProgress(0);
  rigControllerPtr->activatePTT(false);
  rxWidgetPtr->functionsPtr()->stopAndWait();
  txWidgetPtr->functionsPtr()->stopAndWait();
}


void dispatcher::startRX()
{
  idleAll();
  if(!soundIOPtr->startCapture()) return; // no working capture device (issue #73)
  rxWidgetPtr->functionsPtr()->startRX();
}

/*!
  A transmission starts while an analog picture is arriving (#162: the user may start one whenever no transmission runs). idleAll()
  would throw the picture away, like the Stop button. Instead the capture is ended the way a headless --listen run ends it
  (soundBase::finishPictureOnStop): the receiver notices that the capture is over, hands the picture it is in the middle of to
  sstvRx::saveImage(), which keeps it when it meets Save if Complete, and goes idle. The receiver thread waits for this
  thread to take that picture, so the events are pumped here. A DRM reception, a repeater (its own picture would be sent from
  inside this call), a calibration and a headless run are left to idleAll().
*/
void dispatcher::finishReceivedPicture()
{
  if(transmissionModeIndex!=TRXSSTV || calibrationRx || repeaterEnabled) return;
  if(fileDecoderPtr && fileDecoderPtr->isBatch()) return;
  rxFunctions *rxf=rxWidgetPtr->functionsPtr();
  if(rxf->isIdle() || !rxf->sstvRxPtr->isReceivingImage()) return;
  addToLog("dispatcher: transmission over a picture that is arriving, finishing it first",LOGDISPATCH);
  soundBase::finishPictureOnStop=true;
  soundIOPtr->idleRX();
  QElapsedTimer waited;
  waited.start();
  while(!rxf->isIdle() && waited.elapsed()<3000)
    {
      qApp->processEvents();
      QThread::msleep(2);
    }
  soundBase::finishPictureOnStop=false;
}

bool dispatcher::startTX(txFunctions::etxState state)
{
  finishReceivedPicture();
  idleAll();
  if(!soundIOPtr->startPlayback())
    {
      // e.g. the wav save dialog was cancelled: nothing would drain the TX buffer
      // and the TX thread would block forever, so do not start the transmission
      startRX();
      return false;
    }
  rigControllerPtr->activatePTT(true);
  {
    // The position the Mic-E burst at the end reports: the one the picture was drawn with (txWidget::applyTemplate), taken here on the GUI
    // thread. Not the boxes as they are now: the GPS has gone on while the picture was prepared, and the burst would say another place.
    double lat=0,lon=0;
    const bool ok=txWidgetPtr->renderedPosition(lat,lon);
    txWidgetPtr->functionsPtr()->setMicEPosition(ok,lat,lon);
  }
  txWidgetPtr->functionsPtr()->startTX(state);
  return true;
}


void dispatcher::startDRMFIXTx(QByteArray ba)
{
  // only a running transmission stops it (#255): the receiver is busy by definition, the request has just been received
  if(txWidgetPtr->functionsPtr()->txBusy()) return;
  if(!txWidgetPtr->functionsPtr()->prepareFIX(ba)) return;
  startTX(txFunctions::TXSENDDRMFIX);
}

void dispatcher::startDRMTxBinary()
{
  if(txWidgetPtr->functionsPtr()->txBusy()) return;   // what is being received does not stop a user's transmission (#162); txWidget::slotBinary() has said so
  //TODO: this whole thing should probably live in txWidget::slotBinary
  QFileInfo finfo;
  int sizeOfFile;
  QString sizeStr;
  int txtime=0;
  QMessageBox mbox(mainWindowPtr);
  QPushButton *sendButton;

  dirDialog d((QWidget *)mainWindowPtr,"Binary File");
  QString filename=d.openFileName("","*");
  if(filename.isEmpty()) return;
  if(!txWidgetPtr->functionsPtr()->prepareBinary(filename)) return;

  txtime = txWidgetPtr->functionsPtr()->calcTxTime(true,0);
  finfo.setFile(filename);

  if (txtime > (3*60))
    mbox.setIcon(QMessageBox::Warning);

  mbox.setWindowTitle("TX Binary File");
  mbox.setText(QString("'%1'").arg(filename));
  sizeOfFile=finfo.size();
  if(sizeOfFile<1000)
    {
      sizeStr=QString("%1 bytes").arg(sizeOfFile);
    }
  else if(sizeOfFile<10000)
    {
      sizeStr=QString("%1 kB").arg(sizeOfFile/1000.0,3,'f',2);
    }
  else
    {
      sizeStr=QString("%1 kB").arg(sizeOfFile/1000.0,3,'f',1);
    }

  mbox.setInformativeText(QString("The file is %1 and will take %2 seconds on air to send").
                          arg(sizeStr).arg(txtime));

  if (useHybrid)
    sendButton = mbox.addButton(tr("Upload ready to transmit"), QMessageBox::AcceptRole);
  else
    sendButton = mbox.addButton(tr("Start Transmitting"), QMessageBox::AcceptRole);
  mbox.setStandardButtons(QMessageBox::Cancel);

  mbox.exec();
  if (mbox.clickedButton() == sendButton) {
      txWidgetPtr->functionsPtr()->prepareTX(txFunctions::TXPREPAREDRMBINARY);
    }
}



void dispatcher::logSSTV(QString call,bool fromFSKID)
{
  if(lastFileName.isEmpty())
    {
      return;
    }
  if(fromFSKID)
    {
      QDateTime dt(QDateTime::currentDateTime().toUTC());
      int diffsec=saveTimeStamp.secsTo(dt);
      if(diffsec<2)
        {
          logBookPtr->logQSO(call,"SSTV",lastFileName);
        }
      lastCallsign=call;
    }
  else
    {
      logBookPtr->logQSO(call,"SSTV","");
    }

}


void dispatcher::saveRxSSTVImage(esstvMode mode)
{
  QString info,s,fileName;
  QString shortModeName=getSSTVModeNameShort(mode);

  QTemporaryFile tfn;
  int m;
  QDateTime dt(QDateTime::currentDateTime().toUTC()); //this is compatible with QT 4.6
  dt.setTimeZone(QTimeZone::UTC);
  if (mode==NOTVALID)
    {
      lastFileName.clear();
      return;
    }
  if(repeaterEnabled)
    {
      txWidgetPtr->sendRepeaterImage(mode);
    }
  if(!autoSave)
    {
      lastFileName=shortModeName;
    }
  else
    {
      fileName=QString("%1/%2_%3.%4").arg(rxSSTVImagesPath).arg(shortModeName).arg(dt.toString("yyyyMMdd_HHmmss")).arg(defaultImageFormat);
      addToLog(QString("dispatcher: saveRxImage():%1 ").arg(fileName),LOGDISPATCH);
      rxWidgetPtr->getImageViewerPtr()->save(fileName,defaultImageFormat,true,false);
      if(QFileInfo::exists(fileName))
        {
          rxWidgetPtr->getImageViewerPtr()->setFilename(fileName);
          noiseReduce::saveConfidence(rxWidgetPtr->getImageViewerPtr()->confidenceMap(),fileName);   // for the clean-up later (issue #218)
        }

      info="";
      m=0;
      while (m<=NUMSSTVMODES && shortModeName!=SSTVTable[m].shortName) m++;
      if (m<=NUMSSTVMODES)
        info += SSTVTable[m].name;
      else
        info += shortModeName;

      if (!lastCallsign.isEmpty())
        info += " de "+lastCallsign;

      saveImage(fileName, info);
      lastFileName=QString("%1_%2.%3").arg(shortModeName).arg(dt.toString("yyyyMMdd_HHmmss")).arg(defaultImageFormat);
      saveTimeStamp= dt;
    }
  // Denoise (image chain) of the Receive tab (#218): in a worker thread, the receiver goes on; the result is shown here when it is ready
  if(autoCleanCopy) rxWidgetPtr->getImageViewerPtr()->denoiseReceived(autoSave && QFileInfo::exists(fileName) ? fileName : QString());
}

// --- the position of a picture: the Mic-E burst after it (#84) ---

void dispatcher::positionNewPicture()
{
  positionOpen=false;
  positionPicture.clear();
  positionRecord.clear();
}

void dispatcher::positionPictureEnded()
{
  positionPicture.clear();   // the file of the picture that ends is not known yet (saveImage() / pictureFile() tell)
  positionRecord.clear();
  positionOpen=true;
  positionSince.start();
}

// The burst follows the picture (behind the FSK ID and the CW), at most a couple of minutes later: a burst that comes much later, or
// before any picture, is somebody else's. It is held until the picture has a file (not saved yet, or saved by hand later).
void dispatcher::positionBurst(const QByteArray &record,const QByteArray &frame)
{
  if(!positionOpen || positionSince.hasExpired(120000)) return;
  positionRecord=record;
  if(!frame.isEmpty())   // the APRS programs on the KISS and AGWPE ports (#241)
    {
      kissServer::instance().send(frame);
      agwServer::instance().send(frame);
#ifndef Q_OS_ANDROID
      kissSerial::instance().send(frame);
#endif
    }
  if(!positionPicture.isEmpty() && !picturePosition::write(positionPicture,record))
    addToLog(QString("dispatcher: cannot write %1").arg(picturePosition::sidecarName(positionPicture)),LOGDISPATCH);
}

void dispatcher::pictureFile(const QString &file)
{
  positionPicture=file;
  if(!positionRecord.isEmpty()) picturePosition::write(file,positionRecord);
}

void dispatcher::saveImage(QString fileName, QString infotext)
{
  pictureFile(fileName);
#ifdef Q_OS_ANDROID
  platformFiles::exportToGallery(fileName);   // the picture also shows up in the phone's gallery (Pictures/QSSTV-Experimental)
#endif
  // filename is the name of the original file in hybrid mode
  QFileInfo info(fileName);
  QString fn=QDir::tempPath()+"/"+info.baseName()+"."+ftpDefaultImageFormat;
  galleryWidgetPtr->putRxImage(fileName);
  qmlUi::rxImageSaved(fileName);
  txWidgetPtr->setPreviewWidget(fileName);
  if(enableFTP)
    {
      QImage *imp = rxWidgetPtr->getImageViewerPtr()->getImagePtr();
      QImage im;

      if (imp && imp->width())
        {
          // the original source image is available, possibly in higher quality
          // than the displayed image. Only for DRM Images.
          im = QImage(imp->convertToFormat(QImage::Format_RGB32));
        }
      else {
          // Uses the displayed image in whatever quality is displayed.
          // Applies to SSTV images.
          rxWidgetPtr->getImageViewerPtr()->save(fn,ftpDefaultImageFormat,true,false);
          im = QImage(fn);
        }
      QString text, remoteDir;
      QPainter p;
      double freq=0;
      int pixelSize, height, width;
      rigControllerPtr->getFrequency(freq);
      text = QString("%1 UTC %2 kHz ").arg(QDateTime::currentDateTime().toUTC().toString("hh:mm ddd MMM d, yyyy")).arg(freq/1000,1,'f',0);

      if (transmissionModeIndex==TRXSSTV)
        {
          remoteDir = ftpRemoteSSTVDirectory;
        }
      else
        {
          remoteDir = ftpRemoteDRMDirectory;
        }
      if (!infotext.isEmpty()) text += " "+infotext;
      // Limit uploaded size
      if ((im.width() > 960) || (im.height() > 768)) {
          im = im.scaled(960,768, Qt::KeepAspectRatio);
        }
      // Stamp text over the top left of the image
      // and keep it the same portion, unless the
      // font would be unreadable
      QFont font("Arial");
      pixelSize = 9 * im.width()/320;
      if (pixelSize<8) pixelSize=8;
      font.setPixelSize(pixelSize);
      QFontMetrics fontm(font);
#if QT_VERSION < QT_VERSION_CHECK(5, 11, 0)
      width = fontm.width(text) + 6;
#else
      width = fontm.horizontalAdvance(text) + 6;
#endif
      height= fontm.height() + 2;
      p.begin(&im);
      p.setPen(Qt::black);
      p.fillRect(0,0,width,height, Qt::black);
      p.setPen(Qt::white);
      p.setBrush(Qt::white);
      p.setFont(font);
      p.drawText(2,height-fontm.descent()-1, text);
      im.save( fn, ftpDefaultImageFormat.toUpper().toLatin1().data());
      p.end();
      uploadToRXServer(remoteDir, fn);
    }
}

void dispatcher::uploadToRXServer(QString remoteDir, QString fn)
{
  // todo ftp
  QString uploadDestinationFile=fn;
  uploadSourceFile=fn;
  if(ff.isBusy()) return;
  ff.setupFtp("FTP Upload to server",ftpRemoteHost,ftpPort,ftpLogin,ftpPassword,remoteDir);

  QImage im(1,QDateTime::currentDateTime().time().minute(),QImage::Format_RGB32);
  im.fill(Qt::black);
  QByteArray ba;
  QBuffer buffer(&ba);
  buffer.open(QIODevice::WriteOnly);
  im.save(&buffer, "JPG");
  ff.uploadData(ba,"checknew.jpg",false,false);
  if(ftpSaveFormat==FTPIMAGESEQUENCE)
    {
      ff.listFiles("image*",false);
    }
  else
    {
      ff.uploadFile(uploadSourceFile,uploadDestinationFile,false,true);
    }
}


void dispatcher::slotRenameListing(bool err)
{
  int i;
  if(err) return;
  QList <QUrlInfo> images;
  QString extension="";

  if(addExtension) extension="."+ftpDefaultImageFormat.toLower();
  images=ff.getListing();
  QString src,dst;
  for(i=ftpNumImages;i>1;i--)
    {
      src=QString("image%1%2").arg(i-1).arg(extension);
      dst=QString("image%1%2").arg(i).arg(extension);
      if(inList(images,src))
        {
          ff.rename(src,dst,false,false);
        }
    }
  ff.uploadFile(uploadSourceFile,"image1"+extension,false,true);
}



bool dispatcher::inList(QList <QUrlInfo> lst,QString fn)
{
  int i;
  for(i=0;i<lst.count();i++)
    {
      if(lst.at(i).name()==fn) return true;
    }
  return false;
}



void dispatcher::showOffLine()
{
  if(!enableFTP) return;
  ff.setupFtp("FTP Show Offline",ftpRemoteHost,ftpPort,ftpLogin,ftpPassword,ftpRemoteSSTVDirectory);
  QImage im(2,QDateTime::currentDateTime().time().minute(),QImage::Format_RGB32);
  im.fill(Qt::black);
  QByteArray ba;
  QBuffer buffer(&ba);
  buffer.open(QIODevice::WriteOnly);
  im.save(&buffer, "JPG");
  ff.uploadData(ba,"checknew.jpg",true,false);
  ff.changePath("/"+ftpRemoteDRMDirectory,true);
  ff.uploadData(ba,"checknew.jpg",true,true);
}


void dispatcher::timerEvent(QTimerEvent *event)
{
  if(event->timerId()==prTimerIndex)
    {
      txWidgetPtr->setProgress(++txTimeCounter);
      if(txTimeCounter>=100)
        {
          // the estimate has elapsed: stay full until the transmission ends, idleAll() clears the bar (#199)
          killTimer(prTimerIndex);
          prTimerIndex=-1;
        }
    }
}



