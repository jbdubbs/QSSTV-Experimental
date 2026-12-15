#ifndef DISPATCHER_H
#define DISPATCHER_H
#include "dispatchevents.h"
#include "appglobal.h"
#include <QByteArray>
#include "textdisplay.h"
#include "txfunctions.h"
#include "ftpfunctions.h"
#include <QPointer>
#include <QElapsedTimer>
class TemplateEditor;
class imageViewer;


#include <QProgressDialog>


/**
@author Johan Maes
*/
class dispatcher : public QObject
{
  Q_OBJECT

public:

  dispatcher();
  ~dispatcher();
  void init();
  void idleAll();
  /** an analog picture is arriving: stop the receiver so that the part received so far is kept when it meets Save if Complete (idleAll() would throw it away) */
  void finishReceivedPicture();
  void startRX();
  bool startTX(txFunctions::etxState state);
  void readSettings();
  void writeSettings();
  void customEvent( QEvent * e );
#ifdef Q_OS_ANDROID
  /** the app is in front again: show what the events skipped while it was out of sight (the last receiver status, the picture) */
  void appResumed();
#endif
  void startDRMFIXTx(QByteArray ba);
  void startDRMTxBinary();
  //  void startDRMHybridTx(QString fn);
  //  void startDRMHybridText(QString txt);
  //  void sendSweepTone(double duration,double lowerFreq,double upperFreq);
  void saveImage(QString fileName, QString infotext);
  /** the picture that was just received is in this file (saveImage() says so itself; the decode from file does not go through it): its position is written next to it when a Mic-E burst follows (#84) */
  void pictureFile(const QString &file);
  void uploadToRXServer(QString remoteDir, QString fn);
  void logSSTV(QString call, bool fromFSKID);
  void showOffLine();
  /** opens the template editor (or raises the open one) and loads fileName into it; an empty name starts a new template */
  void openTemplateEditor(const QString &fileName);
  /** closes the template editor if it is open, asking about unsaved changes; false if the user cancelled (the program should not quit then) */
  bool closeTemplateEditor();
  /** calibration: while set, a received SSTV picture is announced with sstvImageReceived() and not saved */
  void setCalibrationRx(bool on) {calibrationRx=on;}
//  eftpResult notifyRXDone;
//  eftpResult hybridTxDone;
//  eftpResult hybridRxDone;
//  eftpResult notifyTxDone;


signals:
  void sstvLineReceived();            //!< a line was drawn in the RX picture; only while setCalibrationRx(true)
  void sstvImageReceived(int mode);   //!< a picture was completed (NOTVALID if too few lines); only while setCalibrationRx(true)

private slots:
#ifndef Q_OS_ANDROID
  void slotTemplateSaved();
#endif
//  void slotRXNotification(QString info);
  void slotRenameListing(bool err);

private:
  QString drmStatusText,drmMicEText;   // what the drm tab shows; the phone has one line for both (#84)
#ifdef Q_OS_ANDROID
  QString missedSSTVStatus;    // the newest rxSSTVStatus text that came while the app was out of sight
  bool missedStatus=false;
  bool missedPicture=false;
#endif
  void saveRxSSTVImage(esstvMode mode);
  // The Mic-E burst after a picture is its position (#84): <picture file>.json next to the picture. The burst comes after the
  // picture was saved, or before it is when the picture is saved by hand later.
  void positionNewPicture();                    //!< a picture begins: what was held for the last one is over
  void positionPictureEnded();                  //!< a picture is complete: a burst that follows is its position
  void positionBurst(const QByteArray &record,const QByteArray &frame); //!< a burst was heard: its position goes next to the picture and to the APRS program (#241)
  QString positionPicture;                      //!< the file of the picture that ended, once it is saved
  QByteArray positionRecord;                    //!< the burst heard after it
  QElapsedTimer positionSince;                  //!< since the picture ended
  bool positionOpen=false;
  bool inList(QList <QUrlInfo> lst,QString fn);
  void timerEvent(QTimerEvent *event);
  bool calibrationRx=false;
#ifndef Q_OS_ANDROID
  QPointer<TemplateEditor> templateEditor;   // clears itself when the window is closed
#endif
  int txTimeCounter;
  int prTimerIndex;
  textDisplay *infoTextPtr;
  QMessageBox *mbox;
  QProgressDialog *progressFTP;
  QString lastFileName;
  QString lastCallsign;
  QDateTime saveTimeStamp;
  ftpFunctions ff;
  QString uploadSourceFile;
};
#endif

