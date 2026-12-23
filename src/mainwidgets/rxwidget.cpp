#include "rxwidget.h"
#include "appglobal.h"
#include "dispatcher.h"
#include "dirdialog.h"
#include "rxfunctions.h"
#include "imageviewer.h"
#include "sstvparam.h"
#include "filterparam.h"
#include "mainwindow.h"
#include "soundbase.h"
#include "vumeter.h"
#include "sstvrx.h"
#include "txwidget.h"
#include "guiconfig.h"
#include "mainwindow.h"
#include "configparams.h"
#include "ftpthread.h"
#include "dispatch/filedecoder.h"
#include "ui_rxwidget.h"
#include "uimode.h"
#include "noisereduce.h"
#ifndef Q_OS_ANDROID
#include "scunetmodule.h"
#include <QProgressBar>
#endif
#ifndef Q_OS_ANDROID
#include "extviewer.h"   // the viewer windows are not built on Android (#215)
#endif
#include <QHBoxLayout>
#include <QDialog>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QDialogButtonBox>
#include <QVBoxLayout>


rxWidget::rxWidget(QWidget *parent):QWidget(parent),ui(new Ui::rxWidget)
{
  ui->setupUi(this);
  styleToolButtons(this);
  rxFunctionsPtr=new rxFunctions();
  ui->syncWidget->setHorizontal(false);
  ui->syncWidget->setLabelText("S");

  ui->vuWidget->setHorizontal(true);
  ui->vuWidget->setLabelText("V");
  imageViewerPtr=ui->imageFrame;
  buildQualityDialog();


  rebuildModeComboBox();
  const QStringList writable=writableImageFormats();
  foreach(QString f,commonImageFormats())
    {
      if(writable.contains(f)) ui->defaultImageFormatComboBox->addItem(f);
    }
  QStringList strLst;
  strLst << "Low" << "Normal"  << "High" << "DX";
  ui->sensitivityComboBox->insertItems(0,strLst);
  connect(&rxFunctionsPtr->sstvRxPtr->syncWideProc,SIGNAL(callReceived(QString)),SLOT(slotNewCall(QString)));
  connect(rxFunctionsPtr->sstvRxPtr,SIGNAL(resetCall()),SLOT(slotResetCall()));
  connect(rxFunctionsPtr->sstvRxPtr,SIGNAL(micECallReceived(QString)),SLOT(slotMicECall(QString)));
  connect(ui->logPushButton,SIGNAL(clicked()),SLOT(slotLogCall()));
  connect(ui->whoPushButton,SIGNAL(clicked()),SLOT(slotWho()));
  settingsSaveTimer.setSingleShot(true);
  settingsSaveTimer.setInterval(1000);
  connect(&settingsSaveTimer,SIGNAL(timeout()),SLOT(slotSaveSettings()));
  connect(ui->fixFilePushButton,SIGNAL(clicked()),SIGNAL(fixFileRequested()));
  connect(&ff,SIGNAL(listingDone(bool)),SLOT(slotWhoResult(bool)));
  doRemove=false;
}

rxWidget::~rxWidget()
{
  writeSettings();
  rxFunctionsPtr->terminate();
  delete rxFunctionsPtr;
}

void rxWidget::init()
{
  splashMessage(QString( "Setting up RX" ));

  qApp->processEvents();
  readSettings();
  //  imageViewerPtr->createImage(QSize(320,256),QColor(0,0,128),imageStretch);
  imageViewerPtr->createImage(QSize(320,256),imageBackGroundColor,imageStretch);
  imageViewerPtr->setType(imageViewer::RXIMG);
  setSettingsTab();

  rxFunctionsPtr->init();


  // make connections after initialization
  connect(ui->startStopToolButton, SIGNAL(clicked()),SLOT(slotStartStop()));
  if(!uiMode::qml() && !(fileDecoderPtr && fileDecoderPtr->isBatch()))
    {
      // the receiver also stops by itself (sound device lost, end of a decoded file, a transmission): the button follows it
      connect(&startStopTimer,&QTimer::timeout,this,&rxWidget::updateStartStopButton);
      startStopTimer.start(250);
    }
  connect(ui->resyncToolButton,SIGNAL(clicked()),SLOT(slotResync()));
  connect(ui->decodeFileToolButton,SIGNAL(clicked()),SLOT(slotDecodeFile()));
  connect(ui->autoSaveCheckBox,SIGNAL(clicked()),SLOT(slotGetParams()));
  connect(ui->autoSlantAdjustCheckBox,SIGNAL(clicked()),SLOT(slotGetParams()));
  connect(autoCleanCopyCheckBox,SIGNAL(clicked()),SLOT(slotGetParams()));
  connect(noiseBlankerCheckBox,SIGNAL(clicked()),SLOT(slotGetParams()));
  connect(avgPhaseCheckBox,SIGNAL(clicked()),SLOT(slotGetParams()));
  connect(ofdmSmoothCheckBox,SIGNAL(clicked()),SLOT(slotGetParams()));
  connect(pictureFilterComboBox,SIGNAL(currentIndexChanged(int)),SLOT(slotGetParams()));
  for(QCheckBox *cb:{nrSmoothingCheckBox,nrEdgeSharpenCheckBox,nrLineFillCheckBox,nrFlatCleanCheckBox,nrTintFixCheckBox})
    connect(cb,SIGNAL(clicked()),SLOT(slotDenoiseStepChanged()));
#ifndef Q_OS_ANDROID
  connect(qualityModeComboBox,QOverload<int>::of(&QComboBox::currentIndexChanged),this,&rxWidget::slotQualityModeChanged);
  connect(scunetDownloadButton,&QPushButton::clicked,this,&rxWidget::slotScunetDownload);
  connect(scunetCancelButton,&QPushButton::clicked,this,&rxWidget::slotScunetCancel);
#endif
  // Quality Enhance (exp): the button opens the dialog with the experimental options (it does not block the window: the choices work at once)
  connect(ui->qualityButton,&QPushButton::clicked,this,[this]()
  {
    qualityDlg->show();
    qualityDlg->raise();
    qualityDlg->activateWindow();
    checkScunetUpdate();
  });
  connect(ui->completeSpinBox,SIGNAL(valueChanged(int)),SLOT(slotGetParams()));
  connect(ui->defaultImageFormatComboBox,SIGNAL(currentIndexChanged(int)),SLOT(slotGetParams()));




  connect(ui->sstvModeComboBox,SIGNAL(currentIndexChanged(int)),SLOT(slotSyncSettingChanged()));
  connect(ui->sensitivityComboBox,SIGNAL(currentIndexChanged(int)),SLOT(slotSyncSettingChanged()));
  connect(ui->settingsTableWidget,SIGNAL(currentChanged(int)),this, SLOT(slotTransmissionMode(int)));
  connect(ui->eraseToolButton, SIGNAL(clicked()),SLOT(slotErase()));
  connect(ui->saveToolButton, SIGNAL(clicked()),SLOT(slotSave()));

  if(slowCPU)
    {
      ui->drmFACLabel->hide();
      ui->drmMSCLabel->hide();
      ui->drmMSCWidget->hide();
      ui->drmFACWidget->hide();
    }
  if(slowCPU || lowRes)
    {
      ui->rxNotificationList->hide();
      ui->whoPushButton->hide();
      //      ui->whoSpacer->hide();
    }
  setOnlineStatus(true, onlineStatusText);
  settingsReady=true;
}

void rxWidget::readSettings()
{
  QSettings qSettings;
  qSettings.beginGroup("RX");
  // The Qt Quick (phone) interface starts with the slant correction on (#190): the sound clock of a phone is not calibrated until
  // the user does it, and a picture that leans is then straightened without a visit to the settings. The desktop keeps it off.
  autoSlantAdjust=qSettings.value("autoSlantAdjust",uiMode::qml()).toBool();
  autoSave=qSettings.value("autoSave",true).toBool();
  autoCleanCopy=qSettings.value("autoCleanCopy",false).toBool();
  rxNoiseBlanker=qSettings.value("noiseBlanker",true).toBool();
  rxAvgPhase=qSettings.value("avgPhase",true).toBool();
  rxOfdmSmooth=qSettings.value("ofdmSmooth",true).toBool();
  rxPictureFilter=qBound(0,qSettings.value("pictureFilter",0).toInt(),2);
  sensitivity=qSettings.value("sensitivity",1).toInt();
  if(sensitivity<0 || sensitivity>=NUMBEROFSENSITIVITIES) sensitivity=1;   // an index into a table: a damaged settings file must not read past it (#221)
  sstvModeIndexRx=(esstvMode)qSettings.value("sstvModeIndexRx",0).toInt();
  defaultImageFormat=qSettings.value("defaultImageFormat","png").toString();
  if(ui->defaultImageFormatComboBox->findText(defaultImageFormat)<0) defaultImageFormat="png"; // saved format no longer offered
  minCompletion=qSettings.value("minCompletion",50).toInt();
  qSettings.endGroup();
#ifndef Q_OS_ANDROID
  {
    QSettings qs;
    noiseReduce::setQualityMode(qs.value("RX/qualityMode",0).toInt());   // Fast or High Quality (#236)
  }
#endif
  noiseReduce::setSteps(noiseReduce::stepsFromSettings());   // the steps of the denoise chain (the boxes under Denoise in the Quality Enhance dialog)
  setParams();

}

void rxWidget::writeSettings()
{
  QSettings qSettings;
  qSettings.beginGroup("RX");
  getParams();
  qSettings.setValue("autoSlantAdjust",autoSlantAdjust);
  qSettings.setValue("autoSave",autoSave);
  qSettings.setValue("autoCleanCopy",autoCleanCopy);
  qSettings.setValue("noiseBlanker",rxNoiseBlanker);
  qSettings.setValue("avgPhase",rxAvgPhase);
  qSettings.setValue("ofdmSmooth",rxOfdmSmooth);
  qSettings.setValue("pictureFilter",rxPictureFilter);
#ifndef Q_OS_ANDROID
  qSettings.setValue("qualityMode",noiseReduce::qualityMode());
#endif
  const nr::Steps st=noiseReduce::steps();
  qSettings.setValue("nrSmoothing",st.bilateral);
  qSettings.setValue("nrEdgeSharpen",st.correction);
  qSettings.setValue("nrLineFill",st.fill);
  qSettings.setValue("nrFlatClean",st.flatClean);
  qSettings.setValue("nrTintFix",st.neutral);
  qSettings.setValue("sensitivity",sensitivity);
  qSettings.setValue("sstvModeIndexRx",sstvModeIndexRx);
  qSettings.setValue("defaultImageFormat",defaultImageFormat);
  qSettings.setValue("minCompletion",minCompletion);
  qSettings.endGroup();
}

void rxWidget::getParams()
{
  int idx;
  getValue(autoSlantAdjust,ui->autoSlantAdjustCheckBox);
  getValue(autoSave,ui->autoSaveCheckBox);
  getValue(autoCleanCopy,autoCleanCopyCheckBox);
  getValue(rxNoiseBlanker,noiseBlankerCheckBox);
  getValue(rxAvgPhase,avgPhaseCheckBox);
  const bool smoothBefore=rxOfdmSmooth;
  getValue(rxOfdmSmooth,ofdmSmoothCheckBox);
  if(smoothBefore!=rxOfdmSmooth && txWidgetPtr) txWidgetPtr->refreshOfdmPreview();      // (the preview of JB31 and JB124 shows the reception, smoothed or not)
  getIndex(rxPictureFilter,pictureFilterComboBox);
#ifndef Q_OS_ANDROID
  noiseReduce::setQualityMode(qualityModeComboBox->currentIndex());
#endif
  nr::Steps st;
  getValue(st.bilateral,nrSmoothingCheckBox);
  getValue(st.correction,nrEdgeSharpenCheckBox);
  getValue(st.fill,nrLineFillCheckBox);
  getValue(st.flatClean,nrFlatCleanCheckBox);
  getValue(st.neutral,nrTintFixCheckBox);
  noiseReduce::setSteps(st);
  getIndex(sensitivity,ui->sensitivityComboBox);
  getIndex(idx,ui->sstvModeComboBox);
  esstvMode selected=(idx>=0 && idx<rxModeList.size()) ? rxModeList[idx] : NOTVALID;
  sstvModeIndexRx=(selected==NOTVALID) ? (esstvMode)0 : (esstvMode)((int)selected+1);
  getValue(defaultImageFormat,ui->defaultImageFormatComboBox);
  getValue(minCompletion,ui->completeSpinBox);
}

void rxWidget::setParams()
{
  setValue(autoSlantAdjust,ui->autoSlantAdjustCheckBox);
  setValue(autoSave,ui->autoSaveCheckBox);
  setValue(autoCleanCopy,autoCleanCopyCheckBox);
  setValue(rxNoiseBlanker,noiseBlankerCheckBox);
  setValue(rxAvgPhase,avgPhaseCheckBox);
  setValue(rxOfdmSmooth,ofdmSmoothCheckBox);
  setIndex(rxPictureFilter,pictureFilterComboBox);
#ifndef Q_OS_ANDROID
  setIndex(noiseReduce::qualityMode(),qualityModeComboBox);
#endif
  const nr::Steps st=noiseReduce::steps();
  setValue(st.bilateral,nrSmoothingCheckBox);
  setValue(st.correction,nrEdgeSharpenCheckBox);
  setValue(st.fill,nrLineFillCheckBox);
  setValue(st.flatClean,nrFlatCleanCheckBox);
  setValue(st.neutral,nrTintFixCheckBox);
  updateQualityEnabled();
  setIndex(sensitivity,ui->sensitivityComboBox);
  rebuildModeComboBox();
  setValue(defaultImageFormat,ui->defaultImageFormatComboBox);
  setValue(minCompletion,ui->completeSpinBox);
}

// Populates sstvModeComboBox ("Auto" always first) with every SSTV mode,
// rebuilds rxModeList (index -> esstvMode, index 0 == the "Auto" sentinel
// NOTVALID) in step, and re-selects whichever mode sstvModeIndexRx
// previously pointed to if it's still present (else falls back to
// "Auto") -- this guards against a stale index from an older settings
// file with a different NUMSSTVMODES. sstvModeIndexRx itself always
// stores the real esstvMode plus one (0 meaning "Auto"), never a raw
// combo-box row (see syncProcessor::init()'s own -1 conversion, which
// this preserves unchanged).
void rxWidget::rebuildModeComboBox()
{
  esstvMode currentReal=(sstvModeIndexRx==(esstvMode)0) ? NOTVALID : (esstvMode)((int)sstvModeIndexRx-1);
  ui->sstvModeComboBox->blockSignals(true);
  ui->sstvModeComboBox->clear();
  rxModeList.clear();
  ui->sstvModeComboBox->addItem("Auto");
  rxModeList.append(NOTVALID);
  for(int i=0;i<NUMSSTVMODES;i++)
    {
      esstvMode m=(esstvMode)i;
      ui->sstvModeComboBox->addItem(getSSTVModeNameLong(m));
      rxModeList.append(m);
    }
  int newIndex=(currentReal==NOTVALID) ? 0 : rxModeList.indexOf(currentReal);
  if(newIndex<0) newIndex=0; // stale index (e.g. old settings file) -> fall back to Auto
  ui->sstvModeComboBox->setCurrentIndex(newIndex);
  esstvMode nowSelected=rxModeList[newIndex];
  sstvModeIndexRx=(nowSelected==NOTVALID) ? (esstvMode)0 : (esstvMode)((int)nowSelected+1);
  ui->sstvModeComboBox->blockSignals(false);
}

bool rxWidget::setRxModeByName(const QString &name)
{
  esstvMode mode=NOTVALID;   // NOTVALID = Auto
  if(name.compare("auto",Qt::CaseInsensitive)!=0)
    {
      for(int i=0;i<NUMSSTVMODES;i++)
        {
          if(getSSTVModeNameShort((esstvMode)i).compare(name,Qt::CaseInsensitive)==0)
            {
              mode=(esstvMode)i;
              break;
            }
        }
      if(mode==NOTVALID) return false;
    }
  int idx=rxModeList.indexOf(mode);
  if(idx<0) return false;
  ui->sstvModeComboBox->blockSignals(true);
  ui->sstvModeComboBox->setCurrentIndex(idx);
  ui->sstvModeComboBox->blockSignals(false);
  sstvModeIndexRx=(mode==NOTVALID) ? (esstvMode)0 : (esstvMode)((int)mode+1);
  return true;
}

void rxWidget::setMinCompletion(int percent)
{
  // through the box, so a later getParams() (any change of the other RX settings) keeps the value; the box's
  // valueChanged() copies it into minCompletion
  ui->completeSpinBox->setMaximum(100);
  ui->completeSpinBox->setValue(percent);
}

void rxWidget::slotGetParams()
{
  getParams();
  scheduleSettingsSave();
}

/**
  The Quality Enhance (exp) dialog: Noise Blanker and Av. Phase (audio), Denoise, and under Denoise its five steps, which only
  work (are enabled) while Denoise is checked. The boxes are children of the receive widget (findChild finds them by object name).
*/
void rxWidget::buildQualityDialog()
{
  qualityDlg=new QDialog(this);
  qualityDlg->setObjectName("qualityDialog");
  qualityDlg->setWindowTitle(tr("Quality Enhance (experimental)"));
  qualityDlg->setMinimumWidth(340);   // wide enough for the whole title
  QVBoxLayout *lay=new QVBoxLayout(qualityDlg);
  auto add=[&](QCheckBox *&box,const char *name,const QString &text,const QString &tip,const QString &status,bool checked,bool step)
  {
    box=new QCheckBox(text,qualityDlg);
    box->setObjectName(name);
    box->setToolTip(tip);
    box->setStatusTip(status);
    box->setChecked(checked);
    if(step)
      {
        QHBoxLayout *row=new QHBoxLayout();
        row->setContentsMargins(24,0,0,0);   // under Denoise
        row->addWidget(box);
        lay->addLayout(row);
      }
    else lay->addWidget(box);
  };
  add(noiseBlankerCheckBox,"noiseBlankerCheckBox",tr("Noise Blanker (audio chain)"),tr("Cut bursts of static from the audio"),
      tr("Cut bursts of static (crackle, lightning) out of the audio before the receiver filters it"),true,false);
  {
    // the width of the filter the picture is read through (#235): Standard keeps today's behavior
    QHBoxLayout *row=new QHBoxLayout();
    QLabel *label=new QLabel(tr("Filter (audio chain)"),qualityDlg);
    pictureFilterComboBox=new QComboBox(qualityDlg);
    pictureFilterComboBox->setObjectName("pictureFilterComboBox");
    pictureFilterComboBox->addItems({tr("Standard"),tr("Sharp"),tr("Sharpest")});
    pictureFilterComboBox->setToolTip(tr("Width of the picture filter"));
    pictureFilterComboBox->setStatusTip(tr("Sharp and Sharpest read the picture through a wider filter: sharper edges on a clean signal, more noise on a weak one"));
    label->setBuddy(pictureFilterComboBox);
    row->addWidget(label);
    row->addWidget(pictureFilterComboBox,1);
    lay->addLayout(row);
  }
  add(avgPhaseCheckBox,"avgPhaseCheckBox",tr("Av. Phase (audio chain)"),tr("Average the tone over a few samples"),
      tr("Read the picture from the tone averaged over a few samples: cleaner on weak signals"),true,false);
  add(ofdmSmoothCheckBox,"ofdmSmoothCheckBox",tr("JB31/JB124 Smooth (audio chain)"),tr("Smooth the finished JB31 or JB124 picture"),
      tr("A JB31 or JB124 picture is smoothed when it is finished (no block shapes, a little softer); off: the plain estimate is kept"),true,false);
  add(autoCleanCopyCheckBox,"autoCleanCopyCheckBox",tr("Denoise (image chain)"),tr("Show and save a noise-reduced copy of every received picture"),
      tr("When a picture is complete, show the noise-reduced version here and save it next to the picture as name_clean (the picture itself is kept)"),false,false);
#ifndef Q_OS_ANDROID
  {
    // Fast or High Quality (#236): on the line of Denoise, to the right of its label, and only available while Denoise is checked.
    // High Quality is the SCUNet module, a download
    lay->removeWidget(autoCleanCopyCheckBox);
    QHBoxLayout *row=new QHBoxLayout();
    qualityModeComboBox=new QComboBox(qualityDlg);
    qualityModeComboBox->setObjectName("qualityModeComboBox");
    qualityModeComboBox->addItems({tr("Fast"),tr("High Quality")});
    qualityModeComboBox->setToolTip(tr("Fast chain or SCUNet (download)"));
    qualityModeComboBox->setStatusTip(tr("High Quality denoises with SCUNet, a separate download: slower, and usually cleaner on weak signals"));
    row->addWidget(autoCleanCopyCheckBox);
    row->addWidget(qualityModeComboBox);
    row->addStretch(1);
    lay->addLayout(row);
    scunetWidget=new QWidget(qualityDlg);
    scunetWidget->setObjectName("scunetWidget");
    QVBoxLayout *col=new QVBoxLayout(scunetWidget);
    col->setContentsMargins(24,0,0,0);
    scunetStatusLabel=new QLabel(scunetWidget);
    scunetStatusLabel->setObjectName("scunetStatusLabel");
    scunetStatusLabel->setWordWrap(true);
    col->addWidget(scunetStatusLabel);
    QHBoxLayout *dl=new QHBoxLayout();
    scunetDownloadButton=new QPushButton(tr("Download"),scunetWidget);
    scunetDownloadButton->setObjectName("scunetDownloadButton");
    scunetDownloadButton->setToolTip(tr("Download the SCUNet module"));
    scunetProgressBar=new QProgressBar(scunetWidget);
    scunetProgressBar->setObjectName("scunetProgressBar");
    scunetProgressBar->setRange(0,100);
    scunetCancelButton=new QPushButton(tr("Cancel"),scunetWidget);
    scunetCancelButton->setObjectName("scunetCancelButton");
    dl->addWidget(scunetDownloadButton);
    dl->addWidget(scunetProgressBar,1);
    dl->addWidget(scunetCancelButton);
    col->addLayout(dl);
    lay->addWidget(scunetWidget);
  }
#endif
  add(nrSmoothingCheckBox,"nrSmoothingCheckBox",tr("Smoothing"),tr("Smooth the blotches the network leaves"),
      tr("Denoise: a bilateral filter smooths the blotches the first network leaves in flat areas"),false,true);
  add(nrEdgeSharpenCheckBox,"nrEdgeSharpenCheckBox",tr("Edge Sharpen"),tr("Sharpen edges and text"),
      tr("Denoise: a second network sharpens real edges and text"),true,true);
  add(nrLineFillCheckBox,"nrLineFillCheckBox",tr("Line Fill"),tr("Fill lines the receiver did not trust"),
      tr("Denoise: fill faded rows and thin lines the receiver did not trust from the rows around them (needs the confidence map)"),true,true);
  add(nrFlatCleanCheckBox,"nrFlatCleanCheckBox",tr("Flat Clean"),tr("Smooth specks in faded flat areas"),
      tr("Denoise: smooth the specks left in flat areas where the signal faded (needs the confidence map)"),true,true);
  add(nrTintFixCheckBox,"nrTintFixCheckBox",tr("Tint Fix"),tr("Take a pink tint out of white"),
      tr("Denoise: take out the faint pink tint the network can give white areas"),true,true);
  QDialogButtonBox *buttons=new QDialogButtonBox(QDialogButtonBox::Close,qualityDlg);
  connect(buttons,&QDialogButtonBox::rejected,qualityDlg,&QDialog::hide);
  lay->addWidget(buttons);
  connect(autoCleanCopyCheckBox,&QCheckBox::toggled,this,&rxWidget::updateQualityEnabled);
  connect(pictureFilterComboBox,QOverload<int>::of(&QComboBox::currentIndexChanged),this,&rxWidget::updateQualityEnabled);
  updateQualityEnabled();
}

//! the five steps of Denoise only work while Denoise is checked; Av. Phase only while the filter is Standard
void rxWidget::updateQualityEnabled()
{
  const bool on=autoCleanCopyCheckBox->isChecked();
  for(QCheckBox *cb:{nrSmoothingCheckBox,nrEdgeSharpenCheckBox,nrLineFillCheckBox,nrFlatCleanCheckBox,nrTintFixCheckBox})
    cb->setEnabled(on);
#ifndef Q_OS_ANDROID
  qualityModeComboBox->setEnabled(on);     // Fast / High Quality belongs to Denoise (#236); it keeps its choice while Denoise is off
#endif
  avgPhaseCheckBox->setEnabled(pictureFilterComboBox->currentIndex()==0);   // Sharp and Sharpest read the picture without Av. Phase (#235); it keeps its choice
#ifndef Q_OS_ANDROID
  // High Quality (#236): while the SCUNet module is installed it replaces the whole image chain, so the steps of the chain are hidden;
  // without the module the fast chain still runs and the steps stay. The row under the choice offers the download.
  const bool high=qualityModeComboBox->currentIndex()==1;
  const bool installed=scunetModule::isInstalled();
  const bool downloading=scunetDownloader && scunetDownloader->running();
  scunetWidget->setVisible(high);
  const bool update=installed && !scunetLatest.isEmpty() && scunetModule::isNewerVersion(scunetLatest,scunetModule::installedVersion());
  scunetDownloadButton->setText(update?tr("Update"):tr("Download"));
  scunetDownloadButton->setToolTip(update?tr("Install the newer SCUNet module"):tr("Download the SCUNet module"));
  scunetDownloadButton->setVisible((!installed || update) && !downloading);
  scunetProgressBar->setVisible(downloading);
  scunetCancelButton->setVisible(downloading);
  if(downloading) scunetStatusLabel->setText(tr("Downloading the SCUNet module..."));
  else if(update) scunetStatusLabel->setText(tr("SCUNet module installed (version %1); version %2 is available").arg(scunetModule::installedVersion(),scunetLatest));
  else if(installed) scunetStatusLabel->setText(tr("SCUNet module installed (version %1)").arg(scunetModule::installedVersion()));
  else if(scunetCanceled) scunetStatusLabel->setText(tr("Download canceled"));
  else if(!scunetMessage.isEmpty()) scunetStatusLabel->setText(tr("Download failed: %1").arg(scunetMessage));
  else scunetStatusLabel->setText(tr("The SCUNet module is not installed"));
  const bool steps=!(high && installed);
  for(QCheckBox *cb:{nrSmoothingCheckBox,nrEdgeSharpenCheckBox,nrLineFillCheckBox,nrFlatCleanCheckBox,nrTintFixCheckBox})
    cb->setVisible(steps);
  if(qualityDlg->isVisible()) qualityDlg->adjustSize();
#endif
}

//! Fast / High Quality changed: saved, and a picture shown denoised is made again with the new quality
void rxWidget::slotQualityModeChanged()
{
#ifndef Q_OS_ANDROID
  updateQualityEnabled();
  if(qualityDlg->isVisible()) checkScunetUpdate();     // High Quality chosen with the dialog open
  if(!settingsReady) return;
  slotDenoiseStepChanged();
#endif
}

//! The dialog was opened: when High Quality is chosen and the module is installed, ask the repository whether a newer module exists (the manifest
//! only, once per run; no answer = nothing shown). A newer one turns the Download button into Update.
void rxWidget::checkScunetUpdate()
{
#ifndef Q_OS_ANDROID
  if(scunetChecked || qualityModeComboBox->currentIndex()!=1 || !scunetModule::isInstalled()) return;
  if(scunetDownloader && scunetDownloader->running()) return;
  if(!scunetCheck)
    {
      scunetCheck=new scunetModule::VersionCheck(this);
      connect(scunetCheck,&scunetModule::VersionCheck::finished,this,[this](bool ok,const QString &latest)
      {
        if(!ok) return;                      // no answer: ask again the next time the dialog opens
        scunetChecked=true;
        scunetLatest=latest;
        updateQualityEnabled();
      });
    }
  if(!scunetCheck->running()) scunetCheck->start();
#endif
}

void rxWidget::slotScunetDownload()
{
#ifndef Q_OS_ANDROID
  if(!scunetDownloader)
    {
      scunetDownloader=new scunetModule::Downloader(this);
      connect(scunetDownloader,&scunetModule::Downloader::progress,this,[this](qint64 done,qint64 total)
      {
        scunetProgressBar->setValue(total>0?(int)(done*100/total):0);
      });
      connect(scunetDownloader,&scunetModule::Downloader::finished,this,[this](bool ok,const QString &error)
      {
        scunetMessage=ok?QString():error;
        scunetCanceled=!ok && scunetAborted;
        updateQualityEnabled();
        if(ok && qualityModeComboBox->currentIndex()==1) slotDenoiseStepChanged();   // High Quality is on now: a picture shown denoised is made again
      });
    }
  if(scunetDownloader->running()) return;
  scunetMessage.clear();
  scunetCanceled=scunetAborted=false;
  scunetProgressBar->setValue(0);
  scunetDownloader->start();
  updateQualityEnabled();
#endif
}

void rxWidget::slotScunetCancel()
{
#ifndef Q_OS_ANDROID
  scunetAborted=true;
  if(scunetDownloader) scunetDownloader->abort();
#endif
}

/**
  One of the boxes under Denoise in the Quality Enhance (exp) dialog (Smoothing, Edge Sharpen, Line Fill, Flat Clean, Tint Fix): the chain uses the new steps
  from now on, and a picture shown denoised is denoised again at once, on the Receive tab (from the picture as received; its _clean copy is saved
  again) and in any viewer window with its Denoise box checked. The audio boxes (Noise Blanker, Av. Phase) only act on what is received next.
*/
void rxWidget::slotDenoiseStepChanged()
{
  getParams();
  scheduleSettingsSave();
  if(getImageViewerPtr()) getImageViewerPtr()->redenoise();
#ifndef Q_OS_ANDROID
  extViewer::stepsChangedAll();
#endif
}

void rxWidget::scheduleSettingsSave()
{
  if(settingsReady) settingsSaveTimer.start();
}

void rxWidget::slotSaveSettings()
{
  if(fileDecoderPtr && fileDecoderPtr->isBatch()) return;   // a headless run never writes the settings
  writeSettings();
}


void rxWidget::slotStart()
{
  getParams();
  dispatcherPtr->startRX();
}

void rxWidget::slotStop()
{
  getParams();
  dispatcherPtr->idleAll();
}

void rxWidget::slotStartStop()
{
  if(rxFunctionsPtr->isIdle()) slotStart();
  else slotStop();
  updateStartStopButton();   // from the state the receiver really has: the start fails without a working capture device
}

void rxWidget::updateStartStopButton()
{
  startStopButtonLook(ui->startStopToolButton,!rxFunctionsPtr->isIdle(),"Start receiver","Stop receiver");
}

void rxWidget::slotDecodeFile()
{
  fileDecoderPtr->chooseAndDecode(this);
}

void rxWidget::slotSyncSettingChanged()
{
  getParams();
  scheduleSettingsSave();
  // the sync processors cache the mode filter and sensitivity (minMatchedLines) at init, so re-init a running receiver
  if(!rxFunctionsPtr->isIdle()) rxFunctionsPtr->restartRX();
}

void rxWidget::slotResync()
{
  rxFunctionsPtr->restartRX();
}

void rxWidget::setModeLock(int busy)
{
  int i;
  for(i=0;i<TRXNOMODE;i++)
    {
      ui->settingsTableWidget->setTabEnabled(i,(busy<0)||(i==busy));
    }
}

void rxWidget::setFixFileEnabled(bool enable)
{
  ui->fixFilePushButton->setEnabled(enable);
}

void rxWidget::syncModeTab(int m)
{
  ui->settingsTableWidget->blockSignals(true);
  ui->settingsTableWidget->setCurrentIndex(m);
  ui->settingsTableWidget->blockSignals(false);
}

void rxWidget::slotTransmissionMode(int rxtxMode)
{
  emit modeSwitch(rxtxMode);
}


void rxWidget::changeTransmissionMode(int rxtxMode)
{
  transmissionModeIndex=(etransmissionMode)rxtxMode;
  dispatcherPtr->idleAll();
  setSettingsTab();
  switch(transmissionModeIndex)
    {
    case TRXSSTV:
      mainWindowPtr->setSSTVDRMPushButton(false);
      ui->resyncToolButton->setEnabled(true);
      break;
    case TRXDRM:
      mainWindowPtr->setSSTVDRMPushButton(true);
      ui->resyncToolButton->setEnabled(false);
      break;
    default:
      break;
    }
  dispatcherPtr->startRX();
}

void rxWidget::slotLogCall()
{
  QString call;
  call=ui->callLineEdit->text().toUpper();
  dispatcherPtr->logSSTV(call,false);
}

void rxWidget::slotNewCall(QString call)
{
  ui->callLineEdit->setText(call);
  dispatcherPtr->logSSTV(call,true);
}

// the call sign of a Mic-E burst (#84) goes in the Call box unless the FSK ID has put one there; it is not logged by itself (the burst
// comes after the time in which a logged call is matched to the picture), LOG QSO does that
void rxWidget::slotMicECall(QString call)
{
  if(ui->callLineEdit->text().isEmpty()) ui->callLineEdit->setText(call);
}

void rxWidget::slotResetCall()
{
  ui->callLineEdit->clear();
}

void rxWidget::slotErase()
{
  rxFunctionsPtr->eraseImage();
  imageViewerPtr->createImage(QSize(320,256),imageBackGroundColor,imageStretch);
}


void rxWidget::slotSave()
{
  QDateTime dt(QDateTime::currentDateTime().toUTC()); //this is compatible with QT 4.6
  QString path;
  QString info;
  dirDialog d(this);
  if(transmissionModeIndex==TRXSSTV)
    {
      path=rxSSTVImagesPath;

    }
  else
    {
      QMessageBox::information(this,"Saving image","Not available in DRM mode");
      return;
    }

  info="";
  QString fileName=d.saveFileName(path,"*","png");
  if (fileName.isNull()) return ;
  getImageViewerPtr()->save(fileName,defaultImageFormat,true,false);
  if(QFileInfo::exists(fileName)) getImageViewerPtr()->setFilename(fileName);
  dispatcherPtr->saveImage(fileName,info);
}

void rxWidget::setOnlineStatus(bool online, QString info)
{
  QString fn;

  if(!online) dispatcherPtr->showOffLine();

  if(ff.isBusy())
    {
      return;
    }

  fn=myCallsign+"_"+info;
  //  ftpFunctions ff;
  // we can use onlineStatusInt directly because this function is only used from the main thread

  if(hybridFtpRemoteHost.isEmpty()) return;

  if(online && onlineStatusEnabled && transmissionModeIndex==TRXDRM)
    {
      ff.setupFtp("OnlineStatus",hybridFtpRemoteHost,hybridFtpPort,hybridFtpLogin, hybridFtpPassword,hybridFtpRemoteDirectory+"/"+onlineStatusDir);
      ff.uploadData(QByteArray("Dummy\r\n"),fn,false,true);
    }
  else if(!online && transmissionModeIndex==TRXDRM)
    {
      displayMBoxEvent *stmb;
      stmb= new displayMBoxEvent("Hybrid Server","Cleaning up files on server");
      QApplication::postEvent( dispatcherPtr, stmb );  // Qt will delete it when done
      ff.setupFtp("OnlineStatus",hybridFtpRemoteHost,hybridFtpPort,hybridFtpLogin, hybridFtpPassword,hybridFtpRemoteDirectory);


      if(!onlineStatusDir.isEmpty()&& onlineStatusEnabled)
        {
          ff.changePath(onlineStatusDir,true);
          ff.mremove("*"+myCallsign+"_*", true,false);
          ff.changePath("..",true);
        }
      if(!hybridFtpHybridFilesDirectory.isEmpty())
        {
          ff.changePath(hybridFtpHybridFilesDirectory,true);
          ff.mremove("*"+myCallsign+"-*", true,false);
          ff.changePath("..",true);
         }
       if(!hybridNotifyDir.isEmpty())
         {
          ff.changePath(hybridNotifyDir,true);
          ff.mremove("*"+myCallsign+"-*", true,true);
         }
    }
}



void rxWidget::slotWho()
{
  // get a list of online callsigns
  if(!ff.isBusy() && !onlineStatusDir.isEmpty())
    {
      ff.setupFtp("WhoResult",hybridFtpRemoteHost,hybridFtpPort,hybridFtpLogin, hybridFtpPassword,hybridFtpRemoteDirectory+"/"+onlineStatusDir);
      ff.listFiles("*", true);
    }
  //slotWhoResult is called when we have the info
}

void rxWidget::slotWhoResult(bool err )
{
  int i;
  QString info;
  QDateTime lastModif;
  QDateTime now = QDateTime::currentDateTime();
  QList <QUrlInfo> users;

  if(err) return;

  users=ff.getListing();

  for(i=0;i<users.count();i++)
    {
      lastModif=users.at(i).lastModified();
      if(lastModif.secsTo(now)<=3600)
        {
          info += users.at(i).name()+"\n";
        }
    }
  ui->rxNotificationList->setPlainText(info);
}

void rxWidget::setSettingsTab()
{

  int i;
  if((transmissionModeIndex>=0)&&(transmissionModeIndex<TRXNOMODE))
    {
      for(i=0;i<TRXNOMODE;i++)
        {
          if(i!=transmissionModeIndex) ui->settingsTableWidget->widget(i)->setEnabled(false);
        }
      ui->settingsTableWidget->widget(transmissionModeIndex)->setEnabled(true);
      ui->settingsTableWidget->setCurrentIndex(transmissionModeIndex);
    }
  ui->vuWidget->setMaximum(100);
  ui->vuWidget->setMinimum(0);
  ui->vuWidget->setValue(-15);
  if(transmissionModeIndex==TRXDRM)
    {
      ui->syncWidget->setColors(QColor(0,90,0),QColor(0,190,0),Qt::green);
      ui->syncWidget->setMaximum(25.);
      ui->syncWidget->setMinimum(5.);
      ui->syncWidget->setValue(0.);
      ui->vuWidget->setColors(QColor(255,50,0),Qt::green,Qt::red);
      mainWindowPtr->spectrumFramePtr->displaySettings(true);
    }
  else
    {
      ui->syncWidget->setColors(Qt::red,QColor(255,165,0),Qt::green);
      ui->syncWidget->setMaximum(10.);
      ui->syncWidget->setMinimum(0.);
      ui->syncWidget->setValue(0.);
      ui->vuWidget->setColors(QColor(255,50,0),Qt::green,Qt::red);
      mainWindowPtr->spectrumFramePtr->displaySettings(false);
    }
}

void rxWidget::startRX(bool st)
{
  if(st)
    {
      getParams();
      dispatcherPtr->startRX();
      addToLog("starting rxfunction run",LOGRXMAIN);
    }
  else
    {
      dispatcherPtr->idleAll();
    }
}

bool rxWidget::rxBusy()
{
  return rxFunctionsPtr->rxBusy();
}

void rxWidget::setSSTVStatusText(QString txt)
{
  ui->sstvStatusLineEdit->setText(txt);
}


vuMeter *rxWidget::vMeterPtr()
{
  return ui->vuWidget;
}

vuMeter *rxWidget::sMeterPtr()
{
  return ui->syncWidget;
}

