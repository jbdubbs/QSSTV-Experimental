#ifndef RXWIDGET_H
#define RXWIDGET_H
#include "ftpfunctions.h"
#include <QWidget>
#include <QFrame>
#include <QVector>
#include <QTimer>
#include "spectrumwidget.h"
#include "sstvparam.h"
#include "ui_rxwidget.h"


class rxFunctions;
class QProgressBar;
namespace scunetModule {class Downloader; class VersionCheck;}
class imageViewer;
class spectrumWidget;
class vuMeter;
class QDialog;
class QCheckBox;


namespace Ui {
class rxWidget;
}

class rxWidget : public QWidget
{
  Q_OBJECT
  
public:


  explicit rxWidget(QWidget *parent = 0);
  ~rxWidget();
  void readSettings();
  void writeSettings();
  //! select the RX mode by short name ("PD120", "JB60" ...) or "auto"; false if there is no such mode
  bool setRxModeByName(const QString &name);
  //! command line --min-complete: "Save if Complete (%)" for this run (0 to 100; the window's own box stops at 99)
  void setMinCompletion(int percent);
  void startRX(bool st);
  rxFunctions *functionsPtr() {return rxFunctionsPtr;}
  imageViewer *getImageViewerPtr(){ return imageViewerPtr;}
  //  spectrumWidget *fftDisplayPtr() ;
  vuMeter *vMeterPtr();
  vuMeter *sMeterPtr();
  drmConstellationFrame *mscWdg() {return ui->drmMSCWidget;}
  drmConstellationFrame *facWdg() {return ui->drmFACWidget;}
  void setDRMStatusText(QString txt)
  {
    ui->drmStatusLineEdit->clear();
    ui->drmStatusLineEdit->appendPlainText(txt);
  }
  //! a Mic-E burst heard after a DRM transmission, a line for each part; empty hides it
  void setDRMMicEText(const QString &txt)
  {
    ui->drmMicELabel->setText(txt);
    ui->drmMicELabel->setVisible(!txt.isEmpty());
  }
  void setOnlineStatus(bool online, QString info="");
  drmStatusFrame *statusWdg() {return ui->drmStatusWidget;}
  //  int getFilterIndex();
  void init();
  void setSSTVStatusText(QString txt);
  void setSettingsTab();
  void changeTransmissionMode(int rxtxMode);
  bool rxBusy();
  //! only the tab of mode "busy" stays selectable (-1: all tabs)
  void setModeLock(int busy);
  //! put the tab bar back on mode m without triggering a mode change
  void syncModeTab(int m);
  void setFixFileEnabled(bool enable);
  //! same as the Clear toolbar button
  void clearImage() {slotErase();}
private slots:
  void slotStart();
  void slotStop();
  void slotStartStop();            //!< the Play/Stop button: Stop while the receiver runs, else Start
  void updateStartStopButton();    //!< green Start or red Stop, from the state of the receiver (#200)
  void slotResync();
  void slotSyncSettingChanged();
  void slotDecodeFile();
  void slotGetParams();
  void slotQualityModeChanged();   //!< Fast / High Quality (#236): the mode is saved and a picture shown denoised is made again
  void slotScunetDownload();       //!< the Download button of the SCUNet module
  void slotScunetCancel();
  void slotDenoiseStepChanged();   //!< a box under Denoise in the Quality Enhance dialog: the chain runs again on a denoised picture shown
  void slotTransmissionMode(int rxtxMode);
  void slotNewCall(QString);
  void slotResetCall();
  void slotMicECall(QString call);
  void slotLogCall();
  void slotErase();
  void slotSave();
  void slotWho();
  void slotWhoResult(bool err);
  void slotSaveSettings();

signals:
  void modeSwitch(int);
  void fixFileRequested();


private:
  Ui::rxWidget *ui;
  rxFunctions *rxFunctionsPtr;
  imageViewer *imageViewerPtr;
  void getParams();
  void setParams();
  void buildQualityDialog();       //!< the Quality Enhance (exp) dialog and its boxes
  void updateQualityEnabled();     //!< the steps under Denoise follow the Denoise box
  QDialog *qualityDlg=nullptr;
  QCheckBox *noiseBlankerCheckBox=nullptr,*avgPhaseCheckBox=nullptr,*autoCleanCopyCheckBox=nullptr,*ofdmSmoothCheckBox=nullptr;
  // High Quality (#236, desktop): the downloadable SCUNet module
  QComboBox *qualityModeComboBox=nullptr;                       //!< Fast / High Quality
  QWidget *scunetWidget=nullptr;                                //!< the module status row, shown in High Quality
  QLabel *scunetStatusLabel=nullptr;
  QPushButton *scunetDownloadButton=nullptr,*scunetCancelButton=nullptr;
  QProgressBar *scunetProgressBar=nullptr;
  scunetModule::Downloader *scunetDownloader=nullptr;
  bool scunetAborted=false,scunetCanceled=false;                //!< Cancel was pressed
  QString scunetMessage;                                        //!< the reason the last download failed
  scunetModule::VersionCheck *scunetCheck=nullptr;              //!< asks the repository for the latest module version (once per run, when the dialog opens)
  bool scunetChecked=false;                                     //!< the latest version is known
  QString scunetLatest;                                         //!< the latest version, when it is newer than the installed one
  void checkScunetUpdate();                                     //!< start the question, when High Quality is on and the module installed
  QComboBox *pictureFilterComboBox=nullptr;   //!< Standard / Sharp / Sharpest (rxPictureFilter, #235)
  QCheckBox *nrSmoothingCheckBox=nullptr,*nrEdgeSharpenCheckBox=nullptr,*nrLineFillCheckBox=nullptr,*nrFlatCleanCheckBox=nullptr,*nrTintFixCheckBox=nullptr;
  //! a choice on the tab changed: it is written a moment later, so it survives a shutdown, kill or crash as well as a quit
  void scheduleSettingsSave();
  QTimer settingsSaveTimer;      // single shot: writes the settings a moment after the last change
  QTimer startStopTimer;         // 250 ms: puts the Play/Stop button in step with the receiver
  bool settingsReady=false;      // init() is done: control changes before that are the program setting up, not the user
  // Repopulates sstvModeComboBox ("Auto" always first) with every mode,
  // rebuilds rxModeList in step, and re-selects whichever mode
  // sstvModeIndexRx previously pointed to if it's still present (else
  // falls back to "Auto").
  void rebuildModeComboBox();
  ftpFunctions ff;
  bool doRemove;
  // Index -> esstvMode map for sstvModeComboBox; index 0 is always the
  // "Auto" sentinel (NOTVALID). See rebuildModeComboBox()'s comment for
  // why a direct index<->enum conversion isn't used.
  QVector<esstvMode> rxModeList;
};
#endif // RXWIDGET_H
