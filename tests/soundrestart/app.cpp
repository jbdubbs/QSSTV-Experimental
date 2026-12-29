// A sound device restart that is asked for while one is still in progress (issue #256), in the REAL application objects,
// offscreen. mainWindow::restartSound() processes events while it waits for the old sound thread, so a second request can
// arrive in the middle of it: it must run afterwards, not inside it (that ended in "QThread: Destroyed while thread is
// still running").
//   app <scratch-dir>          no sound server: each restart that runs ends in the "Soundcard error" box, which counts them
//   app <scratch-dir> real     the computer's sound server: the receiver must be running again after the restarts
// Built and run by tests/soundrestart/app.sh against an existing build-cmake tree (it links the application's object files).
#include <QtTest>
#include <QtWidgets>
#include <cstdio>
#include <unistd.h>
#include "appglobal.h"
#include "rxfunctions.h"
#include "rxwidget.h"
#include "soundbase.h"
#include "txwidget.h"
// restartSound() and what it remembers are private; the test reads them
#define private public
#include "mainwindow.h"
#undef private

static int passed = 0, failed = 0;
static void check(bool ok, const QString &what)
{
  printf("  %s %s\n", ok ? "ok  " : "FAIL", qPrintable(what));
  ok ? passed++ : failed++;
}

[[noreturn]] static void finish()
{
  printf("\n%d passed, %d failed\n", passed, failed);
  fflush(stdout);
  _exit(failed ? 1 : 0);
}

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IOLBF, 0);
  if (argc < 2) return 2;
  const QString scratch = argv[1];
  const bool real = argc > 2 && QString(argv[2]) == "real";
  qputenv("HOME", scratch.toLocal8Bit());
  qputenv("XDG_CONFIG_HOME", (scratch + "/config").toLocal8Bit());
  qputenv("XDG_DATA_HOME", (scratch + "/data").toLocal8Bit());
  qputenv("QT_QPA_PLATFORM", "offscreen");
  if (!real)
    {
      qputenv("PIPEWIRE_REMOTE", "qsstv-test-no-such-server");
      qputenv("PULSE_SERVER", "unix:/nonexistent/qsstv-test");
    }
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
  globalInit();
  mainWindowPtr = new mainWindow;
  QTest::qWait(300);
  mainWindowPtr->init();
  mainWindowPtr->hide();
  mainWindowPtr->startRunning(real);
  QTest::qWait(1000);

  // the error boxes are counted and closed; "whileBox" is run once, while the first of them is open
  int boxes = 0, depth = 0;
  QSet<QObject *> seen;
  std::function<void()> whileBox;
  QTimer closer;
  QObject::connect(&closer, &QTimer::timeout, [&]
    {
      int open = 0;
      QMessageBox *top = nullptr;
      const QWidgetList all = QApplication::topLevelWidgets();
      for (QWidget *w : all)
        if (QMessageBox *b = qobject_cast<QMessageBox *>(w))
          if (b->isVisible())
            {
              open++;
              if (!seen.contains(b)) {seen.insert(b); boxes++;}
              if (b == QApplication::activeModalWidget()) top = b;
            }
      depth = qMax(depth, open);
      if (!top) return;
      if (whileBox)
        {
          auto run = whileBox;
          whileBox = nullptr;
          run();
          QTest::qWait(300);   // a restart run inside the box would open a second one now
          return;
        }
      seen.remove(top);
      top->done(QMessageBox::Ok);
    });
  closer.start(50);
  auto settle = [&]
  {
    QElapsedTimer t;
    t.start();
    int last = -1;
    while (t.elapsed() < 30000)
      {
        QTest::qWait(1500);
        if (boxes == last && !QApplication::activeModalWidget()) break;
        last = boxes;
      }
  };
  auto ask = [] {QTimer::singleShot(0, mainWindowPtr, [] {mainWindowPtr->soundSettingsChanged();});};
  auto running = [] {return soundIOPtr && soundIOPtr->isRunning();};
  auto receiving = [] {return !rxWidgetPtr->functionsPtr()->isIdle();};

  if (real)
    {
      check(running() && receiving(), "(the receiver runs on the computer's sound device)");
      if (!receiving()) finish();
    }
  else mainWindowPtr->rxWantedActive = true;   // as if the receiver had been running when the device went away

  printf("\n== five requests at once\n");
  boxes = 0;
  soundBase *const before = soundIOPtr;
  for (int i = 0; i < 5; i++) ask();
  settle();
  check(running() && soundIOPtr != before, "the program is still there, with a new sound device and its thread running");
  if (real) check(receiving() && boxes == 0, QString("the receiver runs again (%1 error boxes)").arg(boxes));
  else
    {
      check(boxes == 2, QString("two restarts ran: the first, and one for all that was asked meanwhile (%1)").arg(boxes));
      check(mainWindowPtr->rxWantedActive, "the receiver is still to come back when a device works");
    }

  printf("\n== one request afterwards\n");
  boxes = 0;
  ask();
  settle();
  if (real) check(running() && receiving() && boxes == 0, "one restart, and the receiver runs");
  else check(running() && boxes == 1, QString("one restart, nothing left over (%1)").arg(boxes));

  if (!real)
    {
      printf("\n== a request while the error box is open\n");
      boxes = 0;
      depth = 0;
      whileBox = [] {mainWindowPtr->soundSettingsChanged();};
      ask();
      settle();
      check(running() && boxes == 2 && depth == 1, QString("it runs after the box, not inside it (%1 boxes, %2 at once)").arg(boxes).arg(depth));

      printf("\n== the receiver is asked for while a restart is running (Android: the microphone is allowed)\n");
      mainWindowPtr->rxWantedActive = false;
      boxes = 0;
      whileBox = [] {mainWindowPtr->rxWantedActive = true; mainWindowPtr->soundSettingsChanged();};
      ask();
      settle();
      check(boxes == 2 && mainWindowPtr->rxWantedActive, "the running restart does not forget it");
    }
  finish();
}
