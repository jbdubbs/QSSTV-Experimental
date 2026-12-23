#include "txwidget.h"
#include "appglobal.h"
#include <QTimeZone>
#include "drmparams.h"
#include "rxwidget.h"
#include "rxfunctions.h"
#include "ui_txwidget.h"
#include <QTimer>
#include <QStandardItemModel>
#include "avifenc.h"
#include <QPainter>
#include "configparams.h"
#include "dispatcher.h"
#include "dispatch/filedecoder.h"
#include "supportfunctions.h"
#include "uimode.h"
#include "busycursor.h"
#include "gallerywidget.h"
#include "waterfalltext.h"
#include "aofdm.h"
#include "sstvtx.h"
#include <QThread>

#ifndef Q_OS_ANDROID   // the Qt Quick screens have their own for these (#215)
#include "ui_freqform.h"
#include "ui_sweepform.h"
#include "cameradialog.h"
#include "beacondialog.h"
#include "waterfallform.h"
#include "bsrform.h"
#endif
#include "soundbase.h"
#include "mainwindow.h"
#include "rigcontrol.h"
#include "imageviewer.h"
#include "templatedoc.h"
#include "gpsreader.h"
#include "placelookup.h"
#include "nmeaparser.h"
#include <QMessageBox>
#include <QToolButton>
#include <cmath>

/*
  The GPS button is a switch (#158). While it is on, the GPS is read all the time (gpsReader tracking) and the Lat and Long boxes
  follow it. A transmission never waits for the GPS or the place: it uses what is in the boxes, which may be the last position or
  nothing at all.
*/
static const int placeWaitMs=8000;           // a place lookup is given this long; nobody waits for it
static const int placeRetryAfterMs=60000;    // after a failed lookup the tracking does not ask again for this long

static const QString gpsAmberBox="background-color: rgba(255,170,0,110); border: 1px solid rgb(190,120,0); border-radius: 4px; padding: 1px 1px;";
static const QString gpsGreenBox="background-color: rgba(0,200,0,90); border: 1px solid rgb(0,140,0); border-radius: 4px; padding: 1px 1px;";

/*
  The style sheet of the GPS button, with the font of the button in it. A style sheet without a font makes the button take the
  application font (11 pt) instead of the 8 pt of this tab at its first repolish, the first click, and keep it when the sheet is
  removed: the text grew inside the same box. The button therefore always has a sheet, an empty box is the plain button.
  The base is the sheet the button got from styleToolButtons(): Windows gives its tool buttons a white face, and a sheet that
  replaced it would take that look away from this button (a later rule of the same selector wins, :hover and :disabled still show).
*/
static QString gpsSheet(const QString &base,const QFont &font,const QString &box)
{
  const QString size=font.pointSizeF()>0?QString("%1pt").arg(font.pointSizeF()):QString("%1px").arg(font.pixelSize());
  return base+QString("QToolButton { font-family: \"%1\"; font-size: %2; %3 }").arg(font.family(),size,box);
}


txWidget::txWidget(QWidget *parent) :  QWidget(parent), ui(new Ui::txWidget)
{
  QString tmp;
  ui->setupUi(this);
  styleToolButtons(this);
  ui->previewWidget->setType(imageViewer::PREVIEW);
  txFunctionsPtr=new txFunctions(this);
  imageViewerPtr=ui->imageFrame;

  imageViewerPtr->displayImage();
  rebuildModeComboBox();
  sizeChanged=true;
  ui->sstvResizeComboBox->addItem("Stretch");
  ui->sstvResizeComboBox->addItem("Crop");
  ui->sstvResizeComboBox->addItem("Fit");
  ui->sstvResizeComboBox->addItem("Free");
  ui->sstvGridComboBox->addItem("Single image");
  ui->sstvGridComboBox->addItem("Grid 1x2");
  ui->sstvGridComboBox->addItem("Grid 2x1");
  ui->sstvGridComboBox->addItem("Grid 2x2");
  // the DRM tab carries its own copy of the two combos; they are kept in step with the SSTV ones
  for(int j=0;j<4;j++) ui->drmResizeComboBox->addItem(ui->sstvResizeComboBox->itemText(j));
  for(int j=0;j<4;j++) ui->drmGridComboBox->addItem(ui->sstvGridComboBox->itemText(j));
  connect(ui->sstvGridComboBox,SIGNAL(activated(int)),SLOT(slotGridChanged(int)));
  connect(ui->ofdmLengthSpinBox,SIGNAL(valueChanged(int)),SLOT(slotOfdmLengthChanged(int)));
  ui->ofdmPreviewComboBox->addItems(QStringList() << tr("Off") << tr("Strong signal (30 dB)") << tr("Typical signal (20 dB)") << tr("Weak signal (12 dB)"));
  connect(ui->ofdmPreviewComboBox,SIGNAL(activated(int)),SLOT(slotOfdmPreviewChanged(int)));
  ofdmPreviewTimer.setSingleShot(true);
  ofdmPreviewTimer.setInterval(500);       // (the Length box is dragged: wait for it to rest)
  connect(&ofdmPreviewTimer,SIGNAL(timeout()),SLOT(slotOfdmPreviewTimer()));
  connect(ui->drmGridComboBox,SIGNAL(activated(int)),SLOT(slotGridChanged(int)));
  connect(ui->drmResizeComboBox,SIGNAL(activated(int)),SLOT(slotResizeChanged(int)));
  connect(imageViewerPtr,&imageViewer::fitModeChanged,ui->drmResizeComboBox,&QComboBox::setCurrentIndex);

  connect(ui->sstvModeComboBox,SIGNAL(activated(int)),SLOT(slotModeChanged(int )));
  connect(ui->sstvResizeComboBox,SIGNAL(activated(int)),SLOT(slotResizeChanged(int)));
  connect(imageViewerPtr,&imageViewer::fitModeChanged,ui->sstvResizeComboBox,&QComboBox::setCurrentIndex);   // follows the selected grid cell

  connect(ui->drmTxBandwidthComboBox,SIGNAL(activated(int)),SLOT(slotGetTXParams()));
  connect(ui->drmTxInterleaveComboBox,SIGNAL(activated(int)),SLOT(slotGetTXParams()));
  connect(ui->drmTxProtectionComboBox,SIGNAL(activated(int)),SLOT(slotGetTXParams()));
  connect(ui->drmTxQAMComboBox,SIGNAL(activated(int)),SLOT(slotGetTXParams()));
  connect(ui->drmTxModeComboBox,SIGNAL(activated(int)),SLOT(slotGetTXParams()));
  connect(ui->drmTxReedSolomonComboBox,SIGNAL(activated(int)),SLOT(slotGetTXParams()));
  connect(ui->drmEncodingComboBox,SIGNAL(activated(int)),SLOT(slotEncodingChanged(int)));
  if(!avifWriteSupported())
    {
      // built without libavif: keep JPEG2000 selectable only
      qobject_cast<QStandardItemModel *>(ui->drmEncodingComboBox->model())->item(imageViewer::ENCAVIF)->setEnabled(false);
      ui->drmEncodingComboBox->setToolTip(ui->drmEncodingComboBox->toolTip()+"\nAVIF is unavailable: this build has no libavif.");
    }

  connect(ui->templatesComboBox,SIGNAL(currentIndexChanged(int)),SLOT(slotGetParams()));
#ifndef Q_OS_ANDROID
  {
    // Edit... opens the selected template in the template editor; its menu starts a new one
    QToolButton *editTemplate=new QToolButton(this);
    editTemplate->setText(tr("Edit..."));
    editTemplate->setToolTip(tr("Edit the selected template; the arrow starts a new one"));
    editTemplate->setStatusTip(editTemplate->toolTip());
    QMenu *templateMenu=new QMenu(editTemplate);
    templateMenu->addAction(tr("New template..."),this,&txWidget::slotNewTemplate);
    editTemplate->setMenu(templateMenu);
    editTemplate->setPopupMode(QToolButton::MenuButtonPopup);
    connect(editTemplate,&QToolButton::clicked,this,&txWidget::slotEditTemplate);
    ui->gridLayout_3->addWidget(editTemplate,1,2);
  }
#endif
  connect(ui->templateCheckBox,SIGNAL(toggled(bool)),SLOT(slotGetParams()));
  connect(ui->refreshPushButton,SIGNAL(clicked()),SLOT(slotGetParams()));
  connect(ui->toCallLineEdit,SIGNAL(editingFinished ()),SLOT(slotGetParams()));
  connect(ui->operatorLineEdit,SIGNAL(editingFinished ()),SLOT(slotGetParams()));
  connect(ui->rsvLineEdit,SIGNAL(editingFinished ()),SLOT(slotGetParams()));
  connect(ui->latLineEdit,SIGNAL(editingFinished ()),SLOT(slotPositionEdited()));
  connect(ui->lonLineEdit,SIGNAL(editingFinished ()),SLOT(slotPositionEdited()));
  connect(ui->placeLineEdit,SIGNAL(editingFinished ()),SLOT(slotGetParams()));
  gpsButtonFont=ui->gpsToolButton->font();   // taken before any style sheet, see gpsSheet()
  latBoxTip=ui->latLineEdit->toolTip();
  lonBoxTip=ui->lonLineEdit->toolTip();
  gpsBaseSheet=ui->gpsToolButton->styleSheet();
  beaconBaseSheet=ui->beaconToolButton->styleSheet();
  pauseBaseSheet=ui->beaconPauseToolButton->styleSheet();
  updateBeaconUi();   // the pause and send now buttons only show while the beacon runs
  QSize gpsHint;
  for(const QString &box:{gpsAmberBox,gpsGreenBox,QString()})   // ends plain: the look of a GPS that is off
    {
      ui->gpsToolButton->setStyleSheet(gpsSheet(gpsBaseSheet,gpsButtonFont,box));
      gpsHint=gpsHint.expandedTo(ui->gpsToolButton->sizeHint());   // border and padding differ with the color
    }
  ui->gpsToolButton->setFixedSize(gpsHint);   // one size for every color, or the row and the window would be resized
  connect(ui->gpsToolButton,SIGNAL(clicked()),SLOT(slotGpsToggle()));   // the only control: on (green, amber) or off
  connect(gpsReaderPtr,&gpsReader::positionUpdated,this,&txWidget::slotGpsPosition);
  connect(gpsReaderPtr,&gpsReader::trackingState,this,&txWidget::slotGpsTrackingState);
  connect(placeLookupPtr,&placeLookup::placeReady,this,&txWidget::slotPlaceReady);
  connect(ui->xPlainTextEdit,SIGNAL(editingFinished()),SLOT(slotGetParams()));
  connect(ui->yPlainTextEdit,SIGNAL(editingFinished()),SLOT(slotGetParams()));
  connect(ui->zPlainTextEdit,SIGNAL(editingFinished()),SLOT(slotGetParams()));


  connect(ui->startStopToolButton, SIGNAL(clicked()), this, SLOT(slotStartStop()));
  connect(ui->drmProfileComboBox,SIGNAL(activated(int)),SLOT(slotProfileChanged(int )));

  connect(ui->hybridCheckBox,SIGNAL(toggled(bool)),SLOT(slotHybridToggled()));
  connect(ui->uploadToolButton, SIGNAL(clicked()), this, SLOT(slotUpload()));

#ifndef Q_OS_ANDROID
  connect(ui->generateToneToolButton, SIGNAL(clicked()), this, SLOT(slotGenerateSignal()));
  connect(ui->sweepToneToolButton, SIGNAL(clicked()), this, SLOT(slotSweepSignal()));
#endif
  connect(ui->repeaterToneToolButton, SIGNAL(clicked()), this, SLOT(slotGenerateRepeaterTone()));
  connect(ui->openToolButton, SIGNAL(clicked()), this, SLOT(slotFileOpen()));
  connect(ui->editToolButton, SIGNAL(clicked()), this, SLOT(slotEdit()));
#ifndef Q_OS_ANDROID
  connect(ui->snapshotToolButton, SIGNAL(clicked()), this, SLOT(slotSnapshot()));
  connect(ui->beaconToolButton, SIGNAL(clicked()), this, SLOT(slotBeacon()));
#endif
  connect(ui->beaconPauseToolButton,&QToolButton::clicked,this,&txWidget::slotBeaconPause);
  connect(ui->beaconNowToolButton,&QToolButton::clicked,this,&txWidget::slotBeaconSendNow);
  connect(&beaconTimer,SIGNAL(timeout()),SLOT(slotBeaconTimer()));
  connect(&beaconTick,SIGNAL(timeout()),SLOT(slotBeaconTick()));
  beaconTimer.setSingleShot(true);
  beaconTick.setInterval(1000);
  connect(&beaconCap,&beaconCapture::liveFrame,this,&txWidget::slotBeaconLive);
  connect(&beaconCap,&beaconCapture::failed,this,&txWidget::slotBeaconFailed);
  connect(&beaconCap,&beaconCapture::recovered,this,&txWidget::slotBeaconRecovered);
  connect(ui->binaryToolButton,SIGNAL(clicked()),this,SLOT(slotBinary()));
  ui->scaleComboBox->clear();
  for(int i=0;i<drmScaleCount();i++) ui->scaleComboBox->addItem(i==DRMSCALEAUTO ? tr("Auto Resolution") : QString::fromLatin1(drmScaleLabel(i)));   // the box has no label of its own
  ui->qualitySlider->setRange(1,DRMQUALITYSTEPS);
  ui->qualitySlider->setValue(qualityStep);
  connect(ui->qualitySlider,SIGNAL(valueChanged(int)),SLOT(slotQuality(int)));
  connect(ui->qualitySlider,SIGNAL(sliderReleased()),SLOT(slotSizeReleased()));
  connect(ui->scaleComboBox,SIGNAL(activated(int)),SLOT(slotScale(int)));
  sizeApplyTimer.setSingleShot(true);
  sizeApplyTimer.setInterval(100);
  connect(&sizeApplyTimer,SIGNAL(timeout()),SLOT(slotSizeApply()));
  settingsSaveTimer.setSingleShot(true);
  settingsSaveTimer.setInterval(1000);
  connect(&settingsSaveTimer,SIGNAL(timeout()),SLOT(slotSaveSettings()));
  connect(ui->settingsTableWidget,SIGNAL(currentChanged(int)),this, SLOT(slotTransmissionMode(int)));
  connect(imageViewerPtr,SIGNAL(imageChanged()),SLOT(slotImageChanged()));
  connect(imageViewerPtr,&imageViewer::picturesDropped,this,&txWidget::slotPicturesDropped);
  connect(imageViewerPtr,SIGNAL(compressionReady()),SLOT(slotCompressionReady()));
  connect(ui->templateCheckBox,SIGNAL(toggled(bool)),SLOT(slotImageChanged()));
  connect(&notifyTimer,SIGNAL(timeout()),SLOT(slotNotifyTimeout()));
  connect(&ff,SIGNAL(listingDone(bool)),SLOT(slotListingDone(bool)));
  connect(&repeaterTxDelayTimer,SIGNAL(timeout()),SLOT(slotRepaterDelay()));
  notifyTimer.setSingleShot(true);
  notifyTimer.setInterval(NOTIFYCHECKINTERVAL);
  repeaterTxDelayTimer.setSingleShot(true);

#if defined(__APPLE__) && QT_VERSION < QT_VERSION_CHECK(6, 3, 0)
  // workaround for performance issue on MacOS 12.x
  // idea courtesy
  // https://stackoverflow.com/questions/69890284/qslider-in-qt-misbehaves-in-new-macos-monterey-v12-0-1-any-workaround
  ui->qualitySlider->setStyleSheet("\
                      QSlider::groove:horizontal {\
                          height: 8px; /* the groove expands to the size of the slider by default. by giving it a height, it has a fixed size */ \
                          background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #B1B1B1, stop:1 #c4c4c4);\
                          margin: 2px 0;\
                      }\
                      \
                      QSlider::handle:horizontal {\
                          background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #b4b4b4, stop:1 #8f8f8f);\
                          border: 1px solid #5c5c5c;\
                          width: 18px;\
                          margin: -2px 0; /* handle is placed by default on the contents rect of the groove. Expand outside the groove */ \
                          border-radius: 3px;\
                      }\
                  ");
#endif  // __APPLE__ && Qt < 6.3
}

txWidget::~txWidget()
{
  ofdmPreviewTimer.stop();
  ofdmPreviewCancel=true;
  if(ofdmPreviewThread) ofdmPreviewThread->wait();     // (the picture of JB31 that is being made: it stops at the next piece of its work)
  beaconCap.stop();
  writeSettings();
  txFunctionsPtr->terminate();
  delete txFunctionsPtr;

  delete ui;
}

void txWidget::init()
{
  splashMessage(QString( "Setting up TX" ));
  qApp->processEvents();

  readSettings();
  initView();
  setProfileNames();
  repeaterIndex=0;
  repeaterTimer=new QTimer(this);
  connect(repeaterTimer,SIGNAL(timeout()),SLOT(slotRepeaterTimer()));
  repeaterTimer->start(60000*repeaterImageInterval);
  addToLog("Reapater Timer Started",LOGTXMAIN);
  imageViewerPtr->setType(imageViewer::TXIMG);
  slotModeChanged(sstvModeIndexTx);
  changeTransmissionMode(transmissionModeIndex);
  //  setSettingsTab();
  if(drmParamsSaved)
    {
      // the DRM options of the last session stay; the profile box only shows the profile they were last taken from
      ui->drmProfileComboBox->setCurrentIndex(qBound(0,drmProfileIndex,qMax(0,ui->drmProfileComboBox->count()-1)));
      setParams();
    }
  else slotProfileChanged(0);
  if(lowRes)
    {
      ui->txNotificationList->hide();
      ui->refreshPushButton->hide();
      ui->previewWidget->hide();
    }
  settingsReady=true;
}

void txWidget::readSettings()
{
  QSettings qSettings;
  qSettings.beginGroup("TX");
  sstvModeIndexTx=((esstvMode)qSettings.value("sstvModeIndexTx",0).toInt());
  if((sstvModeIndexTx<M1) || (sstvModeIndexTx>=NOTVALID))
    {
      sstvModeIndexTx=M1;
    }

  templateIndex=qSettings.value("templateIndex",0).toInt();
  templateName=qSettings.value("templateName").toString();   // an older file has only the index
  useTemplate=qSettings.value("useTemplate",false).toBool();

  useHybrid=qSettings.value("useHybrid",false).toBool();
  qualityStep=drmClampStep(qSettings.value("drmQuality",DRMQUALITYDEFAULT).toInt());
  scaleIndex=qBound(0,qSettings.value("drmScale",DRMSCALEAUTO).toInt(),drmScaleCount()-1);
  gridLayout=qSettings.value("gridLayout",0).toInt();
  framing=qBound(0,qSettings.value("framing",0).toInt(),3);
  setOfdmSecondsOf(JB31,qSettings.value("ofdmSeconds",ofdmLengthLimits(JB31).def).toInt());
  setOfdmSecondsOf(JB124,qSettings.value("ofdmSecondsHd",ofdmLengthLimits(JB124).def).toInt());
  drmProfileIndex=qSettings.value("drmProfile",0).toInt();
  drmParamsSaved=qSettings.contains("drmProfile");   // written by this version only: an older file starts on profile 0, as it always did
  drmParams.bandwith=qSettings.value("drmBandWith",0).toInt();
  drmParams.interleaver=qSettings.value("drmInterLeaver",0).toInt();
  drmParams.protection=qSettings.value("drmProtection",0).toInt();
  drmParams.qam=qSettings.value("drmQAM",0).toInt();
  drmParams.robMode=qSettings.value("drmRobMode",0).toInt();
  drmParams.reedSolomon=qSettings.value("drmReedSolomon",0).toInt();
  int enc=qSettings.value("drmImageEncoding",imageViewer::ENCJPEG2000).toInt();
  if(enc!=imageViewer::ENCAVIF || !avifWriteSupported()) enc=imageViewer::ENCJPEG2000;
  imageViewerPtr->setEncoding(enc);
  // the position, the place, To, Op, RSV and the comments belong to one QSO: the boxes start empty
  positionFormat=gpsCoordFormat;   // Configuration > GPS has been read by now
  placeKey=imageViewerPtr->latitude+"|"+imageViewerPtr->longitude;
  gpsTracking=qSettings.value("gpsAutoRead",false).toBool();   // the key of the first version of the GPS button; off until it is switched on
  qSettings.endGroup();
  setParams();
  imageViewerPtr->setDefaultFit(framing);   // also shows it in both Framing boxes
  updateGpsButton();
}

void txWidget::writeSettings()
{
  slotGetParams();
  saveSettings();
}

void txWidget::saveSettings()
{
  QSettings qSettings;
  qSettings.beginGroup("TX");
  qSettings.setValue( "sstvModeIndexTx", sstvModeIndexTx);
  qSettings.setValue( "templateIndex", qMax(0,templateIndex));   // -1 while the list is empty
  qSettings.setValue( "templateName", templateName);
  qSettings.setValue( "useTemplate", useTemplate);
  qSettings.setValue( "useHybrid", useHybrid);
  qSettings.setValue("drmBandWith",drmParams.bandwith);
  qSettings.setValue("drmInterLeaver",drmParams.interleaver);
  qSettings.setValue("drmProtection",drmParams.protection);
  qSettings.setValue("drmQAM",drmParams.qam);
  qSettings.setValue("drmRobMode",drmParams.robMode);
  qSettings.setValue("drmReedSolomon",drmParams.reedSolomon);
  qSettings.setValue("drmQuality",qualityStep);
  qSettings.setValue("drmScale",scaleIndex);
  qSettings.setValue("drmImageEncoding",imageViewerPtr->encoding());
  qSettings.setValue("gridLayout",gridLayout);
  qSettings.setValue("framing",framing);
  qSettings.setValue("ofdmSeconds",ofdmSecondsOf(JB31));
  qSettings.setValue("ofdmSecondsHd",ofdmSecondsOf(JB124));
  qSettings.setValue("drmProfile",drmProfileIndex);
  qSettings.setValue("gpsAutoRead",gpsTracking);
  // older versions kept the position of the last session
  qSettings.remove("latitude");
  qSettings.remove("longitude");
  qSettings.remove("place");
  qSettings.endGroup();
}

void txWidget::scheduleSettingsSave()
{
  // a change before init() is done is the program setting up; a calibration transmission borrows the mode and the options
  if(!settingsReady || calTxActive) return;
  settingsSaveTimer.start();
}

void txWidget::slotSaveSettings()
{
  if(calTxActive || (fileDecoderPtr && fileDecoderPtr->isBatch())) return;   // a headless run never writes the settings
  saveSettings();
}

void txWidget::slotGetTXParams()
{
  // get only the params that don't require re-applying the template
  // used by prepareTX() and slotGetParams()
  int temp=0;
  getIndex(temp,ui->sstvModeComboBox);
  sstvModeIndexTx=txModeList[temp];
  getIndex(drmParams.bandwith,ui->drmTxBandwidthComboBox);
  getIndex(drmParams.interleaver,ui->drmTxInterleaveComboBox);
  getIndex(drmParams.protection,ui->drmTxProtectionComboBox);
  getIndex(drmParams.qam,ui->drmTxQAMComboBox);
  getIndex(drmParams.robMode,ui->drmTxModeComboBox);
  getIndex(drmParams.reedSolomon,ui->drmTxReedSolomonComboBox);
  drmParams.callsign=myCallsign;
  updateTxTime();
  txFunctionsPtr->forgetTxFileName();
  scheduleSettingsSave();
}


void txWidget::slotGetParams()
{
  getIndex(templateIndex,ui->templatesComboBox);
  if(templateIndex>=0) templateName=ui->templatesComboBox->currentText();
  getValue(useTemplate,ui->templateCheckBox);
  getValue(useHybrid,ui->hybridCheckBox);
  getValue(imageViewerPtr->toCall,ui->toCallLineEdit);
  getValue(imageViewerPtr->toOperator,ui->operatorLineEdit);
  getValue(imageViewerPtr->rsv,ui->rsvLineEdit);
  getValue(imageViewerPtr->latitude,ui->latLineEdit);
  getValue(imageViewerPtr->longitude,ui->lonLineEdit);
  getValue(imageViewerPtr->place,ui->placeLineEdit);
  getValue(imageViewerPtr->comment1,ui->xPlainTextEdit);
  getValue(imageViewerPtr->comment2,ui->yPlainTextEdit);
  getValue(imageViewerPtr->comment3,ui->zPlainTextEdit);
  slotGetTXParams();
  getValue(qualityStep,ui->qualitySlider);
  getIndex(scaleIndex,ui->scaleComboBox);
  ui->uploadToolButton->setEnabled(useHybrid && (transmissionModeIndex!=TRXSSTV));
  if(txFunctionsPtr->getTXState()==txFunctions::TXIDLE)
    {
      applyTemplate();
    }
  scheduleSettingsSave();
}

void txWidget::setParams()
{
  rebuildModeComboBox();
  {
    int idx=txModeList.indexOf(sstvModeIndexTx);
    if(idx<0) idx=0;
    setIndex(idx,ui->sstvModeComboBox);
    sstvModeIndexTx=txModeList[idx];
  }
  ui->templateCheckBox->blockSignals(true);
  ui->templatesComboBox->blockSignals(true);
  setIndex(templateIndex,ui->templatesComboBox);
  setValue(useTemplate,ui->templateCheckBox);
  ui->templateCheckBox->blockSignals(false);
  ui->templatesComboBox->blockSignals(false);
  setValue(useHybrid,ui->hybridCheckBox);
  setValue(imageViewerPtr->latitude,ui->latLineEdit);
  setValue(imageViewerPtr->longitude,ui->lonLineEdit);
  setValue(imageViewerPtr->place,ui->placeLineEdit);
  setIndex(drmParams.bandwith,ui->drmTxBandwidthComboBox);
  setIndex(drmParams.interleaver,ui->drmTxInterleaveComboBox);
  setIndex(drmParams.protection,ui->drmTxProtectionComboBox);
  setIndex(drmParams.qam,ui->drmTxQAMComboBox);
  setIndex(drmParams.robMode,ui->drmTxModeComboBox);
  setIndex(drmParams.reedSolomon,ui->drmTxReedSolomonComboBox);
  ui->drmEncodingComboBox->setCurrentIndex(imageViewerPtr->encoding());
  {
    QSignalBlocker qualityBlocker(ui->qualitySlider);
    QSignalBlocker scaleBlocker(ui->scaleComboBox);
    setValue(qualityStep,ui->qualitySlider);
    setIndex(scaleIndex,ui->scaleComboBox);
  }
  ui->uploadToolButton->setEnabled(useHybrid && (transmissionModeIndex!=TRXSSTV));
  ui->sstvGridComboBox->setCurrentIndex(qBound(0,gridLayout,3));
  ui->drmGridComboBox->setCurrentIndex(qBound(0,gridLayout,3));
  updateGridControl();
  updateTxTime();
}

void txWidget::copyProfile(drmTxParams d)
{
  drmParams=d;
  setIndex(drmParams.bandwith,ui->drmTxBandwidthComboBox);
  setIndex(drmParams.interleaver,ui->drmTxInterleaveComboBox);
  setIndex(drmParams.protection,ui->drmTxProtectionComboBox);
  setIndex(drmParams.qam,ui->drmTxQAMComboBox);
  setIndex(drmParams.robMode,ui->drmTxModeComboBox);
  setIndex(drmParams.reedSolomon,ui->drmTxReedSolomonComboBox);
}

void txWidget::initView()
{
  imageViewerPtr->createImage(QSize(320,256),imageBackGroundColor,imageStretch);
  imageViewerPtr->setType(imageViewer::TXIMG);
  setupTemplatesComboBox();
  ui->txProgressBar->setRange(0,100);
}


void txWidget::setupTemplatesComboBox()
{
  // keep the selected template when the list changes (a template was saved or added) and from one session to the next:
  // by name, so a new file sorting in front of it does not move the selection, and without a signal per inserted item
  QString keepName=ui->templatesComboBox->currentText();
  if(keepName.isEmpty()) keepName=templateName;   // the box is still empty at startup: the template of the last session
  const QStringList sl=galleryWidgetPtr->getFilenames();
  int idx=keepName.isEmpty() ? -1 : sl.indexOf(keepName);
  if(idx<0) idx=qBound(0,templateIndex,qMax(0,(int)sl.count()-1));
  {
    QSignalBlocker blocker(ui->templatesComboBox);
    ui->templatesComboBox->clear();
    ui->templatesComboBox->addItems(sl);
    ui->templatesComboBox->setCurrentIndex(sl.isEmpty() ? -1 : idx);
  }
  slotGetParams();   // re-applies the template: its file may have changed
}


#ifndef Q_OS_ANDROID   // the Widgets dialog is not reachable from the Qt Quick screens (#215)
void txWidget::slotEditTemplate()
{
  if(txFunctionsPtr->txBusy())
    {
      QMessageBox::warning(this,tr("Template editor"),tr("Transmission busy, the template editor is not available"));
      return;
    }
  dispatcherPtr->openTemplateEditor(galleryWidgetPtr->getTemplateFileName(ui->templatesComboBox->currentIndex()));
}
#endif


#ifndef Q_OS_ANDROID   // the Widgets dialog is not reachable from the Qt Quick screens (#215)
void txWidget::slotNewTemplate()
{
  if(txFunctionsPtr->txBusy())
    {
      QMessageBox::warning(this,tr("Template editor"),tr("Transmission busy, the template editor is not available"));
      return;
    }
  dispatcherPtr->openTemplateEditor(QString());
}
#endif


QString txWidget::getPreviewFilename()
{
  return ui->previewWidget->getFilename();
}

void  txWidget::setPreviewWidget(QString fn)
{
  addToLog(QString("previewfile: %1").arg(fn),LOGTXMAIN);
  ui->previewWidget->openImage(fn,false,false,false,true);
  refreshReplay();
}

/*!
  The picture in the preview is what the replay slot of a template shows. A new one does not change anything else on the TX
  tab, so the TX picture is rendered again here (when the selected template has such a slot). Nothing is re-rendered while the
  picture is being sent; the transmission itself always renders it again first (prepareTx), so what is sent is current.
*/
void txWidget::refreshReplay()
{
  if(repeaterEnabled || calTxActive || !useTemplate) return;
  const QString templateFile=galleryWidgetPtr->getTemplateFileName(ui->templatesComboBox->currentIndex());
  if(templateFile.isEmpty()) return;
  const tpl::LoadResult tl=tpl::loadFileCached(templateFile);
  if(!tl.ok || !tl.doc.hasReplay()) return;
  if(txFunctionsPtr->txBusy())
    {
      replayStale=true;
      return;
    }
  replayStale=false;
  applyTemplate();
}



/*!
  The transmit buttons are ignored while a transmission is running, and only then (#162): what is being received does not matter.
  A picture that is arriving is stopped when the transmission starts (dispatcher::startTX() keeps it if enough of it is there),
  because the receiver, not the user, used to decide that: a picture started by a VIS code was followed to its nominal end even
  when the signal was gone, and noise started pictures too, so Start did nothing for minutes. The press is not silent: the status
  bar says that a transmission is running, and Stop ends it.
*/
bool txWidget::busyNotice()
{
  if(!txFunctionsPtr->txBusy()) return false;
  statusBarPtr->showMessage("Not transmitting: a transmission is running (Stop ends it)",10000);
  return true;
}

/*!
  dispatcher::startTX() gives false when the sound output cannot be started, and the controls were just unlocked again with
  nobody told (#162). The status bar says it, and a box does when somebody pressed the button (a beacon, a repeater and a
  calibration have their own way of reporting, and a headless run has nobody to read a box).
*/
QString txWidget::noSoundOutputText()
{
  // the Qt Quick interface has no Configuration dialog: the sound devices are on the Audio and radio page
  return QString("Nothing was transmitted: there is no working sound output.\n\nChoose the sound card in %1.")
         .arg(uiMode::qml() ? QStringLiteral("Settings > Audio and radio") : QStringLiteral("Configuration > Sound"));
}

void txWidget::startFailedNotice(bool attended)
{
  QString text;
  if(soundIOPtr && !soundIOPtr->driverOK())
    {
      text=noSoundOutputText();
    }
  else
    {
      text="Nothing was transmitted: the sound output could not be started.";
      if(soundIOPtr && !soundIOPtr->getLastError().trimmed().isEmpty()) text+="\n\n"+soundIOPtr->getLastError().trimmed();
    }
  statusBarPtr->showMessage(text.section('\n',0,0),15000);
  if(attended) showProblem("Cannot transmit",text);
}

void txWidget::slotStart()
{
  if(busyNotice()) return;
  if(imageViewerPtr->hasValidImage())
    {
      doTx=TXNORMAL;   // with the position that is in the boxes now: a transmission never waits for the GPS
      prepareTx();
    }
  else
    {
      QMessageBox::warning(this,"TX Error","No image loaded");
    }
}

bool txWidget::sendCalibrationImage(esstvMode mode,const QImage &image)
{
  if(calTxActive || mainWindowPtr->busyMode()>=0 || transmissionModeIndex!=TRXSSTV) return false;
  if(imageViewerPtr->gridColumns()*imageViewerPtr->gridRowCount()>1 || image.isNull()) return false;
  calSavedValid=imageViewerPtr->hasValidImage();
  calSavedImage=*imageViewerPtr->getImagePtr();
  calSavedFile=imageViewerPtr->getFilename();
  calSavedMode=sstvModeIndexTx;
  calSavedUseTemplate=useTemplate;
  imageViewerPtr->framingState(calSavedZoom,calSavedPan);
  calTxActive=true;
  sstvModeIndexTx=mode;
  useTemplate=false;
  imageViewerPtr->openImage(image);
  doTx=TXNORMAL;
  prepareTx();
  return true;
}

bool txWidget::sendDrmTestImage(const drmTxParams &params,const QImage &image,uint jp2Bytes,int encoding)
{
  if(calTxActive || mainWindowPtr->busyMode()>=0 || transmissionModeIndex!=TRXDRM) return false;
  if(imageViewerPtr->gridColumns()*imageViewerPtr->gridRowCount()>1 || image.isNull()) return false;
  calSavedValid=imageViewerPtr->hasValidImage();
  calSavedImage=*imageViewerPtr->getImagePtr();
  calSavedFile=imageViewerPtr->getFilename();
  calSavedMode=sstvModeIndexTx;
  calSavedUseTemplate=useTemplate;
  imageViewerPtr->framingState(calSavedZoom,calSavedPan);
  calTxActive=true;
  useTemplate=false;
  copyProfile(params);
  if(encoding>=0) imageViewerPtr->setEncoding(encoding);
  // the viewer's compression is only set from here; without a window it has nothing and the jp2 encode of the picture
  // divides by garbage. A size in bytes (--encode --drm-size) is a byte target, else the quality and resolution shown are used.
  if(jp2Bytes>0)
    {
      byteTargetSize=qBound((uint)MINDRMSIZE,jp2Bytes,(uint)MAXDRMSIZE);
      byteTarget=true;
    }
  applyCompression();
  imageViewerPtr->openImage(image);
  doTx=TXNORMAL;
  prepareTx();
  return true;
}

void txWidget::abortCalibrationTx()
{
  if(!calTxActive) return;
  dispatcherPtr->idleAll();
  restoreAfterCalibrationTx();
}

void txWidget::restoreAfterCalibrationTx()
{
  calTxActive=false;
  sstvModeIndexTx=calSavedMode;
  useTemplate=calSavedUseTemplate;
  if(calSavedValid)
    {
      imageViewerPtr->openImage(calSavedImage);
      imageViewerPtr->setFilename(calSavedFile);
      imageViewerPtr->setFramingState(calSavedZoom,calSavedPan);   // before applyTemplate() below draws the picture
    }
  else imageViewerPtr->clear();
  calSavedImage=QImage();
  applyTemplate();
  enableButtons(true);
  emit calibrationTxFinished();
}

void txWidget::slotUpload()
{
  if(imageViewerPtr->hasValidImage())
    {
      doTx=TXUPLOAD;
      prepareTx();
    }
}


void txWidget::prepareTx()
{
  if(ui->ofdmPreviewComboBox->currentIndex()>0 || imageViewerPtr->hasReceptionPreview()) stopOfdmPreview(true);     // (the picture is sent as it is, and the computer is busy)
  addToLog(QString("doTx=%1").arg(doTx),LOGTXMAIN);
  enableButtons(false);
  applyTemplate();
  switch (transmissionModeIndex)
    {
    case TRXSSTV: txFunctionsPtr->prepareTX(txFunctions::TXPREPARESSTV);
      break;
    case TRXDRM:  txFunctionsPtr->prepareTX(txFunctions::TXPREPAREDRMPIC);
      break;
    case TRXNOMODE:
      break;
    }
}

void txWidget::prepareTxComplete(bool ok)
{
  addToLog(QString("ok=%1, doTx=%2").arg(ok).arg(doTx),LOGTXMAIN);
  if (!ok)
    {
      addToLog("Upload/prepare failed",LOGTXMAIN);
      if(beaconPending)
        {
          beaconPending=false;
          beaconSkipped("the picture could not be prepared for transmission");
        }
      if(calTxActive) restoreAfterCalibrationTx();
      enableButtons(true);   // prepareTx() locked the controls
      ui->uploadToolButton->setEnabled(useHybrid && (transmissionModeIndex!=TRXSSTV));
    }
  ui->startStopToolButton->setEnabled(true);
  if (ok && doTx!=TXUPLOAD)
    {
      if (doTx==TXBINARY)
        {
          if (useHybrid)
            {
              QMessageBox mbox(mainWindowPtr);
              QPushButton *sendButton;
              mbox.setWindowTitle("TX Binary File");
              mbox.setText("The file has been uploaded ready for transmission");

              sendButton = mbox.addButton(tr("Start Transmitting"), QMessageBox::AcceptRole);
              mbox.setStandardButtons(QMessageBox::Cancel);

              mbox.exec();
              if (mbox.clickedButton() == sendButton) {
                  dispatcherPtr->startTX(txFunctions::TXSENDDRMBINARY);
                }
            }
          else
            {
              dispatcherPtr->startTX(txFunctions::TXSENDDRMBINARY);
            }
        }
      else
        {
          startTxImage();
        }
    }
}

void txWidget::startTxImage()
{
  addToLog("startTxImage",LOGTXMAIN);
  QDateTime dt(QDateTime::currentDateTime().toUTC()); //this is compatible with QT 4.6
  dt.setTimeZone(QTimeZone::UTC);
  if(!imageViewerPtr->hasValidImage())
    {
      addToLog("invalidImage",LOGTXMAIN);
      enableButtons(true);   // prepareTx() locked the controls
      if(beaconPending)
        {
          beaconPending=false;
          beaconSkipped("no valid picture to transmit");
        }
      return;
    }
  QString fn;
  fn=imageViewerPtr->getFilename();
  QFileInfo finf(fn);
  const bool beaconWasPending=beaconPending;   // cleared below, once the beacon has been told
  // a box is for somebody who pressed Start (a beacon and a calibration report in their own way, below)
  const bool attended=attendedTx();

  bool started=false;
  switch(transmissionModeIndex)
    {
    case TRXSSTV:
      if(saveTXimages && !calTxActive)
        {
          fn=QString("%1/%2_%3.%4").arg(txSSTVImagesPath).arg(finf.baseName()).arg(dt.toString("yyyyMMdd_HHmmss")).arg(defaultImageFormat);
          imageViewerPtr->save(fn,defaultImageFormat,true,false);
          galleryWidgetPtr->txImageChanged();
        }
      addToLog("dispatch startTx",LOGTXMAIN);
      started=dispatcherPtr->startTX(txFunctions::TXSSTVIMAGE);
      break;
    case TRXDRM:
      if(saveTXimages && !calTxActive)
        {
          fn=QString("%1/%2_%3.%4").arg(txDRMImagesPath).arg(finf.baseName()).arg(dt.toString("yyyyMMdd_HHmmss")).arg(defaultImageFormat);
          imageViewerPtr->save(fn,defaultImageFormat,true,false);
          galleryWidgetPtr->txImageChanged();
        }
      started=dispatcherPtr->startTX(txFunctions::TXSENDDRMPIC);
      break;
      //    case FAX:
      //    break;
    case TRXNOMODE:
      break;
    }
  if(beaconPending)
    {
      beaconPending=false;
      if(started) beaconError.clear();
      else beaconSkipped("the transmitter could not be started (check the sound output)");
    }
  if(started)
    {
      txRunning=true;
      updateStartStopButton();   // the red Stop, enabled
    }
  else
    {
      enableButtons(true);   // prepareTx() locked the controls
      if(calTxActive)
        {
          QString why=soundIOPtr ? soundIOPtr->getLastError().trimmed() : QString();
          if(why.isEmpty()) why="the transmitter could not be started";
          emit calibrationTxFailed(why);
          restoreAfterCalibrationTx();
        }
      else if(!beaconWasPending) startFailedNotice(attended);   // a beacon says it in its own line (beaconSkipped)
    }
}

bool txWidget::attendedTx() const
{
  return !repeaterEnabled && !(fileDecoderPtr && fileDecoderPtr->isBatch());
}

/*!
  The transmission had started (the receiver stopped, the PTT keyed, the sound output started) when the TX thread found that the
  picture could not be prepared, for DRM that it could not be compressed (txFunctions::startFailed()). Nothing else ends such a
  transmission: the tab stayed locked, the receiver stopped and the PTT keyed until somebody pressed Stop (#166). slotStop() is that
  Stop: it releases the PTT and the sound output, unlocks the tab and starts the receiver again.
*/
void txWidget::txStartFailed(const QString &why)
{
  addToLog("txStartFailed: "+why,LOGTXMAIN);
  QString first=why.section('.',0,0);
  if(!first.isEmpty()) first[0]=first[0].toLower();
  statusBarPtr->showMessage(first.isEmpty() ? QString("Nothing was transmitted") : QString("Nothing was transmitted: %1.").arg(first),15000);
  if(calTxActive) emit calibrationTxFailed(why);
  else if(attendedTx()) showProblem("Cannot transmit",QString("Nothing was transmitted.\n\n%1").arg(why.isEmpty() ? QString("The picture could not be prepared for transmission.") : why));
  slotStop();
}

#ifndef Q_OS_ANDROID   // the Widgets dialog is not reachable from the Qt Quick screens (#215)
void txWidget::sendBSR()
{
  if(busyNotice()) return;
  QByteArray *p;
  bsrForm::eResult res;
  bsrForm bsrf;
  bsrf.init();
  if(!bsrf.hasBSR())
    {
      QMessageBox::information(this,"BSR","No incomplete DRM image has been received, nothing to request.");
      return;
    }
  res=(bsrForm::eResult)bsrf.exec();
  if(res==bsrForm::CANCEL) return;
  p=bsrf.getBA(res==bsrForm::COMPAT);
  if(p==NULL)
    {
      QMessageBox::warning(this,"BSR","The selected image has no missing segments to request.");
      return;
    }
  txFunctionsPtr->sendBSR(p,bsrf.getDRMParams());
}
#endif


void txWidget::sendWFID()
{

  waterfallPtr->setText(myCallsign);
  dispatcherPtr->startTX(txFunctions::TXSENDWFID);
  addToLog("sendWFID",LOGTXMAIN);
}

void txWidget::sendCWID()
{
  dispatcherPtr->startTX(txFunctions::TXSENDCWID);
  addToLog("sendWFID",LOGTXMAIN);
}

#ifndef Q_OS_ANDROID   // the Widgets dialog is not reachable from the Qt Quick screens (#215)
void txWidget::sendWfText()
{
  waterfallForm wf;
  if((wf.exec()==QDialog::Accepted)&&(!wf.text().isEmpty()))
    {
      waterfallPtr->setText(wf.text());
      dispatcherPtr->startTX(txFunctions::TXSENDWFID);
      addToLog("sendID",LOGTXMAIN);
    }
}
#endif

void txWidget::slotStop()
{
  if(calTxActive) restoreAfterCalibrationTx();
  if(replayStale) refreshReplay();
  txRunning=false;
  enableButtons(true);   // also puts the green Start back
  dispatcherPtr->startRX();
  emit txStopped();
}

void txWidget::slotStartStop()
{
  if(txRunning) slotStop();
  else slotStart();
}

void txWidget::updateStartStopButton()
{
  startStopButtonLook(ui->startStopToolButton,txRunning,"Transmit the picture","Stop the transmission, back to receive");
  ui->startStopToolButton->setEnabled(txRunning || !txLocked);
}


void txWidget::enableButtons(bool enable)
{
  txLocked=!enable;
  if(enable) resumeLive();
  ui->uploadToolButton->setEnabled(enable && useHybrid && (transmissionModeIndex!=TRXSSTV));
  ui->hybridCheckBox->setEnabled(enable);
  updateStartStopButton();   // Start is off while a picture is prepared, the Stop of a running transmission stays on
  ui->sstvModeComboBox->setEnabled(enable);
  bool drmSingleImage=(transmissionModeIndex==TRXDRM && ui->sstvGridComboBox->currentIndex()==0);
  ui->sstvResizeComboBox->setEnabled(enable);
  ui->drmResizeComboBox->setEnabled(enable && !drmSingleImage);
  ui->drmGridComboBox->setEnabled(enable);
  ui->templateCheckBox->setEnabled(enable);
  ui->templatesComboBox->setEnabled(enable);
  ui->refreshPushButton->setEnabled(enable);
  // the quality slider and the resolution box re-encode the picture being transmitted: lock them during TX (DRM mode only)
  bool drmSize=enable && (transmissionModeIndex==TRXDRM);
  if(!drmSize) sizeApplyTimer.stop();
  qualityLocked=!drmSize;
  updateQualityControls();
  ui->sizeKbLabel->setEnabled(drmSize);
  ui->sizeDurationLabel->setEnabled(drmSize);
}

// The Quality slider and the resolution box follow the mode and the transmission; the box has nothing to say when a template or a grid
// fixes the picture size.
void txWidget::updateQualityControls()
{
  ui->qualitySlider->setEnabled(!qualityLocked);
  ui->sizeLabel->setEnabled(!qualityLocked);
  const bool fixed=imageViewerPtr->resolutionFixed();
  ui->scaleComboBox->setEnabled(!qualityLocked && !fixed);
  ui->scaleComboBox->setToolTip(fixed ? tr("A template or a grid sets the size") : tr("Picture resolution (DRM)"));
}



void txWidget::slotFileOpen()
{
  QString fileName;
  imageViewerPtr->openImage(fileName,txStockImagesPath,true,true,true,false,true);
  applyTemplate();
}

/*!
  Picture files dragged from a file manager or the desktop onto the picture (#230). One picture, or no grid: the first file is the
  picture, as with the Open button. A grid: the files fill the cell they were dropped on and the cells after it; what does not fit
  is left out (the status bar says so). A running transmission refuses, as the buttons do.
*/
void txWidget::slotPicturesDropped(const QStringList &files,int segment)
{
  if(files.isEmpty()) return;
  if(busyNotice()) return;
  const int cells=txGridSegments();
  int taken=0;
  if(cells<=1)
    {
      QString fn=files.first();
      if(imageViewerPtr->openImage(fn,true,true,false,true)) taken=1;
      applyTemplate();
    }
  else
    {
      const int first=qBound(0,segment,cells-1);
      for(int i=0;i<files.count() && first+i<cells;i++)
        {
          if(imageViewerPtr->loadSegment(files.at(i),first+i)) taken++;
        }
    }
  if(taken>0 && files.count()>taken && statusBarPtr)
    {
      statusBarPtr->showMessage(tr("%1 of %2 dropped pictures used: the rest did not fit").arg(taken).arg(files.count()),10000);
    }
}

#ifndef Q_OS_ANDROID   // the Widgets dialog is not reachable from the Qt Quick screens (#215)
void txWidget::slotGenerateSignal()
{
  QDialog qd;
  Ui::freqForm ff;
  ff.setupUi(&qd);

  QSettings qSettings;
  qSettings.beginGroup("TX");
  setValue(qSettings.value("toneFreq",ff.frequencySpinBox->value()).toInt(),ff.frequencySpinBox);
  setValue(qSettings.value("toneDuration",ff.durationSpinBox->value()).toInt(),ff.durationSpinBox);
  qSettings.endGroup();

  // keep Transmit/STOP the size of the original Transmit button (the red style would change its size hint)
  ff.txPushButton->setFixedSize(ff.txPushButton->sizeHint());
  const QFont txFont=ff.txPushButton->font(); // a stylesheet resets the font, so reapply it

  bool transmitting=false;
  QTimer toneTimer;
  toneTimer.setSingleShot(true);

  auto showIdle=[&]()
  {
    transmitting=false;
    toneTimer.stop();
    ff.txPushButton->setText("Transmit");
    ff.txPushButton->setStyleSheet("");
    ff.txPushButton->setFont(txFont);
    ff.frequencySpinBox->setEnabled(true);
    ff.durationSpinBox->setEnabled(true);
  };
  auto saveValues=[&]()
  {
    QSettings qs;
    qs.beginGroup("TX");
    qs.setValue("toneFreq",ff.frequencySpinBox->value());
    qs.setValue("toneDuration",ff.durationSpinBox->value());
    qs.endGroup();
  };
  auto stopTone=[&]()
  {
    if(transmitting)
      {
        showIdle();
        slotStop();
      }
  };

  // slotStop() runs on any TX end (natural end of tone or manual stop)
  QMetaObject::Connection endConn=connect(this,&txWidget::txStopped,&qd,showIdle);
  connect(&toneTimer,&QTimer::timeout,&qd,stopTone);
  connect(ff.txPushButton,&QPushButton::clicked,&qd,[&]()
  {
    if(transmitting)
      {
        stopTone();
        return;
      }
    int freq,duration;
    getValue(freq,ff.frequencySpinBox);
    getValue(duration,ff.durationSpinBox);
    saveValues();
    txFunctionsPtr->setToneParam((double)duration,(double)freq);
    if(dispatcherPtr->startTX(txFunctions::TXSENDTONE))
      {
        transmitting=true;
        ff.txPushButton->setText("STOP");
        ff.txPushButton->setStyleSheet("background-color: red; color: white");
        ff.txPushButton->setFont(txFont);
        ff.frequencySpinBox->setEnabled(false);
        ff.durationSpinBox->setEnabled(false);
        toneTimer.start((duration+3)*1000); // safety net if the end event never arrives
      }
  });

  qd.exec(); // Close button accepts, Esc rejects
  stopTone();
  saveValues();
  disconnect(endConn);
}
#endif

#ifndef Q_OS_ANDROID   // the Widgets dialog is not reachable from the Qt Quick screens (#215)
void txWidget::slotSweepSignal()
{
  QDialog qd;
  Ui::sweepForm ff;
  ff.setupUi(&qd);

  QSettings qSettings;
  qSettings.beginGroup("TX");
  setValue(qSettings.value("sweepLowerFreq",ff.lowerFrequencySpinBox->value()).toInt(),ff.lowerFrequencySpinBox);
  setValue(qSettings.value("sweepUpperFreq",ff.upperFrequencySpinBox->value()).toInt(),ff.upperFrequencySpinBox);
  setValue(qSettings.value("sweepDuration",ff.durationSpinBox->value()).toInt(),ff.durationSpinBox);
  qSettings.endGroup();

  int upperFreq;
  int lowerFreq;
  int  duration;
  if(qd.exec())
    {
      getValue(lowerFreq,ff.lowerFrequencySpinBox);
      getValue(upperFreq,ff.upperFrequencySpinBox);
      getValue(duration,ff.durationSpinBox);
      qSettings.beginGroup("TX");
      qSettings.setValue("sweepLowerFreq",lowerFreq);
      qSettings.setValue("sweepUpperFreq",upperFreq);
      qSettings.setValue("sweepDuration",duration);
      qSettings.endGroup();
      txFunctionsPtr->setToneParam((double)duration,(double)lowerFreq,(double)upperFreq);
      dispatcherPtr->startTX(txFunctions::TXSENDTONE);
    }
}
#endif



void txWidget::slotGenerateRepeaterTone()
{
  //  addToLog(QString("start of buffer %1").arg(soundIOPtr->txBuffer.count()),LOGTXMAIN);
  txFunctionsPtr->setToneParam(3.,1750);
  dispatcherPtr->startTX(txFunctions::TXSENDTONE);
  addToLog("sendTone",LOGTXMAIN);
}




void txWidget::slotEdit()
{
  if(txFunctionsPtr->txBusy())
    {
      QMessageBox::warning(this,"Editor","Transmission busy, editor not available");
      return;
    }
  imageViewerPtr->slotEdit();   // same path as the image's right-click Edit
}



void txWidget::applyTemplate()
{
  if(repeaterEnabled)
    {
      if(repeaterIdleImage)
        {
          txFunctionsPtr->applyTemplate(imageViewerPtr,repeaterIdleTemplate);
        }
      else
        {
          txFunctionsPtr->applyTemplate(imageViewerPtr,repeaterTemplate);
        }
    }
  else
    {
      txFunctionsPtr->applyTemplate(imageViewerPtr,galleryWidgetPtr->getTemplateFileName(ui->templatesComboBox->currentIndex()));
      ui->uploadToolButton->setEnabled(useHybrid && (transmissionModeIndex!=TRXSSTV));
    }

  updateQualityControls();   // a template can fix the size
  updateTxTime();

}

void txWidget::updateTxTime()
{
  int sizeKb,seconds,minutes;
  if(!imageViewerPtr->hasValidImage())
    {
      // nothing loaded: nothing to send
      lastTxSeconds=0;
      ui->sizeKbLabel->setText("0KB");
      ui->sizeDurationLabel->setText("0 s");
      return;
    }
  // The time follows from the compressed data, and asking for it (calcTxTime -> initDRMImage -> copyToBuffer) waits for a
  // background encode: that froze the GUI until the encode was done (#164). slotCompressionReady() calls this again.
  if(imageViewerPtr->encodePending()) return;
  seconds=txFunctionsPtr->calcTxTime(false,0);
  lastTxSeconds=seconds;
  updateOfdmPreview();
  minutes=seconds/60;
  seconds=seconds-minutes*60;
  if(minutes==0)
    {
      ui->sizeDurationLabel->setText(QString("%1 s").arg(seconds));
    }
  else
    {
      ui->sizeDurationLabel->setText(QString("%1 min %2 s").arg(minutes).arg(seconds));
    }
  sizeKb=round((double)imageViewerPtr->getFileSize()/1000.);
  ui->sizeKbLabel->setText( QString::number(sizeKb)+"KB");
  emit txTimeChanged();
}


void txWidget::setImages(const QStringList &files)
{
  addToLog(QString("setImages %1 files").arg(files.count()),LOGTXMAIN);
  imageViewerPtr->loadSegments(files);
}

void txWidget::setImageToSegment(QString fn,int seg)
{
  addToLog(QString("setImageToSegment %1 %2").arg(fn).arg(seg),LOGTXMAIN);
  if(seg<0) seg=imageViewerPtr->firstEmptySegment();
  imageViewerPtr->loadSegment(fn,qMax(0,seg));
}

int txWidget::txGridSegments() const
{
  return imageViewerPtr->gridColumns()*imageViewerPtr->gridRowCount();
}

void 	txWidget::setImage(QString fn)
{
  addToLog(QString("setImage %1").arg(fn),LOGTXMAIN);
  imageViewerPtr->openImage(fn,true,true,false,true);
  addToLog(QString("setImage %1 done").arg(fn),LOGTXMAIN);

}


void txWidget::setProgress(uint prg)
{
  ui->txProgressBar->setValue(prg);
  emit progressChanged((int)prg);
}

void txWidget::slotModeChanged(int m)
{

  addToLog("slotModeChange",LOGTXMAIN);
  if(transmissionModeIndex==TRXSSTV)
    {
      sstvModeIndexTx=txModeList[m];
      updateGridControl();
      applyTemplate();
    }
  scheduleSettingsSave();
}

// SSTV: stitched grids only make sense for modes larger than 512x400 (the size of PD160); DRM has no mode size
// A single DRM image is always zoom/pan, so it has no Stretch/Crop/Fit choice
// ---------------------------------------------------------------------------------------------------------------------------------------
// The preview of an analog OFDM picture: what a receiver would make of it, with white noise of the strength the box says.

static const double ofdmPreviewSnr[4]={0,30,20,12};
static const char *ofdmPreviewName[4]={"","strong signal","typical signal","weak signal"};

void txWidget::stopOfdmPreview(bool switchOff)
{
  ofdmPreviewTimer.stop();
  ofdmPreviewCancel=true;
  ofdmPreviewDirty=false;
  ofdmPreviewGeneration++;               // what is being made now is not wanted
  imageViewerPtr->clearReceptionPreview();
  if(switchOff) ui->ofdmPreviewComboBox->setCurrentIndex(0);
  emit ofdmPreviewChanged();
}

int txWidget::ofdmPreviewLevel() const {return ui->ofdmPreviewComboBox->currentIndex();}

void txWidget::setOfdmPreviewLevel(int level)
{
  level=qBound(0,level,ui->ofdmPreviewComboBox->count()-1);
  ui->ofdmPreviewComboBox->setCurrentIndex(level);
  updateOfdmPreview();
  emit ofdmPreviewChanged();
}

void txWidget::setOfdmSeconds(int seconds)
{
  if(!isOfdmMode(sstvModeIndexTx)) return;
  seconds=qBound(ofdmLengthLimits(sstvModeIndexTx).min,seconds,ofdmLengthLimits(sstvModeIndexTx).max);
  if(ui->ofdmLengthSpinBox->value()==seconds) return;
  ui->ofdmLengthSpinBox->setValue(seconds);      // valueChanged(): slotOfdmLengthChanged() does the rest
}

void txWidget::updateOfdmPreview()
{
  const bool wanted=transmissionModeIndex==TRXSSTV && isOfdmMode(sstvModeIndexTx) && ui->ofdmPreviewComboBox->currentIndex()>0 && imageViewerPtr->hasValidImage();
  if(!wanted)
    {
      if(imageViewerPtr->hasReceptionPreview() || ofdmPreviewRunning) stopOfdmPreview(false);
      return;
    }
  imageViewerPtr->setReceptionPreviewBusy(true);        // what is shown (if anything) is for what was before
  ofdmPreviewTimer.start();              // restarts the wait
  emit ofdmPreviewChanged();
}

void txWidget::slotOfdmPreviewChanged(int)
{
  updateOfdmPreview();
}

void txWidget::slotOfdmPreviewTimer()
{
  const int level=ui->ofdmPreviewComboBox->currentIndex();
  std::vector<unsigned char> rgb;
  if(level<=0 || !isOfdmMode(sstvModeIndexTx) || !sstvTx::ofdmPictureRgb(imageViewerPtr,sstvModeIndexTx,rgb)) return;
  if(ofdmPreviewRunning)
    {
      ofdmPreviewDirty=true;             // the one that is running is for what was before: it is made again when it is over
      ofdmPreviewCancel=true;
      return;
    }
  ofdmPreviewRunning=true;
  ofdmPreviewCancel=false;
  const int generation=++ofdmPreviewGeneration;
  const int nsym=ofdmTxSymbols(sstvModeIndexTx);
  const double snr=ofdmPreviewSnr[level];
  const aofdm::Config &cfg=ofdmConfigOf(sstvModeIndexTx);
  const bool smooth=rxOfdmSmooth;
  QThread *t=QThread::create([this,generation,rgb,nsym,snr,&cfg,smooth]()
    {
      std::vector<unsigned char> out((size_t)cfg.w*cfg.h*3);
      double psnr=0;
      const bool ok=aofdm::simulateReception(cfg,rgb.data(),nsym,snr,out.data(),&psnr,&ofdmPreviewCancel,smooth);
      QImage img;
      if(ok) img=QImage(out.data(),cfg.w,cfg.h,cfg.w*3,QImage::Format_RGB888).copy();
      QMetaObject::invokeMethod(this,"slotOfdmPreviewReady",Qt::QueuedConnection,Q_ARG(int,generation),Q_ARG(QImage,img),Q_ARG(double,psnr),Q_ARG(bool,ok));
    });
  connect(t,&QThread::finished,t,&QObject::deleteLater);
  ofdmPreviewThread=t;
  t->start();
}

void txWidget::slotOfdmPreviewReady(int generation,QImage img,double psnr,bool ok)
{
  ofdmPreviewRunning=false;
  ofdmPreviewThread=nullptr;
  if(ofdmPreviewDirty)
    {
      ofdmPreviewDirty=false;
      ofdmPreviewTimer.start(50);        // what it was made for has changed meanwhile
      return;
    }
  const int level=ui->ofdmPreviewComboBox->currentIndex();
  if(!ok || level<=0 || generation!=ofdmPreviewGeneration || !isOfdmMode(sstvModeIndexTx)) return;
  imageViewerPtr->setReceptionPreview(img,tr("Estimated reception, %1 (%2 dB), %3 s: %4 dB").arg(tr(ofdmPreviewName[level])).arg((int)ofdmPreviewSnr[level]).arg(ofdmSecondsOf(sstvModeIndexTx)).arg(psnr,0,'f',1));
  emit ofdmPreviewChanged();
}

void txWidget::slotOfdmLengthChanged(int s)
{
  if(!isOfdmMode(sstvModeIndexTx)) return;
  setOfdmSecondsOf(sstvModeIndexTx,s);
  initializeSSTVParametersIndex(sstvModeIndexTx,true);     // (the picture time of the mode in use)
  updateTxTime();
  scheduleSettingsSave();
}

void txWidget::updateGridControl()
{
  {
    // the length of an analog OFDM transmission is chosen here; the other modes have a fixed time
    const bool ofdm=(transmissionModeIndex==TRXSSTV) && isOfdmMode(sstvModeIndexTx);
    ui->ofdmLengthLabel->setVisible(ofdm);
    ui->ofdmLengthSpinBox->setVisible(ofdm);
    ui->ofdmPreviewLabel->setVisible(ofdm);
    ui->ofdmPreviewComboBox->setVisible(ofdm);
    if(!ofdm && (imageViewerPtr->hasReceptionPreview() || ui->ofdmPreviewComboBox->currentIndex()>0)) stopOfdmPreview(true);
    QSignalBlocker blocker(ui->ofdmLengthSpinBox);
    if(ofdm)
      {
        const sOfdmLength l=ofdmLengthLimits(sstvModeIndexTx);      // each mode has its own range and its own length
        ui->ofdmLengthSpinBox->setRange(l.min,l.max);
        ui->ofdmLengthSpinBox->setValue(ofdmSecondsOf(sstvModeIndexTx));
      }
  }
  bool allowed=(transmissionModeIndex==TRXDRM) ||
      ((SSTVTable[(int)sstvModeIndexTx].numberOfPixels>512 || SSTVTable[(int)sstvModeIndexTx].numberOfDisplayLines>400) && !isOfdmMode(sstvModeIndexTx));
  ui->sstvGridComboBox->setEnabled(allowed);
  ui->drmGridComboBox->setEnabled(allowed);
  int idx=allowed ? ui->sstvGridComboBox->currentIndex() : 0;
  ui->drmGridComboBox->setCurrentIndex(idx);
  static const int cols[4]={1,1,2,2};
  static const int rows[4]={1,2,1,2};
  imageViewerPtr->setGrid(cols[idx],rows[idx]);
  ui->drmResizeComboBox->setEnabled(!(transmissionModeIndex==TRXDRM && idx==0));
}

void txWidget::slotGridChanged(int i)
{
  gridLayout=i;
  ui->sstvGridComboBox->setCurrentIndex(i);
  ui->drmGridComboBox->setCurrentIndex(i);
  updateGridControl();
  applyTemplate();
  scheduleSettingsSave();
}

// Repopulates sstvModeComboBox from scratch with every mode and rebuilds
// txModeList (index -> esstvMode) in step; index<->mode conversions in
// this file go through txModeList instead of a direct cast.
void txWidget::rebuildModeComboBox()
{
  ui->sstvModeComboBox->blockSignals(true);
  ui->sstvModeComboBox->clear();
  txModeList.clear();
  for(int i=0;i<NUMSSTVMODES;i++)
    {
      esstvMode m=(esstvMode)i;
      ui->sstvModeComboBox->addItem(getSSTVModeNameLong(m));
      txModeList.append(m);
    }
  ui->sstvModeComboBox->blockSignals(false);
}

void txWidget::slotResizeChanged(int i)
{
  // Stretch / Crop / Fit / Free applies to the selected image or grid cell
  ui->sstvResizeComboBox->setCurrentIndex(i);
  ui->drmResizeComboBox->setCurrentIndex(i);
  imageViewerPtr->setFitMode(i);
  applyTemplate();
  framing=qBound(0,i,3);
  scheduleSettingsSave();
}





#ifndef Q_OS_ANDROID   // the Widgets dialog is not reachable from the Qt Quick screens (#215)
void txWidget::slotSnapshot()
{
  // Qt Multimedia camera capture (Phase 5 of the cross-platform plan) works on every OS,
  // so this is no longer __APPLE__-gated -- it also finally brings webcam capture to
  // macOS, which the old V4L2-only backend never supported.
  QImage image;
  {
    cameraDialog camera;
    if(camera.exec()!=QDialog::Accepted) return;
    QImage *im=camera.getImage();
    if(!im)
      {
        QMessageBox::warning(this,"Snapshot","No usable frame was received from the camera.");
        return;
      }
    image=*im;
  }
  QTemporaryFile itmp(txStockImagesPath+"/snapshotXXXXXX.jpg");
  itmp.setAutoRemove(false);
  if(!itmp.open() || !image.save(itmp.fileName()))
    {
      QMessageBox::warning(this,"Snapshot","Unable to save the camera image.");
      return;
    }
  setImage(itmp.fileName());
  galleryWidgetPtr->txStockImageChanged();
}

// The Beacon button is its own activity (#160), apart from the camera snapshot: click to start (what to send and how often), click again to stop
void txWidget::slotBeacon()
{
  if(beaconRunning)
    {
      stopBeacon();
      return;
    }
  bool camera;
  int minutes;
  {
    beaconDialog dialog(this);
    if(dialog.exec()!=QDialog::Accepted) return;
    camera=dialog.useCamera();
    minutes=dialog.minutes();
  }   // the camera settings dialog, if it was used, has released the camera: the beacon opens it for itself
  if(!camera && !imageViewerPtr->hasValidImage())
    {
      QMessageBox::warning(this,"Beacon","There is no picture on the Transmit tab to send. Load a picture first, or choose the webcam.");
      return;
    }
  startBeacon(minutes,camera);
}
#endif



void txWidget::setSettingsTab()
{
  {
    if(transmissionModeIndex==TRXDRM)
      {
        ui->hybridCheckBox->setEnabled(true);
        ui->uploadToolButton->setEnabled(useHybrid && (transmissionModeIndex!=TRXSSTV));
        ui->binaryToolButton->setEnabled(true);
        qualityLocked=false;
        updateQualityControls();
        ui->sizeKbLabel->setEnabled(true);
        ui->sizeDurationLabel->setEnabled(true);
        mainWindowPtr->setSSTVDRMPushButton(true);
      }
    else
      {
        ui->hybridCheckBox->setEnabled(false);
        ui->uploadToolButton->setEnabled(false);
        ui->binaryToolButton->setEnabled(false);
        qualityLocked=true;
        updateQualityControls();
        ui->sizeKbLabel->setEnabled(false);
        ui->sizeDurationLabel->setEnabled(false);
        ui->sizeDurationLabel->setText("-");
        mainWindowPtr->setSSTVDRMPushButton(false);
      }
  }
  applyTemplate();
}


// the Quality slider moved (also called with the value read back from the settings)
void txWidget::slotQuality(int step)
{
  step=drmClampStep(step);
  if(sizeChanged || qualityStep!=step || byteTarget)
    {
      sizeChanged=true;
      byteTarget=false;
      qualityStep=step;
      scheduleSettingsSave();
      if(ui->qualitySlider->isSliderDown())
        {
          // live update while dragging; coalesce the expensive re-encode
          if(!sizeApplyTimer.isActive()) sizeApplyTimer.start();
        }
      else slotSizeApply();
    }
}

// another entry of the resolution box
void txWidget::slotScale(int index)
{
  index=qBound(0,index,drmScaleCount()-1);
  if(scaleIndex==index && !byteTarget) return;
  scaleIndex=index;
  byteTarget=false;
  sizeChanged=true;
  scheduleSettingsSave();
  slotSizeApply();
}

// the repeater sends by a size in bytes (Configuration > Repeater), whatever the slider says; the next move of the slider or the next picture ends it
void txWidget::useByteTarget(uint bytes)
{
  byteTargetSize=qBound((uint)MINDRMSIZE,bytes,(uint)MAXDRMSIZE);
  byteTarget=true;
  sizeChanged=true;
  slotSizeApply();
}

// compress (DRM) or just render the picture with what the controls say, in this thread
void txWidget::applyCompression()
{
  const bool drm=(transmissionModeIndex==TRXDRM);
  if(byteTarget) imageViewerPtr->setSize(byteTargetSize,drm);
  else imageViewerPtr->setQuality(qualityStep,drmScaleDivisor(scaleIndex),drm);
}

void txWidget::slotCompressionReady()
{
  imageViewerPtr->displayImage();
  updateTxTime();
}

void txWidget::slotSizeReleased()
{
  sizeApplyTimer.stop();
  if(sizeChanged) slotSizeApply();
}

void txWidget::slotSizeApply()
{
  if(txFunctionsPtr->txBusy()) return;   // never re-encode the picture while it is being transmitted

  bool dragging=ui->qualitySlider->isSliderDown();
  busyCursor busy(!dragging && settingsReady);   // not while init() sets the controls up: nothing to wait for, and the window is not in use yet (#195)
  sizeChanged=false;
  imageViewerPtr->setAsyncEncode(true);   // the encode (AVIF or JPEG2000) runs in the background; compressionReady() shows the result
  applyCompression();
  imageViewerPtr->setAsyncEncode(false);
  if(!imageViewerPtr->encodePending())
    {
      imageViewerPtr->displayImage();
      updateTxTime();
    }
}

void txWidget::setModeLock(int busy)
{
  int i;
  for(i=0;i<TRXNOMODE;i++)
    {
      ui->settingsTableWidget->setTabEnabled(i,(busy<0)||(i==busy));
    }
}

void txWidget::slotTransmissionMode(int rxtxMode)
{
  emit modeSwitch(rxtxMode);
}

void txWidget::changeTransmissionMode(int rxtxMode)
{
  int i;
  transmissionModeIndex=(etransmissionMode)rxtxMode;
  if((transmissionModeIndex>=0)&&(transmissionModeIndex<TRXNOMODE))
    {
      for(i=0;i<TRXNOMODE;i++)
        {
          if(i!=transmissionModeIndex) ui->settingsTableWidget->widget(i)->setEnabled(false);
        }
      ui->settingsTableWidget->widget(transmissionModeIndex)->setEnabled(true);
      ui->settingsTableWidget->blockSignals(true);
      ui->settingsTableWidget->setCurrentIndex(transmissionModeIndex);
      ui->settingsTableWidget->blockSignals(false);

    }
  setSettingsTab();
  ui->txNotificationList->setVisible(transmissionModeIndex==TRXDRM && !lowRes);   // hybrid notifications are DRM-only
  updateGridControl();   // grid availability and canvas size depend on the mode
  static int lastMode=-1;
  bool modeChanged=(lastMode>=0 && lastMode!=transmissionModeIndex);
  lastMode=transmissionModeIndex;
  if(transmissionModeIndex==TRXDRM)
    {
      slotSizeApply();   // re-renders through setSize()
    }
  else if(modeChanged)
    {
      applyTemplate();   // re-render at the SSTV canvas size
    }
}

void txWidget::slotEncodingChanged(int enc)
{
  imageViewerPtr->setEncoding(enc);
  slotImageChanged();   // size range, re-encode and TX time follow the codec
  scheduleSettingsSave();
}

void txWidget::slotProfileChanged(int i)
{
  drmProfileConfigPtr->getDRMParams(i,drmParams);
  drmProfileIndex=i;
  setParams();
  scheduleSettingsSave();
}

void txWidget::reloadProfiles()
{
  int index;
  index= ui->drmProfileComboBox->currentIndex();
  setProfileNames();
  index=qBound(0,index,qMax(0,ui->drmProfileComboBox->count()-1));
  ui->drmProfileComboBox->setCurrentIndex(index);   // refilling the box left it on the first profile
  slotProfileChanged(index);
}

void txWidget::setProfileNames()
{
  QString tmp;
  ui->drmProfileComboBox->clear();
  if(drmProfileConfigPtr->getName(0,tmp))
    {
      ui->drmProfileComboBox->addItem(tmp);
    }
  if(drmProfileConfigPtr->getName(1,tmp))
    {
      ui->drmProfileComboBox->addItem(tmp);
    }
  if(drmProfileConfigPtr->getName(2,tmp))
    {
      ui->drmProfileComboBox->addItem(tmp);
    }
}

void txWidget::slotImageChanged()
{
  if(transmissionModeIndex==TRXDRM)
    {
      byteTarget=false;   // a new picture: the slider and the resolution box decide again (the repeater asks for its size after the picture is set)
    }
  slotSizeApply();
  updateQualityControls();   // a template or a grid was switched on or off
  ui->uploadToolButton->setEnabled(useHybrid && (transmissionModeIndex!=TRXSSTV));
  updateTxTime();
}

void txWidget::slotBinary()
{
  if(busyNotice()) return;
  slotGetParams();
  doTx=TXBINARY;
  dispatcherPtr->startDRMTxBinary();
}

void txWidget::slotHybridToggled()
{
  getValue(useHybrid,ui->hybridCheckBox);
  ui->uploadToolButton->setEnabled(useHybrid && (transmissionModeIndex!=TRXSSTV));
  updateTxTime();
  scheduleSettingsSave();
}


void txWidget::txTestPattern(etpSelect sel)
{
  // the pattern is a single full-size image: drop any stitched grid first
  if(gridLayout!=0 || ui->sstvGridComboBox->currentIndex()!=0)
    {
      gridLayout=0;
      ui->sstvGridComboBox->setCurrentIndex(0);
      ui->drmGridComboBox->setCurrentIndex(0);
      updateGridControl();
    }
  txFunctionsPtr->txTestPattern(imageViewerPtr,sel);
  if(transmissionModeIndex==TRXSSTV) applyTemplate();   // scale to the mode like any other image
}

void txWidget::startNotifyCheck(QString fn)
{
  mask="Dummy"+fn+"+++*";
  numberOfNotifyChecks=NUMBEROFNOTIFYCHECKS;
  notifyTimer.start();
  notifyBusy=false;
}

void txWidget::slotNotifyTimeout()
{
  if(notifyBusy)
    {
      numberOfNotifyChecks--;
      if(numberOfNotifyChecks>=0)
        {
          notifyTimer.start();
        }
      return;
    }
  notifyBusy=true;
  ff.setupFtp("Notify check", hybridFtpRemoteHost,hybridFtpPort,hybridFtpLogin,hybridFtpPassword,hybridFtpRemoteDirectory+"/"+hybridNotifyDir);
  ff.listFiles(mask,true);
}

void txWidget::slotListingDone(bool err)
{
  int i;
  QString info;
  QString tmp;
  QList <QUrlInfo> notifications;
  if(err) return;
  notifications=ff.getListing();

  for(i=0;i<notifications.count();i++)
    {
      tmp=notifications.at(i).name();
      tmp.replace("Dummyde_","");
      tmp.replace("+++."," ");
      info += tmp;
    }
  ui->txNotificationList->setPlainText(info);
  numberOfNotifyChecks--;
  if(numberOfNotifyChecks>=0)
    {
      notifyTimer.start();
    }
  notifyBusy=false;
}

void txWidget::sendRepeaterImage(esstvMode rxMode)
{
  useHybrid=0;
  setValue(useHybrid,ui->hybridCheckBox);
  rxWidgetPtr->getImageViewerPtr()->slotToTX();
  repeaterTxDelayTimer.start(repeaterTxDelay*1000);

  if(transmissionModeIndex==TRXSSTV)
    {
      if(repeaterTxMode==0) txMode=rxMode; // 0 index = Same as RX
      else txMode=(esstvMode)(repeaterTxMode-1);
      slotModeChanged(txMode);
    }
}


void txWidget::slotRepaterDelay()
{
  addToLog("repeater send image",LOGTXMAIN);
//  qDebug() << "starting repeater tx";
  repeaterIdleImage=false;
  repeaterTimer->start(60000*repeaterImageInterval);  //retrigger repeater timer for idle images
  //
  // imPtr points to image to send
  doTx=TXNORMAL;
  useByteTarget(repeaterImageSize*1000);
  prepareTx();
}





void txWidget::slotRepeaterTimer()
{
  QString fn;
  QFile fi;
  repeaterTimer->start(60000*repeaterImageInterval); //retrigger repeater timer
  if( txFunctionsPtr->txBusy()
      || rxWidgetPtr->rxBusy()
      || !repeaterEnabled )
    {
      return;
    }

  switch(repeaterIndex)
    {
    case 0:
      fn=repeaterImage1;
      break;
    case 1:
      fn=repeaterImage2;
      break;
    case 2:
      fn=repeaterImage3;
      break;
    case 3:
      fn=repeaterImage4;
      break;
    default:
      fn=repeaterImage1;
      break;
    }
  fi.setFileName(fn);
  if (fi.exists())
    {
      slotModeChanged(repeaterIdleTxMode);
      setImage(fn);
      repeaterIdleImage=true;
      doTx=TXNORMAL;
      addToLog("repeater send idle image",LOGTXMAIN);
      useByteTarget(repeaterImageSize*1000);
      prepareTx();
    }
  repeaterIndex++;
  if(repeaterIndex>3) repeaterIndex=0;
}














void txWidget::beaconSkipped(const QString &reason)
{
  QString msg=QString("WA8LMF Beacon Mode not sent %1: %2").arg(QTime::currentTime().toString("HH:mm")).arg(reason);
  addToLog(msg,LOGTXMAIN);
  beaconError=msg;
  if(beaconRunning)
    {
      beaconArm(30000);
      slotBeaconTick();
    }
}

void txWidget::beaconRestartInterval()
{
  beaconArm(60000*beaconMinutes);
}

// while the countdown is paused nothing may start the timer: the time is kept and Resume starts it
void txWidget::beaconArm(int ms)
{
  if(beaconPaused)
    {
      beaconPausedLeft=ms;
      return;
    }
  beaconTimer.start(ms);
}

// the pause button is also the resume button
void txWidget::slotBeaconPause()
{
  if(!beaconRunning) return;
  if(beaconPaused)
    {
      beaconPaused=false;
      beaconTimer.start(beaconPausedLeft);
    }
  else
    {
      beaconPausedLeft=beaconTimer.isActive() ? beaconTimer.remainingTime() : 60000*beaconMinutes;   // not active: a picture is on its way, the interval was just armed
      beaconTimer.stop();
      beaconPaused=true;
    }
  updateBeaconUi();
  slotBeaconTick();
}

// a picture now, from the live camera: the same checks as the timer, and the interval starts again from here
void txWidget::slotBeaconSendNow()
{
  if(!beaconRunning || beaconPending) return;
  beaconHold=false;
  beaconTimer.stop();
  beaconShoot();
}

void txWidget::updateBeaconUi()
{
  QIcon icon;
  QString tip;
  ui->beaconPauseToolButton->setVisible(beaconRunning);
  ui->beaconNowToolButton->setVisible(beaconRunning);
  // the Pause button keeps its own icon; it is lit amber while paused: the button is pressed in, click it to resume
  if(beaconPaused)
    {
      ui->beaconPauseToolButton->setStyleSheet(pauseBaseSheet+"QToolButton { background-color: rgba(255,170,0,110); border: 1px solid rgb(200,120,0); border-radius: 4px; }");
      ui->beaconPauseToolButton->setToolTip("Resume the beacon");
    }
  else
    {
      ui->beaconPauseToolButton->setStyleSheet(pauseBaseSheet);
      ui->beaconPauseToolButton->setToolTip("Pause the beacon countdown");
    }
  ui->beaconPauseToolButton->setStatusTip(ui->beaconPauseToolButton->toolTip());
  if(beaconRunning)
    {
      // the beacon icon with a green tint overlay
      QPixmap pm(":/icons/tb_beacon.png");
      QPainter painter(&pm);
      painter.setCompositionMode(QPainter::CompositionMode_SourceAtop);
      painter.fillRect(pm.rect(),QColor(0,200,0,130));
      painter.end();
      icon=QIcon(pm);
      ui->beaconToolButton->setStyleSheet(beaconBaseSheet+"QToolButton { background-color: rgba(0,200,0,70); border: 1px solid rgb(0,140,0); border-radius: 4px; }");
      tip=QString("WA8LMF Beacon Mode, %1, every %2 min - click to stop").arg(QString(beaconUsesCamera ? "webcam" : "picture")).arg(beaconMinutes);
    }
  else
    {
      icon=QIcon(":/icons/tb_beacon.png");
      ui->beaconToolButton->setStyleSheet(beaconBaseSheet);
      tip="WA8LMF Beacon Mode";
    }
  ui->beaconToolButton->setIcon(icon);
  ui->beaconToolButton->setToolTip(tip);
  ui->beaconToolButton->setStatusTip(tip);
}

void txWidget::startBeacon(int minutes,bool useCamera)
{
  if(beaconRunning) stopBeacon();
  beaconMinutes=minutes;
  beaconUsesCamera=useCamera;
  beaconRunning=true;
  beaconPending=false;
  beaconError.clear();
  beaconCameraProblem.clear();
  livePaused=false;
  liveKey=useCamera ? imageViewerPtr->getImagePtr()->cacheKey() : 0;   // another picture than the one the live picture put there means the user loaded their own
  updateBeaconUi();
  // The first picture is sent after 10 s: time to adjust the transmit settings (and, with the camera, for its exposure to settle).
  beaconHold=true;
  beaconPaused=false;
  beaconArm(10000);
  beaconTick.start();
  if(useCamera)
    {
      // The camera stays on from here until the beacon is stopped and its live picture is shown on this tab; the first picture is the newest live frame.
      beaconCap.start();
      beaconCap.setPreviewWanted(liveAllowed());
    }
  slotBeaconTick();
}

void txWidget::stopBeacon()
{
  beaconRunning=false;
  beaconPending=false;
  beaconHold=false;
  beaconPaused=false;
  beaconPausedLeft=0;
  beaconTimer.stop();
  beaconTick.stop();
  beaconCap.stop();
  beaconError.clear();
  beaconCameraProblem.clear();
  livePaused=false;
  updateBeaconUi();
  emit beaconCountdownChanged(QString(),false);
}

void txWidget::slotBeaconTick()
{
  if(!beaconRunning) return;
  beaconCap.setPreviewWanted(liveAllowed());   // once a second: off while the tab is hidden or a picture is on its way
  if(!beaconCameraProblem.isEmpty())
    {
      emit beaconCountdownChanged(beaconCameraProblem,true);
      return;
    }
  if(beaconPaused)
    {
      int sec=(beaconPausedLeft+999)/1000;
      emit beaconCountdownChanged(QString("WA8LMF Beacon Mode paused: %1:%2 left").arg(sec/60).arg(sec%60,2,10,QChar('0')),false);
      return;
    }
  if(!beaconError.isEmpty())
    {
      emit beaconCountdownChanged(beaconError,true);
      return;
    }
  QString txt;
  if(beaconTimer.isActive())
    {
      int sec=(beaconTimer.remainingTime()+999)/1000;
      txt=QString("WA8LMF Beacon Mode: next in %1:%2").arg(sec/60).arg(sec%60,2,10,QChar('0'));
    }
  else txt="WA8LMF Beacon Mode: preparing transmission";
  emit beaconCountdownChanged(txt,false);
}

void txWidget::slotBeaconTimer()
{
  if(!beaconRunning) return;
  if(beaconPending) return;
  beaconShoot();
}

// the checks and the camera frame of one picture: the timer calls it, and so does Send now
void txWidget::beaconShoot()
{
  if(beaconHold)
    {
      beaconHold=false;
      if(!beaconUsesCamera)
        {
          beaconTransmitLoaded();   // the picture on the tab, as it is now
          return;
        }
      // the first picture: the newest live frame, or the picture on the tab when the camera has not delivered one yet
      QImage first=beaconCap.grab();
      if(first.isNull()) beaconTransmitLoaded();
      else slotBeaconFrame(first);
      return;
    }
  if(rxWidgetPtr->rxBusy())
    {
      beaconSkipped("a picture is being received");
      return;
    }
  if(txFunctionsPtr->txBusy() || mainWindowPtr->busyMode()>=0)
    {
      beaconSkipped("the transmitter is busy");
      return;
    }
  if(calTxActive)
    {
      beaconSkipped("a calibration transmission is running");
      return;
    }
  if(transmissionModeIndex!=TRXSSTV && transmissionModeIndex!=TRXDRM)
    {
      beaconSkipped("no SSTV or DRM transmit mode is selected");
      return;
    }
  if(!beaconUsesCamera)
    {
      beaconTransmitLoaded();
      return;
    }
  QImage image=beaconCap.grab();
  if(image.isNull())
    {
      beaconSkipped(beaconCap.problemText().isEmpty() ? QString("the camera gave no picture") : beaconCap.problemText());
      return;
    }
  slotBeaconFrame(image);
}

// the camera is lost: shown in place of the countdown, the beacon stays on its schedule and the camera is opened again by itself
void txWidget::slotBeaconFailed(const QString &reason)
{
  if(!beaconRunning) return;
  beaconCameraProblem=QString("WA8LMF Beacon Mode camera problem %1: %2").arg(QTime::currentTime().toString("HH:mm"),reason);
  slotBeaconTick();
}

void txWidget::slotBeaconRecovered()
{
  beaconCameraProblem.clear();
  slotBeaconTick();
}

// a live camera picture: shown on this tab under the template until a picture is on its way to the air
void txWidget::slotBeaconLive(const QImage &image)
{
  if(!liveAllowed()) return;
  if(liveKey!=0 && imageViewerPtr->getImagePtr()->cacheKey()!=liveKey)
    {
      livePaused=true;   // the user loaded a picture of their own: it stays until the next transmission is over
      return;
    }
  if(imageViewerPtr->setLiveFrame(image)) liveKey=imageViewerPtr->getImagePtr()->cacheKey();
}

bool txWidget::liveAllowed() const
{
  return beaconRunning && beaconUsesCamera && !livePaused && !txLocked && !beaconPending && !calTxActive && !txFunctionsPtr->txBusy() && ((isVisible() && !window()->isMinimized()) || liveHostShown);
}

void txWidget::resumeLive()
{
  livePaused=false;
  liveKey=(beaconRunning && beaconUsesCamera) ? imageViewerPtr->getImagePtr()->cacheKey() : 0;
  beaconCap.setPreviewWanted(liveAllowed());
}

void txWidget::slotBeaconFrame(const QImage &image)
{
  if(!beaconRunning) return;
  QString fn=QDir::tempPath()+"/qsstv_beacon.jpg";
  if(!image.save(fn,"JPG",95))
    {
      beaconSkipped("the camera picture could not be saved");
      return;
    }
  setImage(fn);
  if(!imageViewerPtr->hasValidImage())
    {
      beaconSkipped("the camera picture could not be loaded");
      return;
    }
  liveKey=imageViewerPtr->getImagePtr()->cacheKey();   // if this one is not sent after all, the live picture goes on from here
  beaconTransmitLoaded();
}

// sends the picture in the TX image viewer with the current Transmit settings
void txWidget::beaconTransmitLoaded()
{
  if(!beaconRunning) return;
  // the capture takes a few seconds: check that nothing started meanwhile
  if(rxWidgetPtr->rxBusy())
    {
      beaconSkipped("a picture is being received");
      return;
    }
  if(txFunctionsPtr->txBusy() || mainWindowPtr->busyMode()>=0)
    {
      beaconSkipped("the transmitter is busy");
      return;
    }
  if(!imageViewerPtr->hasValidImage())
    {
      beaconSkipped("no valid picture to transmit");
      return;
    }
  beaconRestartInterval();
  beaconPending=true;
  doTx=TXNORMAL;
  prepareTx();
}

// the GPS is set up and enabled in Configuration > GPS
bool txWidget::gpsUsable() const
{
  return gpsEnabled && !gpsPort.isEmpty();
}

// plain: the GPS is off, or not set up in Configuration; green: the position follows the GPS; amber: switched on, but no position now
void txWidget::updateGpsButton()
{
  const bool usable=gpsUsable();
  const bool on=usable && gpsTracking;
  QString tip,box;
  if(!usable)
    {
      tip="GPS is off in Configuration";
    }
  else if(!on)
    {
      tip="Click: follow the GPS";
    }
  else if(gpsTrackState==gpsReader::TRACKFIXED)
    {
      box=gpsGreenBox;
      tip="Following the GPS. Click: stop";
    }
  else
    {
      box=gpsAmberBox;
      tip="No position from the GPS now. Click: stop";
    }
  ui->gpsToolButton->setStyleSheet(gpsSheet(gpsBaseSheet,gpsButtonFont,box));
  ui->gpsToolButton->setToolTip(tip);
  ui->gpsToolButton->setStatusTip(tip);
  updatePositionBoxes();
}

// the boxes show what the GPS says while it is followed: they are typed in when it is not
void txWidget::updatePositionBoxes()
{
  const bool lock=gpsTracking && gpsUsable();
  ui->latLineEdit->setReadOnly(lock);
  ui->lonLineEdit->setReadOnly(lock);
  ui->latLineEdit->setToolTip(lock?QString("Set by the GPS. Switch the GPS button off to type"):latBoxTip);
  ui->lonLineEdit->setToolTip(lock?QString("Set by the GPS. Switch the GPS button off to type"):lonBoxTip);
}

// the only control of the GPS: on (the position follows the receiver until it is clicked again) or off; a quick on and off is one reading
void txWidget::slotGpsToggle()
{
  if(!gpsUsable())
    {
      QMessageBox::information(this,"GPS","The GPS is not enabled.\nSet it up in Options > Configuration > GPS.");
      return;
    }
  gpsTracking=!gpsTracking;
  gpsTrackState=-1;
  gpsTrackReason.clear();
  if(gpsTracking) gpsReaderPtr->startTracking();
  else gpsReaderPtr->stopTracking();
  updateGpsButton();
  scheduleSettingsSave();
}

void txWidget::setGpsTracking(bool on)
{
  if(on && !gpsUsable()) return;
  if(gpsTracking==on) return;
  gpsTracking=on;
  gpsTrackState=-1;
  gpsTrackReason.clear();
  if(gpsTracking) gpsReaderPtr->startTracking();
  else gpsReaderPtr->stopTracking();
  updateGpsButton();
  scheduleSettingsSave();
}

// Configuration > GPS was closed with OK, or the program has started: the tracking runs with the settings now in force
void txWidget::gpsSettingsChanged()
{
  gpsTrackState=-1;
  gpsTrackReason.clear();
  if(gpsTracking && gpsUsable()) gpsReaderPtr->startTracking();
  else gpsReaderPtr->stopTracking();
  updateGpsButton();
}

// a position from the receiver, about once a second while the button is on
void txWidget::slotGpsPosition(double lat,double lon)
{
  if(!gpsTracking) return;
  const QString latText=formatCoordinate(lat,true,gpsCoordFormat);
  const QString lonText=formatCoordinate(lon,false,gpsCoordFormat);
  if(latText!=ui->latLineEdit->text() || lonText!=ui->lonLineEdit->text())   // a receiver that stands still sends the same text again and again
    {
      setValue(latText,ui->latLineEdit);
      setValue(lonText,ui->lonLineEdit);
      slotGetParams();   // takes the values over and renders the template again (when nothing is being sent)
    }
  // the place follows when the position has left the area of the last lookup; after a failure (offline) it is tried again once a minute
  if(!gpsPlaceLookup || placeAwaiting) return;
  if(placeFailedAt.isValid() && placeFailedAt.elapsed()<placeRetryAfterMs) return;
  const double spot=placeLookup::sameSpotDegrees;
  if(placeCellKnown && std::fabs(lat-placeLat)<spot && std::fabs(lon-placeLon)<spot) return;
  requestPlace();
}

// the state of the receiver changed: the button shows it, the status bar and the log say why when there is no position
void txWidget::slotGpsTrackingState(int state,const QString &reason)
{
  if(!gpsTracking) return;
  gpsTrackState=state;
  gpsTrackReason=reason;
  if(state!=gpsReader::TRACKFIXED)
    {
      const QString message=QString("GPS: %1").arg(reason);
      addToLog(message,LOGTXMAIN);
      statusBarPtr->showMessage(message,20000);
    }
  else addToLog("GPS: position arriving",LOGTXMAIN);
  updateGpsButton();
}

bool txWidget::requestPlace()
{
  if(!gpsPlaceLookup || placeAwaiting) return false;
  double lat,lon;   // whatever the notation, as long as it is one (range included)
  if(!parseCoordinateText(imageViewerPtr->latitude,true,lat) || !parseCoordinateText(imageViewerPtr->longitude,false,lon)) return false;
  if(!placeLookupPtr->requestPlace(lat,lon,placeWaitMs)) return false;
  placeKey=imageViewerPtr->latitude+"|"+imageViewerPtr->longitude;
  placeAwaiting=true;
  placeCellKnown=true;
  placeLat=lat;
  placeLon=lon;
  placeState=PLACELOOKING;
  emit placeStateChanged();
  return true;
}

QString txWidget::placeNow() const
{
  return imageViewerPtr->place;
}

void txWidget::lookupPlaceNow()
{
  placeFailedAt.invalidate();   // a failure of before does not hold the new try back
  placeCellKnown=false;         // and a lookup of before does not count as this one: the tracking asks again with the next position
  placeKey.clear();
  placeState=PLACEIDLE;
  placeReason.clear();
  requestPlace();               // without a position in the boxes (yet) nothing is asked: the first position that arrives asks
  emit placeStateChanged();
}

void txWidget::slotPlaceReady(bool ok,const QString &place,const QString &reason)
{
  if(!placeAwaiting) return;   // somebody else's result, such as the Test button of Configuration > GPS
  placeAwaiting=false;
  if(ok)
    {
      placeFailedAt.invalidate();
      placeState=PLACEIDLE;
      placeReason.clear();
      setValue(place,ui->placeLineEdit);
      slotGetParams();   // takes the place over and renders the template again
    }
  else
    {
      const bool first=!placeFailedAt.isValid();   // not the same message every minute while offline
      placeFailedAt.start();
      placeCellKnown=false;   // the tracking asks again after a minute, also when the receiver stands still
      placeKey.clear();       // the next time the position is left or read, the lookup is tried again
      const QString message=QString("Place lookup: %1, keeping the last place").arg(reason);
      addToLog(message,LOGTXMAIN);
      if((gpsTracking && first) || beaconRunning) statusBarPtr->showMessage(message,20000);
      placeState=PLACEFAILED;
      placeReason=reason;
    }
  emit placeStateChanged();
}

// Writes both boxes in the given format. Text that is no coordinate (free text such as 47°N or a name) stays as it is.
void txWidget::convertPosition(int format)
{
  double degrees;
  if(parseCoordinateText(ui->latLineEdit->text(),true,degrees)) setValue(formatCoordinate(degrees,true,format),ui->latLineEdit);
  if(parseCoordinateText(ui->lonLineEdit->text(),false,degrees)) setValue(formatCoordinate(degrees,false,format),ui->lonLineEdit);
}

// Another position format in Configuration > GPS: the boxes follow. The place stays, it belongs to the same position.
void txWidget::positionFormatChanged()
{
  if(gpsCoordFormat==positionFormat) return;
  positionFormat=gpsCoordFormat;
  const bool sameKey=(ui->latLineEdit->text()+"|"+ui->lonLineEdit->text()==placeKey);
  convertPosition(positionFormat);
  slotGetParams();   // takes the values over and renders the template again
  if(sameKey) placeKey=imageViewerPtr->latitude+"|"+imageViewerPtr->longitude;
}

// typed-in coordinates: the place follows them, but only when they changed (a box that is just left must not replace a place typed in)
void txWidget::slotPositionEdited()
{
  // in decimal degrees the text is printed as typed; in degrees and minutes whatever was typed or pasted is converted
  if(gpsCoordFormat==COORDDEGMIN) convertPosition(COORDDEGMIN);
  slotGetParams();
  if(imageViewerPtr->latitude+"|"+imageViewerPtr->longitude==placeKey) return;
  requestPlace();   // nobody waits for this one
}

