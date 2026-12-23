#ifndef TXCONTROLLER_H
#define TXCONTROLLER_H

#include <QImage>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QQmlEngine;
class QJSEngine;

/*!
  The Transmit screen's view of the transmitter ("TxController" in QML): the picture that will be sent, the mode and what it takes,
  the details that go on the picture, the progress of a transmission. It reads and drives txWidget and its image viewer (kept built
  and never shown), the way RxController does for the receiver.
*/
class TxController : public QObject
{
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON
  Q_PROPERTY(bool hasPicture READ hasPicture NOTIFY pictureChanged)
  Q_PROPERTY(int pictureRevision READ pictureRevision NOTIFY pictureChanged)
  Q_PROPERTY(int mode READ mode WRITE setMode NOTIFY modeChanged)                //!< the analog mode (esstvMode)
  // JB31 (analog OFDM): how long it is sent, and the picture of how it would be received (aofdm::simulateReception, made in txWidget)
  Q_PROPERTY(bool ofdm READ ofdm NOTIFY modeChanged)                             //!< the mode is an analog OFDM one: Length and Preview are offered
  Q_PROPERTY(int ofdmSeconds READ ofdmSeconds WRITE setOfdmSeconds NOTIFY ofdmChanged)      //!< the Length of the mode (each analog OFDM mode has its own)
  Q_PROPERTY(int ofdmMin READ ofdmMin NOTIFY modeChanged)
  Q_PROPERTY(int ofdmMax READ ofdmMax NOTIFY modeChanged)
  Q_PROPERTY(QVariantList ofdmQuick READ ofdmQuick NOTIFY modeChanged)                       //!< a few lengths to choose from at a touch
  Q_PROPERTY(int ofdmPreviewLevel READ ofdmPreviewLevel WRITE setOfdmPreviewLevel NOTIFY ofdmChanged)   //!< 0 off, 1 strong, 2 typical, 3 weak signal
  Q_PROPERTY(bool ofdmPreviewShown READ ofdmPreviewShown NOTIFY ofdmChanged)     //!< there is a preview to paint over the picture
  Q_PROPERTY(bool ofdmPreviewBusy READ ofdmPreviewBusy NOTIFY ofdmChanged)       //!< it is for what was before and is being made again
  Q_PROPERTY(QString ofdmPreviewCaption READ ofdmPreviewCaption NOTIFY ofdmChanged)
  Q_PROPERTY(int ofdmPreviewRevision READ ofdmPreviewRevision NOTIFY ofdmChanged)
  Q_PROPERTY(QString modeName READ modeName NOTIFY modeChanged)
  Q_PROPERTY(QString pictureSize READ pictureSize NOTIFY modeChanged)            //!< "320 x 256"
  Q_PROPERTY(QVariantList favorites READ favorites CONSTANT)                     //!< [{mode, name}] shown as chips
  Q_PROPERTY(QString timeText READ timeText NOTIFY timeChanged)                  //!< "1 min 54 s", or empty without a picture
  Q_PROPERTY(bool sending READ sending NOTIFY sendingChanged)
  Q_PROPERTY(qreal progress READ progress NOTIFY progressChanged)                //!< 0 to 1
  Q_PROPERTY(QString remainingText READ remainingText NOTIFY progressChanged)    //!< "0:42", empty when the time is not known
  Q_PROPERTY(QString totalText READ totalText NOTIFY progressChanged)            //!< what the whole transmission takes
  Q_PROPERTY(bool sampleActive READ sampleActive NOTIFY sampleChanged)           //!< the Settings test picture is on its way (#240)
  Q_PROPERTY(QString sampleError READ sampleError NOTIFY sampleChanged)          //!< why the last test picture was not sent; empty when it was or none was tried (#240)
  Q_PROPERTY(QString toolName READ toolName NOTIFY toolChanged)                  //!< while a tone, text or CW is sent: what it is; empty for a picture
  Q_PROPERTY(bool useTemplate READ useTemplateOn WRITE setUseTemplate NOTIFY detailsChanged)
  Q_PROPERTY(bool templateOn READ templateOn NOTIFY detailsChanged)   //!< a template is on the picture: switched on and there is one to use
  Q_PROPERTY(QString templateName READ templateName NOTIFY detailsChanged)   //!< the template that goes on the picture; empty when there is none
  Q_PROPERTY(QString templateFile READ templateFile NOTIFY detailsChanged)   //!< its file
  Q_PROPERTY(QString toCall READ toCall WRITE setToCall NOTIFY detailsChanged)
  Q_PROPERTY(QString toOperator READ toOperator WRITE setToOperator NOTIFY detailsChanged)
  Q_PROPERTY(QString report READ report WRITE setReport NOTIFY detailsChanged)
  Q_PROPERTY(QString detailsSummary READ detailsSummary NOTIFY detailsChanged)   //!< "NT0Y · To W1AW · 59"
  // how the picture is fitted to the mode's frame (#177): Stretch, Crop, Fit or Free (zoom and pan)
  Q_PROPERTY(int framing READ framing WRITE setFraming NOTIFY framingChanged)             //!< 0 Stretch, 1 Crop, 2 Fit, 3 Free; a single DRM picture is always Free
  Q_PROPERTY(bool framingChoice READ framingChoice NOTIFY framingChanged)                 //!< the four choices are offered (not for a single DRM picture)
  Q_PROPERTY(bool framingFree READ framingFree NOTIFY framingChanged)                     //!< the picture can be pinched and dragged
  Q_PROPERTY(bool framingMoved READ framingMoved NOTIFY framingChanged)                   //!< zoom and pan are not the whole picture centered
  Q_PROPERTY(bool cameraOpen READ cameraOpen WRITE setCameraOpen NOTIFY cameraOpenChanged)   //!< the camera screen is showing
  Q_PROPERTY(bool cameraAvailable READ cameraAvailable CONSTANT)                              //!< the device has a camera
  // WA8LMF Beacon Mode (#160): the picture on this screen, or the live camera, sent again and again
  Q_PROPERTY(bool beaconRunning READ beaconRunning NOTIFY beaconChanged)
  Q_PROPERTY(bool beaconPaused READ beaconPaused NOTIFY beaconChanged)
  Q_PROPERTY(bool beaconUsesCamera READ beaconUsesCamera NOTIFY beaconChanged)           //!< running: the source of the pictures is the camera
  Q_PROPERTY(bool beaconCameraChosen READ beaconCameraChosen CONSTANT)                   //!< the source the sheet offers first (the last one used)
  Q_PROPERTY(int beaconMinutes READ beaconMinutes CONSTANT)                              //!< the interval the sheet offers first (the last one used)
  Q_PROPERTY(QString beaconText READ beaconText NOTIFY beaconTextChanged)                //!< the countdown, or why nothing is sent; empty when not running
  Q_PROPERTY(bool beaconError READ beaconError NOTIFY beaconTextChanged)                 //!< beaconText says what went wrong
  // digital (DRM)
  Q_PROPERTY(QStringList drmProfiles READ drmProfiles NOTIFY drmChanged)         //!< the saved DRM settings (Configuration > DRM), three at most
  Q_PROPERTY(int drmProfile READ drmProfile WRITE setDrmProfile NOTIFY drmChanged)
  Q_PROPERTY(int drmQuality READ drmQuality WRITE setDrmQuality NOTIFY drmChanged)   //!< the Quality slider, 1..drmQualityMax (#219)
  Q_PROPERTY(int drmQualityMax READ drmQualityMax CONSTANT)
  Q_PROPERTY(QStringList drmScales READ drmScales CONSTANT)                          //!< the resolution box: Auto, 1/1, 1/2 ...
  Q_PROPERTY(int drmScale READ drmScale WRITE setDrmScale NOTIFY drmChanged)
  Q_PROPERTY(bool drmScaleEnabled READ drmScaleEnabled NOTIFY drmChanged)            //!< off while a template or a grid sets the picture size
  Q_PROPERTY(QString drmSizeText READ drmSizeText NOTIFY drmChanged)                 //!< "24KB": the compressed picture, as the page shows it
  Q_PROPERTY(QString drmSummary READ drmSummary NOTIFY drmChanged)               //!< "Mode B, 16-QAM, 2.3 kHz"
  Q_PROPERTY(int drmRevision READ drmRevision NOTIFY drmChanged)                 //!< changes whenever something of the digital settings does

public:
  static TxController *instance();
  static TxController *create(QQmlEngine *,QJSEngine *);

  bool hasPicture() const {return !m_picture.isNull();}
  int pictureRevision() const {return m_pictureRevision;}
  const QImage &picture() const {return m_picture;}
  bool ofdm() const;
  int ofdmSeconds() const;
  int ofdmMin() const;
  int ofdmMax() const;
  QVariantList ofdmQuick() const;
  void setOfdmSeconds(int s);
  int ofdmPreviewLevel() const;
  void setOfdmPreviewLevel(int l);
  bool ofdmPreviewShown() const;
  bool ofdmPreviewBusy() const;
  QString ofdmPreviewCaption() const;
  int ofdmPreviewRevision() const {return m_ofdmRevision;}
  const QImage &ofdmPreview() const;     //!< ImageSurface source 3
  int mode() const;
  void setMode(int mode);
  QString modeName() const;
  QString pictureSize() const;
  QVariantList favorites() const;
  QString timeText() const;
  bool sending() const {return m_sending;}
  qreal progress() const {return m_progress;}
  bool sampleActive() const {return m_sample;}
  QString sampleError() const {return m_sampleError;}
  QString remainingText() const;
  QString totalText() const;
  QString toolName() const {return m_toolName;}
  bool useTemplateOn() const;
  bool templateOn() const;
  QString templateName() const;
  QString templateFile() const;
  void setUseTemplate(bool on);
  QString toCall() const;
  void setToCall(const QString &s);
  QString toOperator() const;
  void setToOperator(const QString &s);
  QString report() const;
  void setReport(const QString &s);
  QString detailsSummary() const;

  int framing() const;
  void setFraming(int mode);
  bool framingChoice() const;
  bool framingFree() const;
  bool framingMoved() const;
  bool cameraOpen() const {return m_cameraOpen;}
  void setCameraOpen(bool open);
  bool cameraAvailable() const;
  bool beaconRunning() const {return m_beaconRunning;}
  bool beaconPaused() const {return m_beaconPaused;}
  bool beaconUsesCamera() const {return m_beaconCamera;}
  bool beaconCameraChosen() const;
  int beaconMinutes() const;
  QString beaconText() const {return m_beaconText;}
  bool beaconError() const {return m_beaconError;}
  QStringList drmProfiles() const;
  int drmProfile() const;
  void setDrmProfile(int index);
  int drmQuality() const;
  void setDrmQuality(int step);
  int drmQualityMax() const;
  QStringList drmScales() const;
  int drmScale() const;
  void setDrmScale(int index);
  bool drmScaleEnabled() const;
  QString drmSizeText() const;
  QString drmSummary() const;
  int drmRevision() const {return m_drmRevision;}
  //! the choices of the digital settings: [{key, title, items:[text], index}] read from the page's own boxes
  Q_INVOKABLE QVariantList drmOptions() const;
  Q_INVOKABLE void setDrmOption(const QString &key,int index);

  //! every analog mode: [{mode, name, size, time, group}] for the "All modes" sheet
  Q_INVOKABLE QVariantList allModes() const;
  //! a gesture on the free picture: begin, then moveFraming() for every step (the picture is drawn at once, from the whole picture), then end.
  //! scale and shift are from the start of the gesture: zoom by scale about the focus (a point of the frame, 0 to 1 each way), then move by shift (the same units)
  Q_INVOKABLE void beginFraming();
  Q_INVOKABLE bool moveFraming(double scale,double focusX,double focusY,double shiftX,double shiftY);   //!< false when nothing changed
  Q_INVOKABLE void endFraming();
  //! the three in one step (scripts and tests); false when nothing changed
  Q_INVOKABLE bool adjustFraming(double scale,double focusX,double focusY,double shiftX,double shiftY);
  Q_INVOKABLE void resetFraming();   //!< the whole picture, centered
  Q_INVOKABLE void pickPhoto();     //!< the picture from the phone's photos
  Q_INVOKABLE void pickFile();      //!< the picture from a file
  // the tools of the Transmit menu (the Widgets versions are dialogs, which cannot be shown over this interface)
  Q_INVOKABLE void testPattern(int which);                 //!< 0 SMPTE, 1 PM5544, 2 Indian head: the pattern becomes the picture to send
  Q_INVOKABLE void sendWaterfallId();                      //!< the call sign as text in the waterfall
  Q_INVOKABLE void sendWaterfallText(const QString &text);
  Q_INVOKABLE void sendCwId();
  Q_INVOKABLE void sendTone(int frequency,int seconds);
  Q_INVOKABLE void sendSweep(int lowerFrequency,int upperFrequency,int seconds);
  //! Settings > Audio and radio > Test sound (#185): a short SSTV picture (B/W 8, gray steps) through the normal send path; the picture, mode and
  //! framing of the Transmit screen are put back when it ends, and a digital page is switched to analog for it and back
  Q_INVOKABLE void sendSampleImage();
  //! the values the tone and sweep sheets start from (the ones of the last time): {tone, duration, low, high, sweepDuration}
  Q_INVOKABLE QVariantMap toolDefaults() const;
  Q_INVOKABLE void camera();        //!< a picture from the camera: asks for the permission first, then the camera screen shows
  //! where the camera screen saves the picture it takes (the program's cache)
  Q_INVOKABLE QString tempPicturePath() const;
  //! the camera took this picture: it is what is sent next
  Q_INVOKABLE void usePicture(const QString &file);
  //! a picture from outside (shared to the program): load it and show the Transmit screen
  Q_INVOKABLE void showPicture(const QString &file);
  //! several pictures from the gallery: they fill the grid of the picture to send
  Q_INVOKABLE void showPictures(const QStringList &files);
  //! a template from the gallery: it is the one put on the picture, and the Transmit screen shows
  Q_INVOKABLE void useTemplateFile(const QString &file);
  //! the templates there are, [{name, path, thumb, current}], and the choice of one (the Transmit screen stays)
  Q_INVOKABLE QVariantList templates() const;
  Q_INVOKABLE void chooseTemplate(const QString &file);
  Q_INVOKABLE void send();
  Q_INVOKABLE void stop();
  //! starts the beacon: the picture of this screen (it must have one) or the live camera (asks for the permission first), every minutes minutes
  Q_INVOKABLE void startBeacon(int minutes,bool useCamera);
  Q_INVOKABLE void stopBeacon();
  Q_INVOKABLE void pauseBeacon();   //!< pauses the countdown, or resumes it
  Q_INVOKABLE void beaconNow();     //!< a picture now; the interval starts again from it

  //! the tests: pretend a transmission is under way at this progress (0 to 1), or none (negative)
  void setTestSending(qreal progress,const QString &tool=QString(),int toolSeconds=0);
  void setTestSampleError(const QString &text) {m_sampleError=text; emit sampleChanged();}

signals:
  void pictureChanged();
  void modeChanged();
  void ofdmChanged();
  void timeChanged();
  void sendingChanged();
  void sampleChanged();
  void progressChanged();
  void detailsChanged();
  void drmChanged();
  void framingChanged();
  void cameraOpenChanged();
  void toolChanged();
  void cameraBlocked();   //!< the user refused the camera: the screen says where to allow it
  void beaconChanged();
  void beaconTextChanged();

private slots:
  void refreshPicture();
  void poll();
  void progressTick(int percent);
  void sampleFailed(const QString &why);

private:
  explicit TxController(QObject *parent=nullptr);
  void connectToPage();
  QImage m_picture;
  int m_pictureRevision=0;
  int m_ofdmRevision=0;
  bool m_sending=false;
  qreal m_progress=0;
  int m_cachedMode=-1;
  int m_drmRevision=0;
  bool m_cameraOpen=false;
  bool m_beaconRunning=false;     // as txWidget has it (poll() looks every 200 ms)
  bool m_beaconPaused=false;
  bool m_beaconCamera=false;
  QString m_beaconText;
  bool m_beaconError=false;
  void beginBeacon(int minutes,bool useCamera);
  QString m_toolName;
  int m_toolSeconds=0;
  void startTool(const QString &name,int seconds);
  bool m_sample=false;            // the test picture is on its way (from the call until the transmitter is back, a moment between its steps included)
  bool m_sampleWasDigital=false;  // the page was Digital: it goes back to it when the test picture is over
  void endSample();
  QString m_sampleError;          // shown under the Test sound button (#240)
  void failSample(const QString &text);
  QString m_drmSignature;
  QString m_framingSignature;
  bool m_framingGesture=false;   // fingers are on the picture: a digital picture shows the preview, not what the encoder sends back
  bool m_connected=false;
  bool m_test=false;
  QTimer m_timer;
};

#endif // TXCONTROLLER_H
