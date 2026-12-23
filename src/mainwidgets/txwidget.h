#ifndef TXWIDGET_H
#define TXWIDGET_H


#include "imageviewer.h"
#include "sstvparam.h"
#include "txfunctions.h"
#include "drmtransmitter.h"
#include "ui_txwidget.h"
#include "ftpfunctions.h"

#include "qglobal.h"

#include <QWidget>
#include <QVector>
#include <QTimer>
#include <QElapsedTimer>
#include "beaconcapture.h"

enum etxMode {TXUPLOAD,TXBINARY,TXNORMAL};

#define NOTIFYCHECKINTERVAL 15*1000
#define NUMBEROFNOTIFYCHECKS 4

//#define DRMMAXSIZE 100000
//#define DRMMINSIZE 3000



class drmTransmitter;
namespace Ui {
class txWidget;
}

class txWidget : public QWidget
{
  Q_OBJECT

public:
  explicit txWidget(QWidget *parent = 0);
  ~txWidget();
  void init();
  //! only the tab of mode "busy" stays selectable (-1: all tabs)
  void setModeLock(int busy);
//  void startTX(bool st, bool check=true);
  void prepareTx();
  void prepareTxComplete(bool ok);
  //! the TX thread could not prepare the picture after the transmission had started (txFunctions::startFailed()): say why, and put everything back as Stop does (#166)
  void txStartFailed(const QString &why);
  void writeSettings();
  void readSettings();
  //! Configuration > GPS may have another position format now: the Lat and Long boxes are converted to it (in both directions)
  void positionFormatChanged();
  void updateGpsButton();   //!< looks of the GPS button: green (positions arrive), amber (on, no position now), plain (off or the GPS is not set up)
  //! Configuration > GPS may have changed (enabled, port, baud rate): the tracking is restarted with the new settings, or stopped when the GPS is no longer usable
  void gpsSettingsChanged();
  //! the GPS button is on: the GPS is read all the time and the Lat and Long boxes follow it
  bool gpsTracks() const {return gpsTracking;}
  void setGpsTracking(bool on);   //!< the GPS button, set from the Qt Quick settings: the same as pressing it, without the box
  //! what the city and state lookup is doing, for the Position page of the Qt Quick settings (#188)
  enum PlaceState {PLACEIDLE,PLACELOOKING,PLACEFAILED};
  int placeLookupState() const {return placeState;}
  QString placeLookupReason() const {return placeReason;}   //!< why the last lookup failed (PLACEFAILED)
  QString placeNow() const;                                  //!< the place the pictures carry now (the %g macro), empty when there is none
  //! "Look up city and state" was just switched on: the place of the position in the boxes is asked for at once, so it can be seen working
  void lookupPlaceNow();
  //  void repeat(QImage *im,esstvMode sm);
  void sendRepeaterImage(esstvMode rxMode=NOTVALID);
  void setImage(QImage *ima);
  void setImage(QString fn);
  void setImageToSegment(QString fn,int seg);   // seg -1: first empty grid segment (else 0)
  int txGridSegments() const;
  void setImages(const QStringList &files);   // multi-select from the gallery: fills the TX grid segments
  void setProgress(uint prg);
  int txSeconds() const {return lastTxSeconds;}   //!< what the picture takes to send, in seconds (0: no picture yet)
  void setupTemplatesComboBox();
  void setPreviewWidget(QString fn);
  void refreshReplay();
  void setSettingsTab();
  txFunctions *functionsPtr() {return txFunctionsPtr;}
  imageViewer *getImageViewerPtr(){ return imageViewerPtr;}
  //! The position the picture that is sent was drawn with (imageViewer::renderedPosition()): what the Mic-E burst at the end reports
  bool renderedPosition(double &lat,double &lon) const {return imageViewerPtr->renderedPosition(lat,lon);}
  //! Configuration was closed with OK: CW, the FSK ID and VOX (the leading tone) change how long a transmission takes
  void idSettingsChanged() {updateTxTime();}
  QString getPreviewFilename();
  void txTestPattern(etpSelect sel);
  void startNotifyCheck(QString tmask);
  //! calibration: send a generated picture in the given mode through the normal SSTV TX path; the user's own TX picture, mode and template setting are put back when it ends (calibrationTxFinished) or on abortCalibrationTx()
  bool sendCalibrationImage(esstvMode mode,const QImage &image);
  //! headless --encode --drm: jp2Bytes (0 = the size slider setting) is the size the picture is compressed to; send the picture as a DRM transmission with these parameters (combo-box indices); ends like a calibration transmit (calibrationTxFinished)
  bool sendDrmTestImage(const drmTxParams &params,const QImage &image,uint jp2Bytes=0,int encoding=-1);   // encoding: -1 keeps the setting, else imageViewer::drmEncodingType
  void abortCalibrationTx();
  bool calibrationTxActive() const {return calTxActive;}

  void setDRMNotifyText(QString txt)
  {
    ui->txNotificationList->setPlainText(txt);
  }
  void appendDRMNotifyText(QString txt)
  {
    ui->txNotificationList->appendPlainText(txt);
  }

  //  bool prepareHybrid(QString fn);
  void copyProfile(drmTxParams d);
  void setProfileNames();
  void reloadProfiles();
  void changeTransmissionMode(int rxtxMode);


  //  void test();
  //  void sendFIX();
#ifndef Q_OS_ANDROID   // Widgets dialogs the Qt Quick screens do not reach (#215)
  void sendBSR();
  void sendWfText();
#endif
  void sendWFID();
  void sendCWID();
  //! WA8LMF Beacon Mode (#160): useCamera sends a live camera picture, else the picture on this tab; both with the template and settings of the tab
  void startBeacon(int minutes,bool useCamera);
  void stopBeacon();
  bool beaconActive() const {return beaconRunning;}
  bool beaconIsPaused() const {return beaconPaused;}
  bool beaconWithCamera() const {return beaconUsesCamera;}
  int beaconInterval() const {return beaconMinutes;}
  //! the Qt Quick Transmit screen shows the picture (this widget is never shown there): the live camera picture may be put on it
  void setLiveHostShown(bool shown) {liveHostShown=shown;}

public slots:
  void slotGetTXParams();
  void slotGetParams();
  void slotStart();
  void slotStartStop();   //!< the Play/Stop button: Stop while a transmission runs, else Start
  void slotUpload();
  void slotStop();
  //  void slotDisplayStatusMessage(QString);
#ifndef Q_OS_ANDROID
  void slotGenerateSignal();
  void slotSweepSignal();
#endif
  void slotGenerateRepeaterTone();
  void slotEdit();
#ifndef Q_OS_ANDROID
  void slotEditTemplate();
  void slotNewTemplate();
#endif
  //  void slotReplay();
  void slotRepeaterTimer();
  void slotFileOpen();
  void slotPicturesDropped(const QStringList &files,int segment);   //!< picture files dragged onto the picture (#230); segment: the grid cell they were dropped on
#ifndef Q_OS_ANDROID
  void slotSnapshot();
  void slotBeacon();          //!< the Beacon button: starts WA8LMF Beacon Mode (after asking what and how often), or stops it
#endif
  void slotBeaconPause();     //!< the Pause / Resume button: the countdown stops and goes on from where it was
  void slotBeaconSendNow();   //!< the camera button of the beacon: the next picture goes out now
  void slotBeaconTick();
  void slotBeaconTimer();
  void slotBeaconFrame(const QImage &image);
  void slotBeaconLive(const QImage &image);
  void slotBeaconFailed(const QString &reason);
  void slotBeaconRecovered();
  void slotGpsToggle();
  void slotGpsPosition(double lat,double lon);
  void slotGpsTrackingState(int state,const QString &reason);
  void slotPlaceReady(bool ok,const QString &place,const QString &reason);
  void slotPositionEdited();
  void slotQuality(int step);
  void slotScale(int index);
  void slotSizeApply();
  void slotSizeReleased();
  void slotCompressionReady();
  void slotTransmissionMode(int rxtxMode);
  void slotProfileChanged(int );

  void slotModeChanged(int);
  void slotResizeChanged(int);
  void slotGridChanged(int);
  void slotOfdmLengthChanged(int);
  // for the Qt Quick screen, which has no boxes of its own
  int ofdmPreviewLevel() const;                 //!< 0 off, 1 strong, 2 typical, 3 weak
  void setOfdmPreviewLevel(int level);
  void setOfdmSeconds(int seconds);
  void refreshOfdmPreview() {updateOfdmPreview();}   //!< the smoothing of the receiver was switched (Quality Enhance): the preview is made again             //!< the Length of JB31 (the box follows, and everything that depends on it)
  void slotOfdmPreviewChanged(int);
  void slotOfdmPreviewTimer();
  void slotOfdmPreviewReady(int generation,QImage img,double psnr,bool ok);
  void slotBinary();
  void slotHybridToggled();
  void slotNotifyTimeout();
  void slotListingDone(bool err);


private slots:
  void slotRepaterDelay();
    void slotImageChanged();
    void slotEncodingChanged(int enc);
    void slotSaveSettings();

signals:
  void modeSwitch(int);
  void txStopped();
  void progressChanged(int percent); //!< TX progress 0..100 (calibration dialog)
  void ofdmPreviewChanged();         //!< the preview of an analog OFDM picture was made, taken away, or is being made again (Qt Quick screen)
  void txTimeChanged();              //!< the time the picture takes (txSeconds()) or the picture itself changed (Qt Quick screen)
  void placeStateChanged();          //!< the city and state lookup started, answered or failed (the Position page of the Qt Quick settings)
  void calibrationTxFinished();
  void calibrationTxFailed(const QString &why); //!< a calibration / --encode transmission could not start or went wrong; calibrationTxFinished() follows
  void beaconCountdownChanged(const QString &text,bool error); //!< status bar text for the running webcam beacon (countdown, or the reason it is not transmitting); empty: not running

private:
  void convertPosition(int format);
  //! writes the Transmit tab choices as they are (writeSettings() first reads the boxes and re-applies the template)
  void saveSettings();
  //! a choice on the tab changed: it is written a moment later, so it survives a shutdown, kill or crash as well as a quit
  void scheduleSettingsSave();
  void initView();
  void setParams();
  void applyTemplate();
  void updateTxTime();
  void rebuildModeComboBox();
  void updateGridControl();
  void startTxImage();
  //! a transmit button was pressed while a transmission is running: true, after saying so in the status bar; what is being received does not count (#162)
  bool busyNotice();
  //! somebody pressed Start and can read a box: not a repeater, not a headless run
  bool attendedTx() const;
  //! the transmitter could not be started: the status bar says why, and a box too when somebody pressed the button (#162)
  void startFailedNotice(bool attended);
public:
  //! what the box says when there is no working sound output: the place it names is the one of the interface that is showing
  static QString noSoundOutputText();
private:
  void restoreAfterCalibrationTx();
  void enableButtons(bool enable);
  //! a scheduled beacon could not transmit: report it, and retry in 30 s
  void beaconSkipped(const QString &reason);
  void beaconRestartInterval();
  void beaconArm(int ms);       //!< starts the beacon timer; while paused the time is kept for Resume instead
  void beaconShoot();           //!< the checks and the camera frame of one beacon picture, scheduled or sent now
  void beaconTransmitLoaded();
  //! the live camera picture may replace the Transmit picture now (no picture is on its way to the air or being waited for)
  bool liveAllowed() const;
  //! a transmission is over (or never started): the camera picture is shown live again
  void resumeLive();
  //! the GPS is set up and enabled in Configuration > GPS
  bool gpsUsable() const;
  //! asks for the city and state of the position in the Lat and Long boxes, when that lookup is on; the result comes back in slotPlaceReady(). Nothing waits for it.
  bool requestPlace();
  //! the Lat and Long boxes follow the GPS while the button is on: they cannot be typed in then
  void updatePositionBoxes();
  void updateBeaconUi();

  Ui::txWidget *ui;
  bool calTxActive=false;
  bool replayStale=false;   // a new RX picture arrived while the transmitter was busy: the replay slot is redrawn when it is done
  QImage calSavedImage;
  bool calSavedValid=false;
  QString calSavedFile;
  esstvMode calSavedMode=NOTVALID;
  bool calSavedUseTemplate=false;
  double calSavedZoom=1.0;   // the Free framing of the picture: openImage() puts it back to the whole picture
  QPointF calSavedPan;
  txFunctions *txFunctionsPtr;

  QTimer *repeaterTimer;
  QTimer beaconTimer;           // single shot: next picture (first one, interval, or 30 s retry)
  QTimer beaconTick;            // 1 s, drives the countdown
  int beaconMinutes=0;
  QString beaconError;          // why the last beacon attempt failed; shown instead of the countdown until an attempt succeeds
  QString beaconCameraProblem;  // the camera is lost and being reopened; shown in place of the countdown, the schedule goes on
  bool beaconRunning=false;
  bool liveHostShown=false;
  bool beaconUsesCamera=true;  // the pictures come from the live camera; false: the picture on this tab is sent every time
  bool beaconPaused=false;      // the user paused the countdown: the camera and the live picture go on
  int beaconPausedLeft=0;       // ms the timer had left when it was paused (or was armed while paused)
  bool beaconHold=false;        // the camera is on and the first picture waits for the 10 s to pass
  beaconCapture beaconCap;      // on for as long as the beacon runs: the live picture on this tab, and the newest frame for each beacon picture
  bool txLocked=false;          // prepareTx() locked the controls: a picture is being prepared or sent, so it must not change (the TX thread reads it)
  bool txRunning=false;         // the transmitter was started and slotStop() has not run yet: the Play/Stop button shows the red Stop (#200)
  void updateStartStopButton();
  bool livePaused=false;        // the user loaded a picture of their own: no live picture until the transmission is over
  qint64 liveKey=0;             // cacheKey() of the TX picture the live picture last put there; another one means the user loaded a picture
  bool beaconPending=false;     // a beacon picture is on its way through prepareTx()/startTxImage()
  bool gpsTracking=false;       // the GPS button is on: the GPS is read all the time (saved as TX/gpsAutoRead, the key of an earlier version of the button)
  int gpsTrackState=-1;         // last gpsReader::trackState reported while tracking, -1 before the first one
  QString gpsTrackReason;       // ... and its reason, for the tooltip
  QFont gpsButtonFont;          // the font of the GPS button before it got a style sheet, kept in every sheet
  QString gpsBaseSheet;         // the sheet styleToolButtons() gave the GPS button (empty except on Windows): the sheets of its colors come after it
  QString pauseBaseSheet;       // the same for the beacon Pause / Resume button
  QString beaconBaseSheet;      // the same for the Beacon button
  bool placeAwaiting=false;     // a place lookup of this widget is in flight (the Test button of Configuration > GPS does not count)
  int placeState=PLACEIDLE;     // what the lookup of this widget is doing (shown on the Position page of the Qt Quick settings)
  QString placeReason;          // ... and why it failed
  bool placeCellKnown=false;    // placeLat / placeLon hold the position of the last lookup started by the tracking
  double placeLat=0,placeLon=0;
  QElapsedTimer placeFailedAt;  // when the last lookup of the tracking failed: not tried again for a minute (no request every second when offline)
  QString latBoxTip,lonBoxTip;  // the tooltips of the Lat and Long boxes (the boxes say they are set by the GPS while it is followed)
  QString placeKey;             // the Lat and Long text that the last lookup was for: a box that is left unchanged asks nothing
  int positionFormat=0;         // the format (coordinateFormat) that the Lat and Long boxes were last written in
  QTimer repeaterTxDelayTimer;
  // JB31: the picture as it would be received (aofdm::simulateReception), made in a thread, shown over the picture on the tab (imageViewer::setReceptionPreview)
  void updateOfdmPreview();           //!< something it depends on has changed: make it again soon (or take it away, when it is off or the mode is another)
  void stopOfdmPreview(bool switchOff);
  QTimer ofdmPreviewTimer;
  int ofdmPreviewGeneration=0;
  bool ofdmPreviewRunning=false,ofdmPreviewDirty=false;
  volatile bool ofdmPreviewCancel=false;
  QThread *ofdmPreviewThread=nullptr;
  int repeaterIndex;
  QImage resultImage;

  imageViewer *imageViewerPtr;
  int lastTxSeconds=0;
  bool qualityLocked=true;             // the Quality slider and the resolution box are off (not DRM, or a transmission is running)
  void updateQualityControls();
  void useByteTarget(uint bytes);
  void applyCompression();
  int qualityStep=DRMQUALITYDEFAULT;   // the DRM Quality slider, 1..20 (saved as TX/drmQuality)
  int scaleIndex=DRMSCALEAUTO;         // the resolution box: Auto, 1/1, 1/2 ... (saved as TX/drmScale)
  bool byteTarget=false;               // the repeater sends by a size in bytes; the next move of the slider or the next picture ends it
  uint byteTargetSize=5000;
  bool sizeChanged;
  QTimer sizeApplyTimer;
  etxMode doTx;
  ftpFunctions ff;
  QTimer notifyTimer;
  int numberOfNotifyChecks;
  QString mask;
  esstvMode txMode;
  bool notifyBusy;
  bool repeaterIdleImage;
  float fileSize;

  // Step 17: index -> esstvMode map for the (possibly filtered)
  // sstvModeComboBox, rebuilt by rebuildModeComboBox() -- see that
  // function's comment for why a direct index-to-enum cast no longer
  // works once the list can be filtered.
  QVector<esstvMode> txModeList;
  int gridLayout=0;
  int framing=0;                 // Stretch, Crop, Fit or Free: the default for every picture and grid cell (saved as TX/framing)
  QString templateName;          // the template that was selected last (saved as TX/templateName): the list changes, an index would not follow
  int drmProfileIndex=0;         // the DRM profile that was selected last (saved as TX/drmProfile)
  bool drmParamsSaved=false;     // the settings file has DRM options: they are not replaced by profile 0
  QTimer settingsSaveTimer;      // single shot: writes the settings a moment after the last change
  bool settingsReady=false;      // init() is done: control changes before that are the program setting up, not the user

};

#endif // TXWIDGET_H















