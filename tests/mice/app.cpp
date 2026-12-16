// The Mic-E burst at the end of a transmission, inside the REAL application objects, offscreen: sets Configuration > GPS and the position
// boxes of the Transmit tab, transmits a small picture through the normal SSTV TX path into a wav file and leaves the wav for the
// decoders of run-app.sh. Also checks that Configuration > GPS saves and reloads the settings.
//   app <scratch-dir>
#include <QtTest>
#include <QtWidgets>
#include <cstdio>
#include <functional>
#include <cstdlib>
#include "appglobal.h"
#include "configparams.h"
#include "configdialog.h"
#include "dispatcher.h"
#include "imageviewer.h"
#include "mainwindow.h"
#include "gpsconfig.h"
#include "operatorconfig.h"
#include "cwconfig.h"
#include "sound/soundbase.h"
#include "txfunctions.h"
#include "filedecoder.h"
#include "rxwidget.h"
#include "extviewer.h"
#include "directoriesconfig.h"
#include "pictureposition.h"
#include "supportfunctions.h"
#include "ui_txwidget.h"
#include "kissserver.h"
#include "agwserver.h"
#include "agwframes.h"
#include "ax25.h"
#include "mice.h"
#include "dispatchevents.h"
#include <QTcpServer>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#include "kissserial.h"
#include <QTcpSocket>
#define private public
#include "txwidget.h"
#undef private

static int passed=0,failed=0;
static int kissPort=0,agwPort=0;
// the serial KISS output writes to the slave of a pseudo terminal, the master side is the APRS program
static int serialMaster=-1;
static QByteArray serialPending;
static QList<QByteArray> serialGot;
static void drainSerial()
{
  for(;;)
    {
      pollfd p={serialMaster,POLLIN,0};
      if(serialMaster<0 || ::poll(&p,1,0)<=0 || !(p.revents&POLLIN)) return;
      char buf[512];
      const ssize_t n=::read(serialMaster,buf,sizeof buf);
      if(n<=0) return;
      serialGot+=kissDecode(serialPending,QByteArray(buf,(int)n));
    }
}
static void check(bool ok,const QString &what)
{
  printf("  %s %s\n",ok?"ok  ":"FAIL",qPrintable(what));
  ok?passed++:failed++;
}

// one transmission into a wav file; false when it did not finish
static bool transmit(const QString &wav,const QImage &img,std::function<void()> afterStart=nullptr)
{
  bool done=false;
  QMetaObject::Connection c=QObject::connect(txWidgetPtr,&txWidget::calibrationTxFinished,[&done]{done=true;});
  soundBase::txFileName=wav;
  QFile::remove(wav);
  if(!txWidgetPtr->sendCalibrationImage(esstvMode(M2),img)) {QObject::disconnect(c);return false;}
  if(afterStart) afterStart();   // the GUI thread, while the picture is still being prepared
  for(int t=0;t<300000 && !done;t+=100) QTest::qWait(100);
  QObject::disconnect(c);
  return done;
}

// decodes a wav file through the receiver of the GUI; says what the Call box and the status line showed on the way
struct rxResult {QString call,statusWithMicE,lastStatus;int widthWithMicE=0,widthPlain=0;};
static rxResult receive(const QString &wav)
{
  rxResult r;
  QLineEdit *call=rxWidgetPtr->findChild<QLineEdit *>("callLineEdit");
  QLabel *status=rxWidgetPtr->findChild<QLabel *>("sstvStatusLineEdit");
  fileDecoderPtr->decodeFiles(QStringList()<<wav);
  QTest::qWait(300);
  for(int t=0;t<240000 && fileDecoderPtr->isActive();t+=50)
    {
      QTest::qWait(50);
      if(status->text().contains("Mic-E"))
        {
          if(r.statusWithMicE.isEmpty()) rxWidgetPtr->grab().save(qEnvironmentVariable("HOME")+"/receive-mice.png");   // for looking at
          r.statusWithMicE=status->text();
          r.widthWithMicE=std::max(r.widthWithMicE,rxWidgetPtr->minimumSizeHint().width());
        }
      else r.widthPlain=std::max(r.widthPlain,rxWidgetPtr->minimumSizeHint().width());
      if(!call->text().isEmpty()) r.call=call->text();
    }
  for(int t=0;t<3000;t+=50)   // the file ends; the receiver goes on listening for a moment
    {
      QTest::qWait(50);
      if(status->text().contains("Mic-E")) {r.statusWithMicE=status->text();r.widthWithMicE=std::max(r.widthWithMicE,rxWidgetPtr->minimumSizeHint().width());}
      else r.widthPlain=std::max(r.widthPlain,rxWidgetPtr->minimumSizeHint().width());
      if(!call->text().isEmpty()) r.call=call->text();
    }
  r.lastStatus=status->text();
  return r;
}

int main(int argc,char **argv)
{
  setvbuf(stdout,nullptr,_IOLBF,0);
  const QString scratch=argv[1];
  qputenv("HOME",scratch.toLocal8Bit());
  qputenv("XDG_CONFIG_HOME",(scratch+"/config").toLocal8Bit());
  qputenv("XDG_DATA_HOME",(scratch+"/data").toLocal8Bit());
  qputenv("QT_QPA_PLATFORM","offscreen");
  qputenv("PIPEWIRE_REMOTE","qsstv-test-no-such-server");
  qputenv("PULSE_SERVER","unix:/nonexistent/qsstv-test");
  QCoreApplication::setOrganizationName("qsstv-app-test");
  QCoreApplication::setApplicationName("qsstv-app-test");
  QApplication app(argc,argv);
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,scratch+"/settings");
  {
    QSettings qs;
    qs.setValue("update/asked",true);
    qs.setValue("update/autoCheck",false);
    qs.setValue("appimage/integrationAsked",true);
  }
  globalInit();
  mainWindowPtr=new mainWindow;
  QTest::qWait(300);
  mainWindowPtr->init();
  mainWindowPtr->hide();
  mainWindowPtr->startRunning(true);
  QTest::qWait(300);
  if(transmissionModeIndex!=TRXSSTV) mainWindowPtr->switchMode(TRXSSTV);

  QImage img(160,120,QImage::Format_RGB32);
  img.fill(Qt::darkGray);

  printf("== Configuration > GPS keeps the Mic-E settings\n");
  {
    gpsConfig *cfg=configDialogPtr->findChild<gpsConfig *>();
    check(cfg!=nullptr,"the page exists");
    QGroupBox *box=cfg->findChild<QGroupBox *>("miceGroupBox");
    QSpinBox *ssid=cfg->findChild<QSpinBox *>("miceSsidSpinBox");
    QComboBox *msg=cfg->findChild<QComboBox *>("miceMessageComboBox");
    QComboBox *sym=cfg->findChild<QComboBox *>("miceSymbolComboBox");
    QLineEdit *path=cfg->findChild<QLineEdit *>("micePathLineEdit");
    QLineEdit *symEdit=cfg->findChild<QLineEdit *>("miceSymbolLineEdit");
    QComboBox *baud=cfg->findChild<QComboBox *>("miceBaudComboBox");
    check(box && ssid && msg && sym && path && symEdit && baud,"the Mic-E widgets are there");
    check(baud->count()==2 && baud->currentIndex()==0 && miceBaud==1200,"the baud rate is 1200 by default, 300 is the other choice");
    check(msg->count()==7,"seven messages, Emergency is not among them");
    check(sym->count()==miceSymbolCount+1 && sym->itemText(miceSymbolCount).startsWith("Other"),"a list of symbols, and Other for any two characters");
    check(!box->isChecked() && ssid->value()==1 && msg->currentIndex()==2 && path->text().isEmpty() && micePath.isEmpty() && miceSymbolChars=="/>" && symEdit->text()=="/>" && sym->currentIndex()==0,
          "defaults: off, SSID 1, In Service, no path, a car (#242)");
    box->setChecked(true);
    cfg->findChild<QCheckBox *>("enableCheckBox")->setChecked(true);
    // at the size the dialog opens with, the page has the room it needs (the Mic-E group was squeezed once the texts were long)
    if(QTabWidget *tabs=configDialogPtr->findChild<QTabWidget *>())
      {
        for(QWidget *pg=cfg;pg;pg=pg->parentWidget()) if(tabs->indexOf(pg)>=0) {tabs->setCurrentWidget(pg);break;}
        configDialogPtr->show();
        QTest::qWait(300);
        // what the layout needs at the width the page has (a wrapped label needs more height the narrower it is)
        auto needed=[&]{return cfg->layout()->totalHeightForWidth(cfg->width());};
        QLabel *info=cfg->findChild<QLabel *>("infoLabel");
        const QString keepInfo=info->text();
        info->setText("Reads the position of the station from a GPS receiver that sends NMEA sentences over a serial port. The position goes into the Lat and Long fields of the Transmit tab and into the %a and %b template macros. The city and state (%g) can be looked up from it.");
        QTest::qWait(100);
        const int oldNeed=needed();
        info->setText(keepInfo);
        QTest::qWait(100);
        const int have=cfg->height(),need=needed();
        printf("  (the GPS page has %d pixels at the default size of the dialog %dx%d; it needs %d, with the first texts it needed %d)\n",have,configDialogPtr->width(),configDialogPtr->height(),need,oldNeed);
        check(have>=need,"the GPS page is not squeezed at the default size of the dialog");
        configDialogPtr->hide();
      }
    // the whole Configuration dialog on the GPS tab, for the User's Guide
    if(QTabWidget *tabs=configDialogPtr->findChild<QTabWidget *>())
      {
        for(QWidget *pg=cfg;pg;pg=pg->parentWidget()) if(tabs->indexOf(pg)>=0) {tabs->setCurrentWidget(pg);break;}   // the page may sit in a scroll area
        configDialogPtr->resize(818,500);
        configDialogPtr->show();
        QTest::qWait(300);
        configDialogPtr->grab().save(scratch+"/gpsconfig.png");
        configDialogPtr->hide();
      }
    cfg->findChild<QCheckBox *>("enableCheckBox")->setChecked(false);
    box->setChecked(true);
    ssid->setValue(7);
    msg->setCurrentIndex(1);
    path->setText("wide2-2");
    baud->setCurrentIndex(1);
    // the symbol: a preset fills the two characters, typed characters find the preset (or Other), characters that cannot be sent are refused
    {
      const int sstv=miceSymbolIndexOf('/','T');
      sym->setCurrentIndex(sstv);
      QMetaObject::invokeMethod(cfg,"slotSymbolPicked",Q_ARG(int,sstv));
      check(sstv>=0 && symEdit->text()=="/T","a preset fills the two characters (SSTV monitor: /T)");
      symEdit->setText("5A");
      QMetaObject::invokeMethod(symEdit,"editingFinished");
      check(sym->currentIndex()==miceSymbolIndexOf('5','A') && sym->currentText().contains("Numbered square 5"),"typed characters select their preset: "+sym->currentText());
      symEdit->setText("Zx");
      QMetaObject::invokeMethod(symEdit,"editingFinished");
      check(sym->currentIndex()==miceSymbolCount && symEdit->text()=="Zx","characters that are no preset are Other and are kept");
      QString warned;
      QTimer closer;
      QObject::connect(&closer,&QTimer::timeout,[&]{ if(QMessageBox *mb=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {warned=mb->text();mb->close();} });
      closer.start(50);
      symEdit->setText("a!");   // a lower case letter cannot be an overlay
      QMetaObject::invokeMethod(symEdit,"editingFinished");
      QTest::qWait(200);
      check(warned.contains("two characters") && symEdit->text()=="Zx","two characters that cannot be sent are refused and the last good ones come back: "+warned.section('\n',0,0));
      symEdit->setText("/T");
      QMetaObject::invokeMethod(symEdit,"editingFinished");
    }
    cfg->getParams();
    check(miceEnabled && miceSsid==7 && miceMessage==1 && miceSymbolChars=="/T" && micePath=="WIDE2-2" && miceBaud==300,"getParams takes them over (path upper-cased)");
    check(cfg->hasChanged(),"and notices the change");
    cfg->writeSettings();
    miceEnabled=false;miceSsid=0;miceMessage=0;miceSymbolChars.clear();micePath.clear();miceBaud=1200;
    cfg->readSettings();
    check(miceEnabled && miceSsid==7 && miceMessage==1 && miceSymbolChars=="/T" && micePath=="WIDE2-2" && miceBaud==300 && symEdit->text()=="/T" && sym->currentIndex()==miceSymbolIndexOf('/','T'),"written and read back");
    miceBaud=1200;

    // settings of an earlier version: the old default path goes once, the symbol index becomes its characters, a path somebody chose stays (#242)
    {
      QSettings qs;
      qs.beginGroup("GPS");
      qs.setValue("micePath","WIDE1-1,WIDE2-1");
      qs.setValue("miceSymbol",2);
      qs.remove("miceSymbolChars");
      qs.remove("miceDefaultsV2");
      qs.endGroup();
      cfg->readSettings();
      qs.beginGroup("GPS");
      check(micePath.isEmpty() && miceSymbolChars=="/-" && qs.value("miceDefaultsV2").toBool() && !qs.contains("miceSymbol"),"an old default path is dropped once and the old symbol index becomes its characters (/-)");
      qs.setValue("micePath","WIDE1-1,WIDE2-1");   // typed again after that: it is a choice now
      qs.endGroup();
      cfg->readSettings();
      check(micePath=="WIDE1-1,WIDE2-1","a path that is typed afterwards is kept even when it is the old default");
      qs.beginGroup("GPS");
      qs.setValue("micePath","WIDE1-1");
      qs.remove("miceDefaultsV2");
      qs.endGroup();
      cfg->readSettings();
      check(micePath=="WIDE1-1","and any other path of an earlier version stays");
      qs.beginGroup("GPS");
      qs.setValue("micePath",QString());
      qs.endGroup();
      cfg->readSettings();
    }
    miceSymbolChars="/T";

    // the KISS port for an APRS program (#241): off by default, kept, and listening once the page is written
    QCheckBox *kbox=cfg->findChild<QCheckBox *>("kissCheckBox");
    QSpinBox *kport=cfg->findChild<QSpinBox *>("kissPortSpinBox");
    QCheckBox *abox=cfg->findChild<QCheckBox *>("agwCheckBox");
    QSpinBox *aport=cfg->findChild<QSpinBox *>("agwPortSpinBox");
    check(kbox && kport && abox && aport,"the KISS and AGWPE widgets are there");
    check(!abox->isChecked() && aport->value()==AGW_DEFAULT_PORT && !aprsAgwEnabled && !agwServer::instance().isListening(),"AGWPE: off, port 29002, not listening");
    check(cfg->findChild<QLabel *>("agwStatusLabel")->text()=="Status: Off","and its status line says: "+cfg->findChild<QLabel *>("agwStatusLabel")->text());
    check(!kbox->isChecked() && kport->value()==KISS_DEFAULT_PORT && !aprsKissEnabled && !kissServer::instance().isListening(),"defaults: off, port 29001, not listening");
    check(cfg->findChild<QLabel *>("kissStatusLabel")->text()=="Status: Off","and the status line says: "+cfg->findChild<QLabel *>("kissStatusLabel")->text());
    {
      QTcpServer probe;
      probe.listen(QHostAddress::LocalHost,0);
      kissPort=probe.serverPort();
    }
    {
      QTcpServer probe;
      probe.listen(QHostAddress::LocalHost,0);
      agwPort=probe.serverPort();
    }
    kbox->setChecked(true);
    kport->setValue(kissPort);
    abox->setChecked(true);
    aport->setValue(agwPort);
    cfg->getParams();
    check(aprsKissEnabled && aprsKissPort==kissPort,"getParams takes the KISS settings over");
    check(aprsAgwEnabled && aprsAgwPort==agwPort,"and the AGWPE ones");
    cfg->writeSettings();
    check(kissServer::instance().isListening() && kissServer::instance().port()==kissPort,"and the port is open after the page was written");
    check(agwServer::instance().isListening() && agwServer::instance().port()==agwPort && cfg->findChild<QLabel *>("agwStatusLabel")->text()=="Status: Listening","the AGWPE port as well: "+cfg->findChild<QLabel *>("agwStatusLabel")->text());
    check(cfg->findChild<QLabel *>("kissStatusLabel")->text()=="Status: Listening","the page says so: "+cfg->findChild<QLabel *>("kissStatusLabel")->text());
    aprsKissEnabled=false;aprsKissPort=0;
    cfg->readSettings();
    aprsAgwEnabled=false;aprsAgwPort=0;
    cfg->readSettings();
    check(aprsKissEnabled && aprsKissPort==kissPort && aprsAgwEnabled && aprsAgwPort==agwPort,"written and read back");
    miceBaud=1200;   // the page was read again: it holds the 300 baud of the check above

    // the serial KISS output (#241)
    QCheckBox *sbox=cfg->findChild<QCheckBox *>("kissSerialCheckBox");
    QComboBox *sport=cfg->findChild<QComboBox *>("kissSerialPortComboBox");
    QComboBox *sbaud=cfg->findChild<QComboBox *>("kissSerialBaudComboBox");
    QLabel *sstat=cfg->findChild<QLabel *>("kissSerialStatusLabel");
    check(sbox && sport && sbaud && sstat,"the serial KISS widgets are there");
    check(!sbox->isChecked() && sbaud->currentText()=="9600" && sbaud->count()==8 && !aprsKissSerialEnabled && aprsKissSerialBaud==9600 && !kissSerial::instance().isOpen() &&
          sstat->text()=="Status: Off","serial: off by default, 9600 baud, nothing open: "+sstat->text());
    serialMaster=posix_openpt(O_RDWR|O_NOCTTY);
    grantpt(serialMaster);unlockpt(serialMaster);
    const QString slave=QString::fromLocal8Bit(ptsname(serialMaster));
    sport->setCurrentText(slave);
    sbox->setChecked(true);
    cfg->getParams();
    check(aprsKissSerialEnabled && aprsKissSerialPort==slave && aprsKissSerialBaud==9600,"getParams takes the serial KISS settings over");
    {
      // the port must be one of its own: not the GPS port, nor the one the GPS is ticked on (CAT and PTT the same way)
      QString boxText;
      QTimer closer;
      QObject::connect(&closer,&QTimer::timeout,[&]{ if(QMessageBox *mb=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {boxText=mb->text();mb->close();} });
      closer.start(50);
      QCheckBox *gps=cfg->findChild<QCheckBox *>("enableCheckBox");
      QComboBox *gpsPort=cfg->findChild<QComboBox *>("portComboBox");
      gpsPort->setCurrentText(slave);
      gps->click();
      QTest::qWait(300);
      check(!gps->isChecked() && boxText.contains("serial KISS port"),"the GPS cannot be ticked on the port of the serial KISS output: "+boxText.section('\n',0,0));
      gpsPort->setCurrentText("/dev/ttyUSB77");
      gps->setChecked(true);
      sport->setCurrentText("/dev/ttyUSB77");
      sbox->setChecked(false);
      boxText.clear();
      sbox->click();
      QTest::qWait(300);
      check(!sbox->isChecked() && boxText.contains("must be different from the GPS port"),"nor the serial KISS output on the port of the GPS: "+boxText.section('\n',0,0));
      gps->setChecked(false);
      sport->setCurrentText(slave);
      sbox->setChecked(true);
    }
    cfg->getParams();
    cfg->writeSettings();
    check(kissSerial::instance().isOpen() && sstat->text()=="Status: Open","the port is open after the page was written: "+sstat->text());
    aprsKissSerialEnabled=false;aprsKissSerialPort.clear();aprsKissSerialBaud=0;
    cfg->readSettings();
    check(aprsKissSerialEnabled && aprsKissSerialPort==slave && aprsKissSerialBaud==9600,"written and read back");
    miceBaud=1200;
  }

  printf("== the outputs for APRS programs act at once\n");
  {
    gpsConfig *cfg=configDialogPtr->findChild<gpsConfig *>();
    QCheckBox *kbox=cfg->findChild<QCheckBox *>("kissCheckBox");
    QSpinBox *kport=cfg->findChild<QSpinBox *>("kissPortSpinBox");
    QLabel *kstat=cfg->findChild<QLabel *>("kissStatusLabel");
    QCheckBox *abox=cfg->findChild<QCheckBox *>("agwCheckBox");
    QLabel *astat=cfg->findChild<QLabel *>("agwStatusLabel");
    QCheckBox *sbox=cfg->findChild<QCheckBox *>("kissSerialCheckBox");
    QLabel *sstat=cfg->findChild<QLabel *>("kissSerialStatusLabel");
    if(QTabWidget *tabs=configDialogPtr->findChild<QTabWidget *>())
      for(QWidget *pg=cfg;pg;pg=pg->parentWidget()) if(tabs->indexOf(pg)>=0) {tabs->setCurrentWidget(pg);break;}
    configDialogPtr->show();
    QTest::qWait(300);
    check(kbox->isChecked() && abox->isChecked() && sbox->isChecked() && kissServer::instance().isListening(),"all three are on (saved) to begin with");
    // a check box acts at once, without OK, and the status line follows
    kbox->click();
    QTest::qWait(100);
    check(!kbox->isChecked() && !kissServer::instance().isListening() && kstat->text()=="Status: Off","KISS over TCP unticked: closed at once, "+kstat->text());
    kbox->click();
    QTest::qWait(100);
    check(kbox->isChecked() && kissServer::instance().isListening() && kissServer::instance().port()==kissPort && kstat->text()=="Status: Listening","ticked again: open at once, "+kstat->text());
    abox->click();
    QTest::qWait(100);
    check(!agwServer::instance().isListening() && astat->text()=="Status: Off","AGWPE unticked: closed at once");
    abox->click();
    QTest::qWait(100);
    check(agwServer::instance().isListening() && astat->text()=="Status: Listening","AGWPE ticked again: open at once");
    sbox->click();
    QTest::qWait(100);
    check(!kissSerial::instance().isOpen() && sstat->text()=="Status: Off","the serial port unticked: closed at once");
    sbox->click();
    QTest::qWait(100);
    check(kissSerial::instance().isOpen() && sstat->text()=="Status: Open","ticked again: open at once, "+sstat->text());
    // a port number takes effect when it has been left alone for a moment, not at every digit
    int other=0;
    {
      QTcpServer probe;
      probe.listen(QHostAddress::LocalHost,0);
      other=probe.serverPort();
    }
    kport->setValue(other);
    QTest::qWait(100);
    check(kissServer::instance().port()==kissPort,"a new port number does not act at once");
    QTest::qWait(900);
    check(kissServer::instance().isListening() && kissServer::instance().port()==other,"but a moment later it does");
    // a port that is taken is said in the status line
    QTcpServer taker;
    taker.listen(QHostAddress::LocalHost,0);
    kport->setValue(taker.serverPort());
    QTest::qWait(1000);
    check(!kissServer::instance().isListening() && kstat->text().startsWith("Status: ") && kstat->text()!="Status: Off" && kstat->text()!="Status: Listening","a port in use shows why: "+kstat->text());
    // Cancel: the page and the ports are back to what is saved
    kport->setValue(other);
    kbox->click();   // off
    QTest::qWait(100);
    QTimer::singleShot(400,[]{configDialogPtr->reject();});
    configDialogPtr->exec();
    check(kbox->isChecked() && kport->value()==kissPort && kissServer::instance().isListening() && kissServer::instance().port()==kissPort && kstat->text()=="Status: Listening",
          "after Cancel the page and the port are as saved: "+kstat->text());
    check(agwServer::instance().isListening() && kissSerial::instance().isOpen(),"and the others too");
  }

  printf("== ticking the option with a call sign that cannot be sent\n");
  {
    gpsConfig *cfg=configDialogPtr->findChild<gpsConfig *>();
    QGroupBox *box=cfg->findChild<QGroupBox *>("miceGroupBox");
    QLineEdit *callEdit=configDialogPtr->findChild<QLineEdit *>("callsignLineEdit");
    check(callEdit!=nullptr,"the Operator page has a call sign box");
    QString warned;
    QTimer closer;
    QObject::connect(&closer,&QTimer::timeout,[&]{
      if(QMessageBox *mb=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {warned=mb->text();mb->close();}
    });
    closer.start(50);
    configDialogPtr->show();
    QTest::qWait(200);
    box->setChecked(false);
    callEdit->setText("NOCALL");
    box->setChecked(true);
    QTest::qWait(300);
    check(warned.contains("the call sign is NOCALL"),"a warning says why: "+warned.section('\n',0,0));
    warned.clear();
    box->setChecked(false);
    callEdit->setText("W1AW/P");
    box->setChecked(true);
    QTest::qWait(300);
    check(warned.contains("W1AW/P") && warned.contains("cannot be sent"),"also for a call sign that is not an APRS call sign: "+warned.section('\n',0,0));
    warned.clear();
    box->setChecked(false);
    callEdit->setText("W1AW");
    box->setChecked(true);
    QTest::qWait(300);
    check(warned.isEmpty(),"and none for a good one");
    box->setChecked(false);
    configDialogPtr->hide();
    callEdit->setText("NOCALL");   // as it was
  }

  printf("== transmit with the burst\n");
  myCallsign="W1AW";
  useCW=false;
  miceEnabled=true;miceSsid=7;miceMessage=1;miceSymbolChars="/T";micePath.clear();
  QLineEdit *lat=txWidgetPtr->findChild<QLineEdit *>("latLineEdit");
  QLineEdit *lon=txWidgetPtr->findChild<QLineEdit *>("lonLineEdit");
  lat->setText("33 25.64N");
  lon->setText("112 07.74W");
  txWidgetPtr->slotGetParams();
  check(transmit(scratch+"/with.wav",img),"the picture was sent");

  printf("== the position moves while the picture is being prepared\n");
  {
    // The picture takes its position when it is prepared (the template is rendered then); the burst must carry that one, not the one
    // of a moment later when the transmission starts. A GPS update comes in between (the boxes change, the picture is not drawn again
    // while the transmitter is busy).
    lat->setText("33 25.64N");
    lon->setText("112 07.74W");
    txWidgetPtr->slotGetParams();
    check(transmit(scratch+"/moved.wav",img,[&]{
      lat->setText("47 36.37N");
      lon->setText("122 19.93W");
      txWidgetPtr->slotGetParams();
    }),"the picture was sent");
    lat->setText("33 25.64N");
    lon->setText("112 07.74W");
    txWidgetPtr->slotGetParams();
  }

  printf("== transmit at 300 baud\n");
  miceBaud=300;
  check(transmit(scratch+"/with300.wav",img),"the picture was sent");
  miceBaud=1200;

  printf("== transmit without the option\n");
  miceEnabled=false;
  check(transmit(scratch+"/off.wav",img),"the picture was sent");

  printf("== transmit without a position\n");
  miceEnabled=true;
  lat->clear();lon->clear();
  txWidgetPtr->slotGetParams();
  check(transmit(scratch+"/nopos.wav",img),"the picture was sent");
  {
    const QString m=statusBarPtr->currentMessage();
    check(m.startsWith("Mic-E burst not sent: there is no position"),"the status bar says why nothing was sent: \""+m+"\"");
  }

  printf("== transmit with a call sign that cannot be sent\n");
  lat->setText("33 25.64N");
  lon->setText("112 07.74W");
  txWidgetPtr->slotGetParams();
  statusBarPtr->clearMessage();
  myCallsign="NOCALL";
  check(transmit(scratch+"/nocall.wav",img),"the picture was sent");
  {
    const QString m=statusBarPtr->currentMessage();
    check(m.startsWith("Mic-E burst not sent: the call sign is NOCALL"),"the status bar says why: \""+m+"\"");
  }
  statusBarPtr->clearMessage();
  myCallsign="W1AW";
  miceEnabled=false;
  check(transmit(scratch+"/quiet.wav",img),"the picture was sent");
  check(statusBarPtr->currentMessage().isEmpty(),"with the option off nothing is said: \""+statusBarPtr->currentMessage()+"\"");
  miceEnabled=true;

  printf("== receive\n");
  // an APRS program on the KISS port (#241)
  QTcpSocket kissClient;
  QByteArray kissPending;
  QList<QByteArray> kissFrames;
  QObject::connect(&kissClient,&QTcpSocket::readyRead,[&]{kissFrames+=kissDecode(kissPending,kissClient.readAll());});
  kissClient.connectToHost("127.0.0.1",(quint16)kissPort);
  check(kissClient.waitForConnected(3000),"an APRS program can connect to the KISS port");
  QTest::qWait(200);
  check(kissServer::instance().clientCount()==1,"and the server counts it");
  // an AGWPE program asks for the monitor text and the raw frames (#241)
  QTcpSocket agwClient;
  QByteArray agwPending;
  QList<agwRequest> agwGot;
  QObject::connect(&agwClient,&QTcpSocket::readyRead,[&]{bool bad;agwGot+=agwParseRequests(agwPending,agwClient.readAll(),bad);});
  agwClient.connectToHost("127.0.0.1",(quint16)agwPort);
  check(agwClient.waitForConnected(3000),"an AGWPE program can connect to its port");
  {
    agwHeader h;
    for(char k:QByteArray("RGmk")) {h.kind=k;agwClient.write(agwBuild(h,QByteArray()));}
    agwClient.flush();
  }
  QTest::qWait(300);
  check(agwServer::instance().clientCount()==1 && agwGot.size()==2 && agwGot.at(0).h.kind=='R' && agwGot.at(1).h.kind=='G',"it gets its answers (version and ports)");
  agwGot.clear();
  auto agwCount=[&](char kind){int n=0;for(const agwRequest &r:agwGot) if(r.h.kind==kind) n++;return n;};
  {
    // a burst heard before any picture is somebody else's: not passed on
    QApplication::postEvent(dispatcherPtr,new rxMicEEvent(QByteArray("{}"),QByteArray("stray")));
    QTest::qWait(300);
    drainSerial();
    check(kissFrames.isEmpty() && agwGot.isEmpty() && serialGot.isEmpty(),"a burst without a picture before it is not sent to the program");
  }
  {
    rxResult r=receive(scratch+"/with.wav");
    check(kissFrames.size()==1,QString("the burst after the picture went to the program once (%1 frames)").arg(kissFrames.size()));
    drainSerial();
    check(serialGot.size()==1 && serialGot.at(0)==kissFrames.value(0),QString("and out of the serial port, the same frame (%1 frames)").arg(serialGot.size()));
    check(agwCount('K')==1 && agwCount('U')==1 && agwGot.size()==2,QString("and to the AGWPE program, as raw frame and as monitor text (%1 K, %2 U)").arg(agwCount('K')).arg(agwCount('U')));
    for(const agwRequest &q:agwGot)
      {
        if(q.h.kind=='K') check(q.data.size()>1 && q.data.mid(1)==kissFrames.at(0),"the raw frame is the one the KISS program got");
        if(q.h.kind=='U') check(q.data.startsWith(" 1:Fm W1AW-7 To ") && !q.data.contains(" Via ") && q.data.contains(" <UI pid=F0 Len=9 >"),"the monitor text names the station, there is no path and 9 bytes of information: "+QString::fromLatin1(q.data.left(70)).replace('\r',' '));
      }
    {
      ax25Packet kp;
      miceInfo km;
      check(kissFrames.size()==1 && ax25Parse(kissFrames.at(0),kp) && miceDecode(kp,km) && km.source.text()=="W1AW-7" && km.message==MICE_ENROUTE &&
            qAbs(km.lat-33.42733)<0.0001 && qAbs(km.lon+112.129)<0.0001 && km.text.isEmpty() && km.path.isEmpty() && km.symbolTable=='/' && km.symbolCode=='T',"and it is the packet that was sent (W1AW-7, En Route, 33.42733 -112.129, SSTV monitor, no path, no text)");
    }
    check(r.call=="W1AW","the Call box shows the call sign without the SSID: \""+r.call+"\"");
    const QStringList lines=r.statusWithMicE.split('\n');
    check(lines.size()==4 && lines[0].startsWith("No sync") && lines[1]=="Mic-E W1AW-7" && lines[2]=="En Route" && lines[3]=="33.42733 -112.12900",
          "the burst is under the sync line, a line for each part: "+lines.join(" / "));
    check(r.widthWithMicE>0 && r.widthWithMicE<=r.widthPlain,QString("and does not make the receive tab wider (%1 px with it, %2 without)").arg(r.widthWithMicE).arg(r.widthPlain));
    r=receive(scratch+"/with300.wav");
    check(r.call=="W1AW" && r.statusWithMicE.contains("Mic-E W1AW-7\nEn Route") && r.statusWithMicE.endsWith("33.42733 -112.12900"),"a 300 baud burst is read as well: "+r.statusWithMicE);
    check(kissFrames.size()==2 && agwCount('K')==2 && agwCount('U')==2,QString("the 300 baud burst went to the programs as well (%1 frames, AGWPE %2 K %3 U)").arg(kissFrames.size()).arg(agwCount('K')).arg(agwCount('U')));
    r=receive(scratch+"/off.wav");
    drainSerial();
    check(kissFrames.size()==2 && agwGot.size()==4 && serialGot.size()==2,"a transmission without the burst sends nothing to the programs");
    check(r.statusWithMicE.isEmpty(),"a transmission without the burst shows no Mic-E in the status: \""+r.statusWithMicE+"\"");
    check(r.call=="W1AW","(its Call box has the FSK ID: \""+r.call+"\")");
    r=receive(scratch+"/nopos.wav");
    check(r.statusWithMicE.isEmpty(),"nor does one that had no position to send: \""+r.statusWithMicE+"\"");
    drainSerial();
    check(kissFrames.size()==2 && agwGot.size()==4 && serialGot.size()==2,"and nothing goes to the programs for it");
  }

  printf("== the position is kept next to the picture\n");
  {
    // a picture received and saved by itself: the burst that follows writes <picture>.json
    const QString dir=scratch+"/rx";
    QDir().mkpath(dir);
    rxSSTVImagesPath=dir;
    autoSave=true;
    auto pictures=[&]{return QDir(dir).entryList(QStringList()<<"*.png",QDir::Files,QDir::Name);};
    auto wait=[&](int ms){QTest::qWait(ms);};
    for(const QString &f:pictures()) QFile::remove(dir+"/"+f);
    receive(scratch+"/with.wav");
    QStringList p=pictures();
    check(p.size()==1,"one picture was saved: "+p.join(", "));
    const QString pic=p.isEmpty()?QString():dir+"/"+p.first();
    check(QFile::exists(pic+".json"),"and the sidecar is right next to it: "+QFileInfo(pic+".json").fileName());
    miceInfo mi;
    QDateTime heard;
    check(picturePosition::read(pic,mi,heard) && mi.source.text()=="W1AW-7" && mi.message==MICE_ENROUTE && qAbs(mi.lat-33.42733)<0.0001 &&
          qAbs(mi.lon+112.129)<0.0001 && mi.text.isEmpty() && mi.symbolTable=='/' && mi.symbolCode=='T' && heard.isValid(),"it holds the station, message, position and symbol");
    check(QDir(dir).entryList(QStringList()<<"*.json",QDir::Files).size()==1,"and the Gallery's picture list does not change (only the picture counts)");
    {
      QFile f(pic+".json");
      f.open(QIODevice::ReadOnly);
      const QByteArray j=f.readAll();
      check(j.contains("\"station\": \"W1AW-7\"") && j.contains("\"messageName\": \"En Route\"") && j.contains("\"heard\""),"a person can read it too");
    }
    check(picturePosition::oneLine(pic).startsWith("Mic-E W1AW-7  |  En Route  |  33.42733 -112.12900"),"as a line: "+picturePosition::oneLine(pic));

    // the viewer shows it under the name and the size
    {
      extViewer v;
      v.setup(pic);
      QLineEdit *name=v.findChild<QLineEdit *>("lineEdit");
      QLineEdit *pos=v.findChild<QLineEdit *>("positionEdit");
      check(name && name->text().startsWith(QFileInfo(pic).fileName()+" ") && name->text().contains("x"),"the viewer has the name and the size: "+(name?name->text():QString()));
      check(pos && !pos->isHidden() && pos->text().contains("W1AW-7") && pos->text().contains("33.42733"),"and the position under them: "+(pos?pos->text():QString()));
      v.show();
      wait(100);
      check(pos && name && pos->geometry().top()>=name->geometry().bottom() && pos->height()==name->height() && pos->isReadOnly(),"under, not beside, a box like the name's (same height, read only)");
      v.grab().save(qEnvironmentVariable("HOME")+"/viewer-position.png");   // for looking at
    }

    // a picture without a burst does not get the position of the one before
    receive(scratch+"/off.wav");
    p=pictures();
    check(p.size()==2,"a second picture (no burst) was saved: "+p.join(", "));
    int sidecars=0;
    for(const QString &f:p) if(QFile::exists(dir+"/"+f+".json")) sidecars++;
    check(sidecars==1,"and it has no sidecar, the first one is the only one");
    {
      extViewer v;
      v.setup(dir+"/"+p.last());
      QLineEdit *pos=v.findChild<QLineEdit *>("positionEdit");
      check(pos && pos->isHidden(),"its viewer has no position line");
    }

    // not saved by itself (Auto save off): the burst is held and written when the picture is saved by hand
    for(const QString &f:pictures()) {QFile::remove(dir+"/"+f);QFile::remove(dir+"/"+f+".json");}
    autoSave=false;
    receive(scratch+"/with.wav");
    check(pictures().isEmpty(),"with Auto save off nothing is saved");
    const QString hand=dir+"/by_hand.png";
    rxWidgetPtr->getImageViewerPtr()->save(hand,"png",true,false);
    dispatcherPtr->saveImage(hand,QString());
    check(QFile::exists(hand+".json") && picturePosition::read(hand,mi,heard) && mi.source.text()=="W1AW-7","saved by hand afterwards, the picture gets the position");
    autoSave=true;

    // the position goes with the picture: a noise-reduced copy shows it, and deleting the picture deletes it
    picturePosition::copy(hand,dir+"/by_hand_clean.png");
    check(QFile::exists(dir+"/by_hand_clean.png.json"),"a copy of the picture can be given the position");
    QFile::remove(dir+"/by_hand_clean.png.json");
    check(picturePosition::exists(dir+"/by_hand_clean.png"),"a noise-reduced copy (name_clean) without its own file finds the one of the picture");
    QFile::copy(hand,dir+"/doomed.png");
    picturePosition::copy(hand,dir+"/doomed.png");
    trash(dir+"/doomed.png",true);
    check(!QFile::exists(dir+"/doomed.png.json"),"deleting the picture deletes its sidecar");
    check(QFile::exists(hand+".json"),"and only its own");
    autoSave=false;
    for(const QString &f:QDir(dir).entryList(QDir::Files)) QFile::remove(dir+"/"+f);
  }

  printf("== DRM transmission with the burst\n");
  {
    miceEnabled=true;
    lat->setText("33 25.64N");
    lon->setText("112 07.74W");
    txWidgetPtr->slotGetParams();
    mainWindowPtr->switchMode(TRXDRM);
    bool done=false;
    QMetaObject::Connection c=QObject::connect(txWidgetPtr,&txWidget::calibrationTxFinished,[&done]{done=true;});
    soundBase::txFileName=scratch+"/drm.wav";
    QFile::remove(soundBase::txFileName);
    useCW=false;
    check(txWidgetPtr->sendDrmTestImage(drmParams,img,0,-1),"the DRM transmission started");
    for(int t=0;t<600000 && !done;t+=100) QTest::qWait(100);
    QObject::disconnect(c);
    check(done,"and ended");

    printf("== receive a DRM transmission with the burst\n");
    QLabel *micE=rxWidgetPtr->findChild<QLabel *>("drmMicELabel");
    check(micE!=nullptr && micE->isHidden(),"the Mic-E block of the DRM tab is hidden before a burst");
    int boxes=0;
    QTimer closer;   // a message box (a received file) must not stop the run
    QObject::connect(&closer,&QTimer::timeout,[&]{ if(QWidget *w=QApplication::activeModalWidget()) {boxes++;w->close();} });
    closer.start(100);
    const int kissBefore=kissFrames.size();
    const int agwBefore=agwGot.size();
    drainSerial();
    const int serialBefore=serialGot.size();
    fileDecoderPtr->decodeFiles(QStringList()<<scratch+"/drm.wav");
    QString seen;
    for(int t=0;t<300000 && fileDecoderPtr->isActive();t+=50)
      {
        QTest::qWait(50);
        if(micE && !micE->isHidden() && !micE->text().isEmpty()) seen=micE->text();
      }
    for(int t=0;t<3000;t+=50)
      {
        QTest::qWait(50);
        if(micE && !micE->isHidden() && !micE->text().isEmpty()) seen=micE->text();
      }
    const QStringList lines=seen.split('\n');
    check(lines.size()==3 && lines[0]=="Mic-E W1AW-7" && lines[1]=="En Route" && lines[2]=="33.42733 -112.12900",
          "the DRM tab shows the burst, a line for each part: "+lines.join(" / "));
    rxWidgetPtr->grab().save(qEnvironmentVariable("HOME")+"/receive-drm-mice.png");   // for looking at
    {
      ax25Packet kp;
      miceInfo km;
      check(kissFrames.size()==kissBefore+1 && ax25Parse(kissFrames.last(),kp) && miceDecode(kp,km) && km.source.text()=="W1AW-7" && qAbs(km.lat-33.42733)<0.0001,
            QString("the burst of the DRM picture went to the program too, once (%1 new frames)").arg(kissFrames.size()-kissBefore));
      check(agwGot.size()==agwBefore+2,QString("and to the AGWPE program (%1 new frames)").arg(agwGot.size()-agwBefore));
      drainSerial();
      check(serialGot.size()==serialBefore+1,QString("and out of the serial port (%1 new frames)").arg(serialGot.size()-serialBefore));
    }
    {
      // the DRM picture gets its sidecar too
      int pics=0,withPos=0;
      for(const QFileInfo &fi:QDir(rxDRMImagesPath).entryInfoList(QDir::Files))
        {
          if(fi.suffix()=="json") continue;
          pics++;
          miceInfo mi;
          QDateTime heard;
          if(picturePosition::read(fi.absoluteFilePath(),mi,heard) && mi.source.text()=="W1AW-7" && qAbs(mi.lat-33.42733)<0.0001) withPos++;
        }
      check(pics>=1 && withPos==pics,QString("the DRM picture has its position next to it (%1 of %2)").arg(withPos).arg(pics));
    }
  }

  printf("\n%d passed, %d failed\n",passed,failed);
  fflush(stdout);
  _exit(failed?1:0);
}
