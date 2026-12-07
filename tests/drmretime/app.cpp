// Asking for the transmission time while a DRM picture is being sent (issue #229), in the REAL application objects, offscreen:
//   app <scratch-dir>
//   The Transmit tab works the time out by setting the DRM transmitter up again (calcTxTime -> initDRMImage). Done while the
//   transmitter runs, that stopped the transmission a frame later, the closing text was still sent: a GPS position, a place lookup
//   or a box that lost the focus asks for the time (txWidget::slotGetParams -> updateTxTime). The transmission is written to a
//   wav file (like --encode); it must be as long as the time it announced, with the time asked for twice on the way.
// Built and run by tests/drmretime/app.sh against an existing build-cmake tree (it links the application's object files).
#include <QtTest>
#include <QtWidgets>
#include <QDir>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
#define private public
#include "txwidget.h"
#undef private
#include "appglobal.h"
#include "dispatcher.h"
#include "mainwindow.h"
#include "soundbase.h"
#include "txfunctions.h"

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
  _exit(failed ? 1 : 0);   // no destructors, no closeEvent: nothing is saved here
}

static bool waitFor(std::function<bool()> f, int ms)
{
  QElapsedTimer t; t.start();
  while (t.elapsed() < ms) { if (f()) return true; QTest::qWait(5); }
  return f();
}

// seconds of audio in the wav file the transmitter writes (16 bit, 2 channels, 48 kHz, a 44 byte header)
static double wavSeconds(const QString &fn) { return (QFileInfo(fn).size() - 44) / 4.0 / 48000.0; }

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IOLBF, 0);
  if (argc < 2) return 2;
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
  globalInit();
  mainWindowPtr = new mainWindow;
  QTest::qWait(300);
  mainWindowPtr->init();
  mainWindowPtr->hide();
  QTest::qWait(300);
  mainWindowPtr->switchMode(TRXDRM);
  check(transmissionModeIndex == TRXDRM, "(DRM mode)");
  mainWindowPtr->startRunning(false);   // no sound card receiver: the transmitter writes a file
  QTest::qWait(300);

  // a picture that does not compress to nothing: noise on a gradient, 16 kB of JPEG 2000 is a transmission of about two minutes
  QImage img(320, 240, QImage::Format_RGB32);
  srand(7);
  for (int y = 0; y < img.height(); y++)
    for (int x = 0; x < img.width(); x++)
      img.setPixel(x, y, qRgb((x * 255 / 319 + rand() % 60) & 255, (y * 255 / 239 + rand() % 60) & 255, ((x + y) * 255 / 560 + rand() % 60) & 255));
  drmTxParams prm = drmParams;
  prm.robMode = 0;       // A
  prm.qam = 0;           // 4-QAM
  prm.protection = 0;    // high
  prm.interleaver = 1;   // short
  prm.reedSolomon = 0;
  const QString wav = scratch + "/drm.wav";
  soundBase::txFileName = wav;
  bool failedToEncode = false;
  QObject::connect(txWidgetPtr, &txWidget::calibrationTxFailed, &app, [&](const QString &) { failedToEncode = true; });
  bool finished = false;
  QObject::connect(txWidgetPtr, &txWidget::calibrationTxFinished, &app, [&]() { finished = true; }, Qt::QueuedConnection);
  check(txWidgetPtr->sendDrmTestImage(prm, img, 16000, -1), "the DRM picture is handed to the transmitter");

  waitFor([&] { return txWidgetPtr->functionsPtr()->getTXState() == txFunctions::TXSENDDRM; }, 60000);
  check(txWidgetPtr->functionsPtr()->getTXState() == txFunctions::TXSENDDRM, "the DRM picture is being sent");
  check(waitFor([&] { return QFileInfo(wav).size() > 3000000; }, 60000), "about 15 s of it are out");
  const double early = wavSeconds(wav);

  // what a GPS position, a place lookup or a box that lost the focus does, twice: the time is asked for again
  const int t1 = txWidgetPtr->functionsPtr()->calcTxTime(false, 0);
  txWidgetPtr->updateTxTime();
  QTest::qWait(50);
  check(txWidgetPtr->functionsPtr()->getTXState() == txFunctions::TXSENDDRM, "asking for the time during the transmission does not end it");
  const int t2 = txWidgetPtr->functionsPtr()->calcTxTime(false, 0);
  check(t1 > 60 && t1 == t2, QString("it still says the same time (%1 s, %2 s)").arg(t1).arg(t2));

  check(waitFor([&] { return finished || failedToEncode; }, 240000) && !failedToEncode, "the transmission ends");
  check(waitFor([&] { return !txWidgetPtr->functionsPtr()->txBusy(); }, 10000), "(the transmitter is idle again)");
  const double total = wavSeconds(wav);
  printf("  .. the time asked for during the transmission: %d s; audio after the first check: %.1f s, in the end: %.1f s\n", t1, early, total);
  // the announced time counts the picture; the audio also has the two waterfall texts, so it is never shorter
  check(total >= t1 - 2, QString("the audio is as long as the time announced (%1 s of %2 s)").arg(total, 0, 'f', 1).arg(t1));

  finish();
}
