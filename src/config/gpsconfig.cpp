#include "gpsconfig.h"
#include "ui_gpsconfig.h"
#include "appglobal.h"
#include "gpsreader.h"
#include "mice.h"
#include "configdialog.h"
#include "operatorconfig.h"
#include "mainwindow.h"
#include "nmeaparser.h"
#include "placelookup.h"
#include "rigcontrol.h"
#include "serialports.h"
#include "kissserver.h"
#include "agwserver.h"
#include "kissserial.h"
#include "filedecoder.h"

#include <QMessageBox>

bool    gpsEnabled;
QString gpsPort;
int     gpsBaud;
bool    gpsPlaceLookup;
int     gpsCoordFormat;
bool    miceEnabled;
int     miceSsid;
int     miceBaud;
int     miceMessage;
QString miceSymbolChars;
QString micePath;
bool    aprsKissEnabled;
int     aprsKissPort;
bool    aprsAgwEnabled;
int     aprsAgwPort;
bool    aprsKissSerialEnabled;
QString aprsKissSerialPort;
int     aprsKissSerialBaud;

gpsConfig::gpsConfig(QWidget *parent) : baseConfig(parent), ui(new Ui::gpsConfig)
{
  ui->setupUi(this);
  connect(ui->rescanToolButton,SIGNAL(clicked()),SLOT(slotRescanPorts()));
  connect(ui->enableCheckBox,SIGNAL(clicked()),SLOT(slotCheckPort()));
  connect(ui->portComboBox,SIGNAL(activated(int)),SLOT(slotCheckPort()));   // a port chosen or typed after the box was ticked
  if(ui->portComboBox->lineEdit()!=nullptr) connect(ui->portComboBox->lineEdit(),SIGNAL(editingFinished()),SLOT(slotCheckPort()));
  connect(ui->testPushButton,SIGNAL(clicked()),SLOT(slotTest()));
  for(int i=0;i<miceSymbolCount;i++)
    {
      ui->miceSymbolComboBox->addItem(QString("%1  (%2%3)").arg(tr(miceSymbols[i].name)).arg(QLatin1Char(miceSymbols[i].table)).arg(QLatin1Char(miceSymbols[i].code)));
    }
  ui->miceSymbolComboBox->addItem(tr("Other (type the characters)"));   // after the presets: index miceSymbolCount
  connect(ui->miceSymbolComboBox,SIGNAL(activated(int)),SLOT(slotSymbolPicked(int)));
  connect(ui->miceSymbolLineEdit,SIGNAL(editingFinished()),SLOT(slotSymbolTyped()));
  connect(ui->micePathLineEdit,SIGNAL(editingFinished()),SLOT(slotCheckMicePath()));
  connect(&kissServer::instance(),&kissServer::statusChanged,this,&gpsConfig::slotKissStatus);
  connect(&agwServer::instance(),&agwServer::statusChanged,this,&gpsConfig::slotKissStatus);
  connect(&kissSerial::instance(),&kissSerial::statusChanged,this,&gpsConfig::slotKissStatus);
  connect(ui->kissSerialCheckBox,SIGNAL(clicked()),SLOT(slotCheckKissSerial()));
  // the outputs for APRS programs act as soon as the page says so (a check box at once, a port or baud rate when it is left alone for a moment), so
  // that the status lines tell right away whether it works. The serial check above comes first: a port that is in use elsewhere unticks the box.
  applyTimer.setSingleShot(true);
  applyTimer.setInterval(500);
  connect(&applyTimer,&QTimer::timeout,this,&gpsConfig::slotApplyOutputs);
  connect(ui->kissCheckBox,SIGNAL(clicked()),SLOT(slotApplyOutputs()));
  connect(ui->agwCheckBox,SIGNAL(clicked()),SLOT(slotApplyOutputs()));
  connect(ui->kissSerialCheckBox,SIGNAL(clicked()),SLOT(slotApplyOutputs()));
  connect(ui->kissPortSpinBox,SIGNAL(valueChanged(int)),SLOT(slotApplySoon()));
  connect(ui->agwPortSpinBox,SIGNAL(valueChanged(int)),SLOT(slotApplySoon()));
  connect(ui->kissSerialPortComboBox,SIGNAL(activated(int)),SLOT(slotApplySoon()));
  if(ui->kissSerialPortComboBox->lineEdit()!=nullptr) connect(ui->kissSerialPortComboBox->lineEdit(),SIGNAL(editingFinished()),SLOT(slotApplySoon()));
  connect(ui->kissSerialBaudComboBox,SIGNAL(activated(int)),SLOT(slotApplySoon()));
  connect(ui->kissSerialPortComboBox,SIGNAL(activated(int)),SLOT(slotCheckKissSerial()));
  if(ui->kissSerialPortComboBox->lineEdit()!=nullptr) connect(ui->kissSerialPortComboBox->lineEdit(),SIGNAL(editingFinished()),SLOT(slotCheckKissSerial()));
  ui->kissSerialBaudComboBox->setCurrentText("9600");
  connect(ui->miceGroupBox,SIGNAL(toggled(bool)),SLOT(slotMiceToggled(bool)));
  if(gpsReaderPtr!=nullptr && gpsReaderPtr->usesLocationService())
    {
      // the phone's own position: there is no port to choose and no baud rate
      for(QWidget *w:{static_cast<QWidget *>(ui->portLabel),static_cast<QWidget *>(ui->portComboBox),static_cast<QWidget *>(ui->rescanToolButton),
                      static_cast<QWidget *>(ui->baudLabel),static_cast<QWidget *>(ui->baudComboBox)})
        w->hide();
      ui->infoLabel->setText(tr("Reads the position of the station from the phone's own location service (the system asks once "
                                "whether the program may use it). The position goes into the Lat and Long fields of the Transmit "
                                "tab and into the %a and %b template macros. The city and state (%g) can be looked up from it."));
    }
  slotRescanPorts();
}

gpsConfig::~gpsConfig()
{
  delete ui;
}

void gpsConfig::readSettings()
{
  QSettings qSettings;
#ifdef Q_OS_WIN
  const QString defaultPort("COM1");
#else
  const QString defaultPort("/dev/ttyUSB0");
#endif
  qSettings.beginGroup("GPS");
  gpsEnabled=qSettings.value("enabled",false).toBool();
  gpsPort=qSettings.value("port",defaultPort).toString();
  gpsBaud=qSettings.value("baud",4800).toInt();
  qSettings.remove("beaconRefresh");   // the beacon option is gone: the GPS button on the Transmit tab decides (#148)
  gpsPlaceLookup=qSettings.value("placeLookup",false).toBool();   // off: the position leaves the computer
  gpsCoordFormat=qSettings.value("coordinateFormat",COORDDECIMAL).toInt();
  if(gpsCoordFormat!=COORDDEGMIN) gpsCoordFormat=COORDDECIMAL;
  miceEnabled=qSettings.value("miceEnabled",false).toBool();
  miceBaud=qSettings.value("miceBaud",1200).toInt();
  if(miceBaud!=300) miceBaud=1200;
  miceSsid=qSettings.value("miceSsid",1).toInt();
  if(miceSsid<0 || miceSsid>15) miceSsid=1;
  miceMessage=qSettings.value("miceMessage",int(MICE_INSERVICE)).toInt();
  if(miceMessage<MICE_OFFDUTY || miceMessage>MICE_PRIORITY) miceMessage=MICE_INSERVICE;   // Emergency is never offered
  // #242: the burst has no default path (nobody hears it on a SSTV channel) and the symbol is two characters. Once, the old default
  // path is dropped and the old symbol index becomes its characters.
  if(!qSettings.value("miceDefaultsV2",false).toBool())
    {
      if(qSettings.value("micePath").toString()=="WIDE1-1,WIDE2-1") qSettings.setValue("micePath",QString());
      if(qSettings.contains("miceSymbol"))
        {
          if(!qSettings.contains("miceSymbolChars")) qSettings.setValue("miceSymbolChars",miceLegacySymbolChars(qSettings.value("miceSymbol").toInt()));
          qSettings.remove("miceSymbol");
        }
      qSettings.setValue("miceDefaultsV2",true);
    }
  miceSymbolChars=qSettings.value("miceSymbolChars",QString(MICE_DEFAULT_SYMBOL)).toString();
  if(miceSymbolChars.size()!=2 || !miceSymbolValid(miceSymbolChars.at(0).toLatin1(),miceSymbolChars.at(1).toLatin1())) miceSymbolChars=MICE_DEFAULT_SYMBOL;
  micePath=qSettings.value("micePath",QString()).toString();
  aprsKissEnabled=qSettings.value("aprsKissEnabled",false).toBool();
  aprsKissPort=qSettings.value("aprsKissPort",KISS_DEFAULT_PORT).toInt();
  if(aprsKissPort<1024 || aprsKissPort>65535) aprsKissPort=KISS_DEFAULT_PORT;
  aprsAgwEnabled=qSettings.value("aprsAgwEnabled",false).toBool();
  aprsAgwPort=qSettings.value("aprsAgwPort",AGW_DEFAULT_PORT).toInt();
  if(aprsAgwPort<1024 || aprsAgwPort>65535) aprsAgwPort=AGW_DEFAULT_PORT;
  aprsKissSerialEnabled=qSettings.value("aprsKissSerialEnabled",false).toBool();
  aprsKissSerialPort=qSettings.value("aprsKissSerialPort",QString()).toString();
  aprsKissSerialBaud=qSettings.value("aprsKissSerialBaud",9600).toInt();
  if(ui->kissSerialBaudComboBox->findText(QString::number(aprsKissSerialBaud))<0) aprsKissSerialBaud=9600;
  qSettings.endGroup();
  setParams();
}

void gpsConfig::writeSettings()
{
  QSettings qSettings;
  getParams();
  if(gpsEnabled)
    {
      // the CAT / PTT page has been written just before this one, so its ports are the new ones
      const QString conflict=portConflict(gpsPort);
      if(!conflict.isEmpty())
        {
          if(mainWindowPtr!=nullptr && mainWindowPtr->isQuitting())
            {
              // the settings are written for the last time: nobody can answer a message box now, and while one is open the program does not end
              addToLog(conflict+": the GPS has been disabled",LOGPARAM);
            }
          else
            {
              // the Configuration dialog has been closed by now: the box belongs to the main window, where it can be seen
              QWidget *owner=isVisible()? static_cast<QWidget *>(this):static_cast<QWidget *>(mainWindowPtr);
              QMessageBox::critical(owner,"Configuration error",conflict+"\nThe GPS has been disabled.");
            }
          gpsEnabled=false;
          setValue(false,ui->enableCheckBox);
        }
    }
  if(aprsKissSerialEnabled)
    {
      const QString conflict=kissSerialConflict(aprsKissSerialPort);
      if(!conflict.isEmpty())
        {
          if(mainWindowPtr!=nullptr && mainWindowPtr->isQuitting())
            {
              addToLog(conflict+": the serial KISS output has been disabled",LOGPARAM);
            }
          else
            {
              QWidget *owner=isVisible()? static_cast<QWidget *>(this):static_cast<QWidget *>(mainWindowPtr);
              QMessageBox::critical(owner,"Configuration error",conflict+"\nThe serial KISS output has been disabled.");
            }
          aprsKissSerialEnabled=false;
          ui->kissSerialCheckBox->setChecked(false);
        }
    }
  qSettings.beginGroup("GPS");
  qSettings.setValue("enabled",gpsEnabled);
  qSettings.setValue("port",gpsPort);
  qSettings.setValue("baud",gpsBaud);
  qSettings.setValue("placeLookup",gpsPlaceLookup);
  qSettings.setValue("coordinateFormat",gpsCoordFormat);
  qSettings.setValue("miceEnabled",miceEnabled);
  qSettings.setValue("miceBaud",miceBaud);
  qSettings.setValue("miceSsid",miceSsid);
  qSettings.setValue("miceMessage",miceMessage);
  qSettings.setValue("miceSymbolChars",miceSymbolChars);
  qSettings.setValue("micePath",micePath);
  qSettings.setValue("aprsKissEnabled",aprsKissEnabled);
  qSettings.setValue("aprsKissPort",aprsKissPort);
  qSettings.setValue("aprsAgwEnabled",aprsAgwEnabled);
  qSettings.setValue("aprsAgwPort",aprsAgwPort);
  qSettings.setValue("aprsKissSerialEnabled",aprsKissSerialEnabled);
  qSettings.setValue("aprsKissSerialPort",aprsKissSerialPort);
  qSettings.setValue("aprsKissSerialBaud",aprsKissSerialBaud);
  qSettings.endGroup();
  // the server follows the page; a port that cannot be opened is said in the box (and in the log), not in a message box that would be in the way here
  if(fileDecoderPtr==nullptr || !fileDecoderPtr->isBatch() || fileDecoderPtr->isListening())   // a --decode run opens no port
    {
      if(!kissServer::instance().configure(aprsKissEnabled,aprsKissPort))
        addToLog("APRS KISS port: "+kissServer::instance().lastProblem(),LOGPARAM);
      if(!agwServer::instance().configure(aprsAgwEnabled,aprsAgwPort))
        addToLog("APRS AGWPE port: "+agwServer::instance().lastProblem(),LOGPARAM);
#ifndef Q_OS_ANDROID
      kissSerial::instance().configure(aprsKissSerialEnabled,aprsKissSerialPort,aprsKissSerialBaud);   // a port that is not open is tried again by itself
#endif
    }
  slotKissStatus();
}

void gpsConfig::getParams()
{
  const bool enabledCopy=gpsEnabled;
  const QString portCopy=gpsPort;
  const int baudCopy=gpsBaud;
  const bool placeCopy=gpsPlaceLookup;
  const int formatCopy=gpsCoordFormat;
  const bool miceCopy=miceEnabled;
  const int miceBaudCopy=miceBaud;
  const int ssidCopy=miceSsid;
  const int messageCopy=miceMessage;
  const QString symbolCopy=miceSymbolChars;
  const QString pathCopy=micePath;
  const bool kissCopy=aprsKissEnabled;
  const int kissPortCopy=aprsKissPort;
  const bool agwCopy=aprsAgwEnabled;
  const int agwPortCopy=aprsAgwPort;
  const bool serialCopy=aprsKissSerialEnabled;
  const QString serialPortCopy=aprsKissSerialPort;
  const int serialBaudCopy=aprsKissSerialBaud;

  getValue(gpsEnabled,ui->enableCheckBox);
  gpsPort=ui->portComboBox->currentText().trimmed();
  getValue(gpsBaud,ui->baudComboBox);
  getValue(gpsPlaceLookup,ui->placeCheckBox);
  getIndex(gpsCoordFormat,ui->formatComboBox);
  miceEnabled=ui->miceGroupBox->isChecked();
  miceBaud=ui->miceBaudComboBox->currentIndex()==1 ? 300 : 1200;
  miceSsid=ui->miceSsidSpinBox->value();
  getIndex(miceMessage,ui->miceMessageComboBox);
  {
    const QString typed=ui->miceSymbolLineEdit->text();
    miceSymbolChars=(typed.size()==2 && miceSymbolValid(typed.at(0).toLatin1(),typed.at(1).toLatin1())) ? typed : goodSymbol;
  }
  micePath=ui->micePathLineEdit->text().trimmed().toUpper();
  aprsKissEnabled=ui->kissCheckBox->isChecked();
  aprsKissPort=ui->kissPortSpinBox->value();
  aprsAgwEnabled=ui->agwCheckBox->isChecked();
  aprsAgwPort=ui->agwPortSpinBox->value();
  aprsKissSerialEnabled=ui->kissSerialCheckBox->isChecked();
  aprsKissSerialPort=ui->kissSerialPortComboBox->currentText().trimmed();
  aprsKissSerialBaud=ui->kissSerialBaudComboBox->currentText().toInt();

  changed=(enabledCopy!=gpsEnabled || portCopy!=gpsPort || baudCopy!=gpsBaud || placeCopy!=gpsPlaceLookup ||
           formatCopy!=gpsCoordFormat || miceCopy!=miceEnabled || miceBaudCopy!=miceBaud || ssidCopy!=miceSsid || messageCopy!=miceMessage ||
           symbolCopy!=miceSymbolChars || pathCopy!=micePath || kissCopy!=aprsKissEnabled || kissPortCopy!=aprsKissPort || agwCopy!=aprsAgwEnabled || agwPortCopy!=aprsAgwPort || serialCopy!=aprsKissSerialEnabled || serialPortCopy!=aprsKissSerialPort || serialBaudCopy!=aprsKissSerialBaud);
}

void gpsConfig::setParams()
{
  setValue(gpsEnabled,ui->enableCheckBox);
  ui->portComboBox->setCurrentText(gpsPort);
  setValue(gpsBaud,ui->baudComboBox);
  setValue(gpsPlaceLookup,ui->placeCheckBox);
  setIndex(gpsCoordFormat,ui->formatComboBox);
  ui->miceGroupBox->setChecked(miceEnabled);
  ui->miceBaudComboBox->setCurrentIndex(miceBaud==300 ? 1 : 0);
  ui->miceSsidSpinBox->setValue(miceSsid);
  setIndex(miceMessage,ui->miceMessageComboBox);
  showSymbol(miceSymbolChars);
  ui->micePathLineEdit->setText(micePath);
  ui->kissCheckBox->setChecked(aprsKissEnabled);
  ui->kissPortSpinBox->setValue(aprsKissPort);
  ui->agwCheckBox->setChecked(aprsAgwEnabled);
  ui->agwPortSpinBox->setValue(aprsAgwPort);
  ui->kissSerialCheckBox->setChecked(aprsKissSerialEnabled);
  ui->kissSerialPortComboBox->setCurrentText(aprsKissSerialPort);
  ui->kissSerialBaudComboBox->setCurrentText(QString::number(aprsKissSerialBaud));
  slotKissStatus();
  ui->resultLabel->clear();
}

// A call sign that cannot go into an APRS packet is told when the option is ticked, not when the first burst is skipped (#84). The call sign
// is the one on the Operator page as it stands now (it may not have been saved yet), the saved one when that page cannot be found.
void gpsConfig::slotMiceToggled(bool on)
{
  if(!on || !isVisible()) return;   // not while the page is being filled from the settings
  QString call=myCallsign;
  if(configDialogPtr!=nullptr)
    {
      if(QLineEdit *e=configDialogPtr->findChild<QLineEdit *>("callsignLineEdit")) call=e->text();
    }
  const QString problem=miceCallsignProblem(call);
  if(!problem.isEmpty())
    QMessageBox::warning(this,"Mic-E position burst",QString("The burst will not be sent: %1.\n\nIt is also skipped when the Lat and Long boxes of the Transmit tab hold no position.").arg(problem));
}

// The three outputs for APRS programs follow these values; the status lines come from the servers' own signals.
void gpsConfig::applyOutputs(bool kissOn,int kissPort,bool agwOn,int agwPort,bool serialOn,const QString &serialPort,int serialBaud)
{
  if(fileDecoderPtr!=nullptr && fileDecoderPtr->isBatch() && !fileDecoderPtr->isListening()) return;   // a --decode run opens no port
  kissServer::instance().configure(kissOn,kissPort);
  agwServer::instance().configure(agwOn,agwPort);
#ifndef Q_OS_ANDROID
  kissSerial::instance().configure(serialOn,serialPort,serialBaud);
#else
  Q_UNUSED(serialOn);Q_UNUSED(serialPort);Q_UNUSED(serialBaud);
#endif
  slotKissStatus();
}

void gpsConfig::slotApplyOutputs()
{
  applyTimer.stop();
  applyOutputs(ui->kissCheckBox->isChecked(),ui->kissPortSpinBox->value(),ui->agwCheckBox->isChecked(),ui->agwPortSpinBox->value(),
               ui->kissSerialCheckBox->isChecked(),ui->kissSerialPortComboBox->currentText().trimmed(),ui->kissSerialBaudComboBox->currentText().toInt());
}

void gpsConfig::slotApplySoon()
{
  if(isVisible()) applyTimer.start();   // not while the page is filled from the settings
}

void gpsConfig::revertOutputs()
{
  applyTimer.stop();
  {
    const QSignalBlocker b1(ui->kissCheckBox),b2(ui->kissPortSpinBox),b3(ui->agwCheckBox),b4(ui->agwPortSpinBox),b5(ui->kissSerialCheckBox),b6(ui->kissSerialPortComboBox),b7(ui->kissSerialBaudComboBox);
    ui->kissCheckBox->setChecked(aprsKissEnabled);
    ui->kissPortSpinBox->setValue(aprsKissPort);
    ui->agwCheckBox->setChecked(aprsAgwEnabled);
    ui->agwPortSpinBox->setValue(aprsAgwPort);
    ui->kissSerialCheckBox->setChecked(aprsKissSerialEnabled);
    ui->kissSerialPortComboBox->setCurrentText(aprsKissSerialPort);
    ui->kissSerialBaudComboBox->setCurrentText(QString::number(aprsKissSerialBaud));
  }
  applyOutputs(aprsKissEnabled,aprsKissPort,aprsAgwEnabled,aprsAgwPort,aprsKissSerialEnabled,aprsKissSerialPort,aprsKissSerialBaud);
}

// what the KISS port is doing now: listening with how many programs, or why it is not
void gpsConfig::slotKissStatus()
{
  ui->kissStatusLabel->setText(tr("Status: %1").arg(kissServer::instance().statusText()));
  ui->agwStatusLabel->setText(tr("Status: %1").arg(agwServer::instance().statusText()));
  ui->kissSerialStatusLabel->setText(tr("Status: %1").arg(kissSerial::instance().statusText()));
}

// the symbol on the page: its two characters, and the preset that has them ("Other" when it is none of them)
void gpsConfig::showSymbol(const QString &chars)
{
  goodSymbol=chars;
  ui->miceSymbolLineEdit->setText(chars);
  const int i=chars.size()==2 ? miceSymbolIndexOf(chars.at(0).toLatin1(),chars.at(1).toLatin1()) : -1;
  ui->miceSymbolComboBox->setCurrentIndex(i>=0 ? i : miceSymbolCount);
}

// a preset fills the two characters; "Other" leaves them to be typed
void gpsConfig::slotSymbolPicked(int index)
{
  if(index<0 || index>=miceSymbolCount)
    {
      ui->miceSymbolLineEdit->setFocus();
      ui->miceSymbolLineEdit->selectAll();
      return;
    }
  showSymbol(QString(QChar(miceSymbols[index].table))+QChar(miceSymbols[index].code));
}

// two characters that cannot be sent are told at once, and the last good ones come back
void gpsConfig::slotSymbolTyped()
{
  const QString typed=ui->miceSymbolLineEdit->text();
  if(typed.size()==2 && miceSymbolValid(typed.at(0).toLatin1(),typed.at(1).toLatin1()))
    {
      showSymbol(typed);
      return;
    }
  QMessageBox::warning(this,"Configuration error",tr("The symbol is two characters: / or \\ or an overlay character 0-9 or A-Z, then the symbol character, for example /T or 0A."));
  showSymbol(goodSymbol.isEmpty() ? QString(MICE_DEFAULT_SYMBOL) : goodSymbol);
}

// a path that cannot be sent is told at once, not when the first burst is skipped
void gpsConfig::slotCheckMicePath()
{
  QList<ax25Address> path;
  if(ax25ParsePath(ui->micePathLineEdit->text(),path)) return;
  QMessageBox::warning(this,"Configuration error",tr("The path must be up to 8 call signs of 1 to 6 letters or digits, each with an optional -0 to -15, separated by commas, for example WIDE1-1,WIDE2-1. Leave it empty for none."));
  ui->micePathLineEdit->clear();
}

void gpsConfig::slotRescanPorts()
{
  fillPortComboBox(ui->portComboBox);
  fillPortComboBox(ui->kissSerialPortComboBox);
}

// The GPS must have a port of its own: hamlib keeps the CAT port and QSerialPort the PTT port open
QString gpsConfig::portConflict(const QString &port) const
{
  if(rigControllerPtr==nullptr || port.isEmpty()) return QString();
  if(gpsReaderPtr!=nullptr && gpsReaderPtr->usesLocationService()) return QString();   // no port is used
  const scatParams *cp=rigControllerPtr->params();
  if(cp->enableCAT && samePort(cp->serialPort,port))
    return QString("The GPS port (%1) must be different from the CAT serial port").arg(port);
  if(cp->enableSerialPTT && samePort(cp->pttSerialPort,port))
    return QString("The GPS port (%1) must be different from the PTT serial port").arg(port);
  if(ui->kissSerialCheckBox->isChecked() && samePort(ui->kissSerialPortComboBox->currentText().trimmed(),port))
    return QString("The GPS port (%1) must be different from the serial KISS port").arg(port);
  return QString();
}

// The serial KISS output must have a port of its own too: CAT, PTT and the GPS keep theirs open
QString gpsConfig::kissSerialConflict(const QString &port) const
{
  if(port.isEmpty()) return QString();
  if(rigControllerPtr!=nullptr)
    {
      const scatParams *cp=rigControllerPtr->params();
      if(cp->enableCAT && samePort(cp->serialPort,port))
        return QString("The serial KISS port (%1) must be different from the CAT serial port").arg(port);
      if(cp->enableSerialPTT && samePort(cp->pttSerialPort,port))
        return QString("The serial KISS port (%1) must be different from the PTT serial port").arg(port);
    }
  if(ui->enableCheckBox->isChecked() && !(gpsReaderPtr!=nullptr && gpsReaderPtr->usesLocationService()) &&
     samePort(ui->portComboBox->currentText().trimmed(),port))
    return QString("The serial KISS port (%1) must be different from the GPS port").arg(port);
  return QString();
}

// the serial KISS output cannot be enabled on a port that CAT, PTT or the GPS use, whether the box is ticked last or the port is chosen last
void gpsConfig::slotCheckKissSerial()
{
  if(!ui->kissSerialCheckBox->isChecked()) return;
  const QString conflict=kissSerialConflict(ui->kissSerialPortComboBox->currentText().trimmed());
  if(!conflict.isEmpty())
    {
      QMessageBox::critical(this,"Configuration error",conflict);
      ui->kissSerialCheckBox->setChecked(false);
    }
}

// the GPS cannot be enabled on a port that CAT or PTT uses, whether the box is ticked last or the port is chosen last
void gpsConfig::slotCheckPort()
{
  if(!ui->enableCheckBox->isChecked()) return;
  const QString conflict=portConflict(ui->portComboBox->currentText().trimmed());
  if(!conflict.isEmpty())
    {
      QMessageBox::critical(this,"Configuration error",conflict);
      ui->enableCheckBox->setChecked(false);
    }
}

// tries the port, the baud rate and the place lookup as they are on the page now, whether or not they have been saved
void gpsConfig::slotTest()
{
  const QString port=ui->portComboBox->currentText().trimmed();
  int baud;
  getValue(baud,ui->baudComboBox);
  const bool lookup=ui->placeCheckBox->isChecked();
  int format;
  getIndex(format,ui->formatComboBox);
  const bool phone=(gpsReaderPtr!=nullptr && gpsReaderPtr->usesLocationService());
  if(gpsReaderPtr==nullptr || (port.isEmpty() && !phone)) return;
  const QString conflict=portConflict(port);
  if(!conflict.isEmpty())
    {
      ui->resultLabel->setText(conflict);   // the port is not opened: it is busy, and opening it could key the PTT
      return;
    }
  ui->resultLabel->setText(phone ? tr("Asking the phone for its position ...") : tr("Reading %1 ...").arg(port));
  ui->testPushButton->setEnabled(false);
  const bool started=gpsReaderPtr->requestFix(port,baud);
  if(!started)
    {
      ui->resultLabel->setText(tr("The GPS is busy, try again in a moment"));
      ui->testPushButton->setEnabled(true);
      return;
    }
  connect(gpsReaderPtr,&gpsReader::fixReady,this,[this,lookup,format](bool ok,double lat,double lon,const QString &reason)
    {
      if(!ok)
        {
          ui->testPushButton->setEnabled(true);
          ui->resultLabel->setText(reason);
          return;
        }
      const QString position=tr("Position: %1, %2").arg(formatCoordinate(lat,true,format),formatCoordinate(lon,false,format));
      if(!lookup || placeLookupPtr==nullptr)
        {
          ui->testPushButton->setEnabled(true);
          ui->resultLabel->setText(position);
          return;
        }
      ui->resultLabel->setText(position+tr("\nLooking up the place ..."));
      if(!placeLookupPtr->requestPlace(lat,lon))
        {
          ui->testPushButton->setEnabled(true);
          ui->resultLabel->setText(position+tr("\nThe place lookup is busy, try again in a moment"));
          return;
        }
      connect(placeLookupPtr,&placeLookup::placeReady,this,[this,position](bool placeOk,const QString &place,const QString &why)
        {
          ui->testPushButton->setEnabled(true);
          ui->resultLabel->setText(position+"\n"+(placeOk?tr("Place: %1").arg(place):why));
        },Qt::SingleShotConnection);
    },Qt::SingleShotConnection);
}
