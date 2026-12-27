// The window does not wait for the radio: the REAL application, offscreen, with NET rigctl to a real rigctld (Hamlib's dummy rig)
// that is frozen with SIGSTOP in the middle of the session. Hamlib's calls then block for 20 s each; they are on the CAT thread, so
// the window must go on, the frequency must say "No Rig", a transmission must give up waiting for the radio after 2 s, a radio that
// was keyed must be released, and quitting must not hang.
//   app <scratch-dir> <rigctld> <port>
// Built and run by tests/catthread/app.sh against an existing build-cmake tree (it links the application's object files).
#include <QtTest>
#include <QtWidgets>
#include <QTcpServer>
#include <QTcpSocket>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
#include "appglobal.h"
#include "configdialog.h"
#include "mainwindow.h"
#include "rigconfig.h"
#include "rigcontrol.h"

static int passed = 0, failed = 0;
static void check(bool ok, const QString &what)
{
  printf("  %s %s\n", ok ? "ok  " : "FAIL", qPrintable(what));
  ok ? passed++ : failed++;
}

static QProcess *server = nullptr;
static void freeze() { kill(server->processId(), SIGSTOP); }
static void thaw() { kill(server->processId(), SIGCONT); }

// A relay in front of rigctld that can lose what passes through it: a command swallowed here never reaches the radio. It has a
// thread of its own, the window's thread waits for the radio during PTT on.
class relay
{
public:
  std::atomic<bool> lose{false};
  //! closes the connections there are, as a rigctld that was restarted would; new ones are relayed again
  void cut()
  {
    QMetaObject::invokeMethod(context, [this] {
      for (QTcpSocket *in : context->findChildren<QTcpSocket *>())
        if (in->parent() != nullptr && qobject_cast<QTcpServer *>(in->parent())) in->abort();
    }, Qt::BlockingQueuedConnection);
  }
  bool start(int port, int serverPort)
  {
    context = new QObject;
    context->moveToThread(&thread);
    thread.start();
    bool listening = false;
    QMetaObject::invokeMethod(context, [&] {
      QTcpServer *listener = new QTcpServer(context);
      QObject::connect(listener, &QTcpServer::newConnection, context, [this, listener, serverPort] {
        QTcpSocket *in = listener->nextPendingConnection();
        QTcpSocket *out = new QTcpSocket(in);
        out->connectToHost("127.0.0.1", serverPort);
        QObject::connect(in, &QTcpSocket::readyRead, context, [this, in, out] { const QByteArray d = in->readAll(); if (!lose) out->write(d); });
        QObject::connect(out, &QTcpSocket::readyRead, context, [this, in, out] { const QByteArray d = out->readAll(); if (!lose) in->write(d); });
      });
      listening = listener->listen(QHostAddress::LocalHost, port);
    }, Qt::BlockingQueuedConnection);
    return listening;
  }

private:
  QThread thread;
  QObject *context = nullptr;
};

[[noreturn]] static void finish()
{
  if (server) { thaw(); server->kill(); server->waitForFinished(3000); }
  printf("\n%d passed, %d failed\n", passed, failed);
  fflush(stdout);
  _exit(failed ? 1 : 0);   // no destructors, no closeEvent: nothing is saved here
}

static QList<QMessageBox *> boxes()
{
  QList<QMessageBox *> l;
  for (QWidget *w : QApplication::topLevelWidgets())
    if (w->isVisible())
      if (QMessageBox *m = qobject_cast<QMessageBox *>(w)) l << m;
  return l;
}
static void closeBoxes()
{
  for (QMessageBox *m : boxes()) m->close();
  QTest::qWait(50);
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}
// every CAT error there has been: the box hides itself after a few seconds, but stays a child of the main window
static int catReports()
{
  int n = 0;
  for (QMessageBox *m : mainWindowPtr->findChildren<QMessageBox *>()) if (m->windowTitle() == "Cat interface") n++;
  return n;
}
static QString boxText() { return boxes().isEmpty() ? QString() : boxes().first()->text(); }

template <typename F> static qint64 timed(F f) { QElapsedTimer t; t.start(); f(); return t.elapsed(); }

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IOLBF, 0);
  if (argc < 4) return 2;
  const QString scratch = argv[1];
  qputenv("HOME", scratch.toLocal8Bit());
  qputenv("XDG_CONFIG_HOME", (scratch + "/config").toLocal8Bit());
  qputenv("XDG_DATA_HOME", (scratch + "/data").toLocal8Bit());
  qputenv("QT_QPA_PLATFORM", "offscreen");
  qputenv("PIPEWIRE_REMOTE", "qsstv-test-no-such-server");
  qputenv("PULSE_SERVER", "unix:/nonexistent/qsstv-test");
  QCoreApplication::setOrganizationName("qsstv-app-test");
  QCoreApplication::setApplicationName("qsstv-app-test");
  QApplication app(argc, argv);
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, scratch + "/settings");
  {
    QSettings qs;
    qs.setValue("update/asked", true);
    qs.setValue("update/autoCheck", false);
    qs.setValue("appimage/integrationAsked", true);
  }

  const int port = QString(argv[3]).toInt();
  QProcess rigctld;
  rigctld.setStandardOutputFile(QProcess::nullDevice());
  rigctld.setStandardErrorFile(QProcess::nullDevice());
  rigctld.start(argv[2], {"-m", "1", "-T", "127.0.0.1", "-t", QString::number(port)});
  if (!rigctld.waitForStarted()) { printf("rigctld did not start\n"); return 2; }
  server = &rigctld;
  QThread::msleep(700);

  globalInit();
  mainWindowPtr = new mainWindow;
  QTest::qWait(300);
  mainWindowPtr->init();
  mainWindowPtr->hide();
  mainWindowPtr->startRunning(false);
  QTest::qWait(300);

  // the longest time the event loop stood still since the last reset
  QElapsedTimer beat; beat.start();
  qint64 worst = 0;
  QTimer heart;
  QObject::connect(&heart, &QTimer::timeout, [&] { worst = qMax(worst, beat.restart()); });
  heart.start(20);
  auto reset = [&] { beat.restart(); worst = 0; };

  rigConfig *page = configDialogPtr->findChild<rigConfig *>("catWidget");
  QPushButton *restart = page ? page->findChild<QPushButton *>("restartPushButton") : nullptr;
  QLabel *display = mainWindowPtr->findChild<QLabel *>("freqDisplay");
  check(page && restart && display, "the CAT page, its Restart button and the frequency display exist");
  if (!(page && restart && display)) finish();

  relay between;
  check(between.start(port + 1, port), "a relay in front of rigctld");
  QString netEntry;
  {
    QComboBox cb;
    rigControllerPtr->getRadioList(&cb);
    for (int i = 0; i < cb.count(); i++) if (cb.itemText(i).endsWith(" Hamlib,NET rigctl")) netEntry = cb.itemText(i);
  }
  scatParams *cp = rigControllerPtr->params();
  cp->enableCAT = true;
  cp->radioModel = netEntry;
  cp->serialPort = QString("127.0.0.1:%1").arg(port);
  cp->handshake = "Default";
  cp->pttType = RIG_PTT_RIG;
  cp->enableSerialPTT = cp->enableCM108PTT = cp->enableXMLRPC = false;
  page->setParams();

  // what the radio itself says (only asked while it is not frozen)
  auto ask = [&](const char *command) -> QString {
    QTcpSocket s;
    s.connectToHost("127.0.0.1", port);
    if (!s.waitForConnected(2000)) return "no connection";
    s.write(command);
    s.waitForReadyRead(2000);
    return QString::fromLatin1(s.readAll()).trimmed();
  };
  auto wait = [](std::function<bool()> f, int ms) { return QTest::qWaitFor(f, ms); };
  const QString original = restart->text();

  printf("== a radio that answers\n");
  qint64 t = timed([&] { QTest::mouseClick(restart, Qt::LeftButton); });
  check(t < 200 && !restart->isEnabled() && restart->text() != original, QString("Restart CAT returns at once (%1 ms), the button says %2").arg(t).arg(restart->text()));
  bool ok = wait([&] { return restart->isEnabled(); }, 10000);
  check(ok && restart->styleSheet().contains("green") && restart->text() == original, "then it turns green");
  ask("F 14230000\n");
  ok = wait([&] { return display->text() == "14.230000"; }, 5000);
  check(ok, "the frequency follows the radio: " + display->text());
  t = timed([&] { rigControllerPtr->activatePTT(true); });
  check(t < 500 && boxes().isEmpty() && ask("t\n") == "1", QString("PTT on keys the radio before it returns (%1 ms)").arg(t));
  rigControllerPtr->activatePTT(false);
  check(wait([&] { return rigControllerPtr->idle() && ask("t\n") == "0"; }, 3000), "PTT off releases it");

  printf("\n== the radio stops answering\n");
  freeze();
  reset();
  check(wait([&] { return display->text() == "No Rig"; }, 40000), "the frequency display says No Rig");
  check(worst < 400, QString("and the window never stood still (longest %1 ms)").arg(worst));
  t = timed([&] { rigControllerPtr->activatePTT(true); });
  QTest::qWait(100);
  check(t >= 1900 && t < 2600, QString("PTT on waits 2 s for the radio and gives up (%1 ms)").arg(t));
  check(boxText().contains("has not answered"), "a box says so: " + boxText().section('\n', 0, 0));
  closeBoxes();
  t = timed([&] { rigControllerPtr->activatePTT(false); });
  check(t < 100, QString("PTT off does not wait (%1 ms)").arg(t));
  reset();
  t = timed([&] { QTest::mouseClick(restart, Qt::LeftButton); });
  QTest::qWait(3000);
  check(t < 200 && restart->text() != original && worst < 400, QString("Restart CAT on a silent radio: the window goes on (longest %1 ms)").arg(worst));
  QElapsedTimer red; red.start();
  ok = wait([&] { return restart->isEnabled(); }, 240000);
  check(ok && restart->styleSheet().contains("red") && !restart->toolTip().isEmpty(),
        QString("the button turns red in the end (%1 s): %2").arg((red.elapsed() + 3000) / 1000).arg(restart->toolTip()));
  check(worst < 400, QString("the window never stood still (longest %1 ms)").arg(worst));
  thaw();
  QTest::mouseClick(restart, Qt::LeftButton);
  ok = wait([&] { return restart->isEnabled(); }, 30000);
  check(ok && restart->styleSheet().contains("green"), "back again: Restart CAT turns green");
  ok = wait([&] { return rigControllerPtr->idle() && ask("t\n") == "0"; }, 30000);
  check(ok, "the radio is not left keyed");

  printf("\n== a short silence: the radio is keyed late, and released\n");
  freeze();
  QTimer::singleShot(3500, [] { thaw(); });
  rigControllerPtr->activatePTT(true);
  closeBoxes();
  check(wait([&] { return rigControllerPtr->idle(); }, 30000) && ask("t\n") == "1", "the late PTT on arrives");
  rigControllerPtr->activatePTT(false);
  check(wait([&] { return rigControllerPtr->idle() && ask("t\n") == "0"; }, 30000), "and PTT off releases it");

  printf("\n== the frequency comes back by itself\n");
  freeze();
  check(wait([&] { return display->text() == "No Rig"; }, 40000), "No Rig while it is silent");
  thaw();
  ask("F 7171000\n");
  reset();
  ok = wait([&] { return display->text() == "7.171000"; }, rigControl::retryMs + 40000);
  check(ok, "shown again without Restart CAT: " + display->text());

  printf("\n== a PTT off that is lost is sent again by the next connection\n");
  cp->serialPort = QString("127.0.0.1:%1").arg(port + 1);
  page->setParams();
  QTest::mouseClick(restart, Qt::LeftButton);
  ok = wait([&] { return restart->isEnabled(); }, 30000);
  rigControllerPtr->activatePTT(true);
  check(ok && ask("t\n") == "1", "keyed through the relay");
  between.lose = true;
  rigControllerPtr->activatePTT(false);
  QElapsedTimer lost; lost.start();
  ok = wait([&] { return !boxes().isEmpty(); }, 180000);
  check(ok && boxText().contains("setPTT") && ask("t\n") == "1",
        QString("the PTT off is tried to the end, then reported (%1 s); the radio is still keyed").arg(lost.elapsed() / 1000));
  closeBoxes();
  between.lose = false;
  ok = wait([&] { return ask("t\n") == "0"; }, 180000);
  check(ok, "heard from again: the radio is released without Restart CAT");

  printf("\n== a lost PTT off, and a Restart CAT that fails: the program keeps trying\n");
  QTest::qWait(rigControl::retryMs);   // the resend above is over
  rigControllerPtr->activatePTT(true);
  check(ask("t\n") == "1", "keyed again");
  between.lose = true;
  rigControllerPtr->activatePTT(false);
  QTest::qWait(1000);
  QTest::mouseClick(restart, Qt::LeftButton);
  ok = wait([&] { return restart->isEnabled(); }, 240000);
  check(ok && restart->styleSheet().contains("red") && ask("t\n") == "1", "Restart CAT fails, the radio is still keyed");
  closeBoxes();
  between.lose = false;
  red.start();
  ok = wait([&] { return ask("t\n") == "0"; }, 120000);
  check(ok, QString("the radio is reached again and released, nothing clicked (%1 s)").arg(red.elapsed() / 1000));
  closeBoxes();

  printf("\n== the connection breaks while keyed (rigctld restarted): a new one releases the radio\n");
  ok = wait([&] { return rigControllerPtr->idle() && display->text() == "7.171000"; }, 120000);
  rigControllerPtr->activatePTT(true);
  check(ok && ask("t\n") == "1", "keyed again");
  between.cut();
  const int reportsBefore = catReports();
  rigControllerPtr->activatePTT(false);
  check(ask("t\n") == "1", "the PTT off could not be sent over the dead connection");
  red.start();
  ok = wait([&] { return ask("t\n") == "0"; }, 120000);
  check(ok, QString("released over a new connection, nothing clicked (%1 s)").arg(red.elapsed() / 1000));
  QTest::qWait(rigControl::retryMs + 3000);
  check(catReports() == reportsBefore + 1, QString("the failure is reported once (%1 times)").arg(catReports() - reportsBefore));
  closeBoxes();

  printf("\n== PTT type None: nothing is sent, nothing is waited for\n");
  cp->pttType = RIG_PTT_NONE;
  page->setParams();
  QTest::mouseClick(restart, Qt::LeftButton);
  ok = wait([&] { return restart->isEnabled(); }, 30000);
  t = timed([&] { rigControllerPtr->activatePTT(true); });
  rigControllerPtr->activatePTT(false);
  QTest::qWait(1000);
  check(ok && t < 100 && boxes().isEmpty() && ask("t\n") == "0", "no box and no wait: " + boxText().section('\n', 0, 0));
  cp->pttType = RIG_PTT_RIG;
  page->setParams();
  QTest::mouseClick(restart, Qt::LeftButton);
  ok = wait([&] { return restart->isEnabled(); }, 30000);
  check(ok, "back to CAT PTT");

  printf("\n== quitting while the radio is silent and keyed\n");
  rigControllerPtr->activatePTT(true);
  freeze();
  rigControllerPtr->activatePTT(false);
  t = timed([&] { mainWindowPtr->shutdown(false); });
  check(t < 16000, QString("quitting does not hang (%1 ms)").arg(t));
  thaw();
  finish();
}
