// The live camera picture of WA8LMF Beacon Mode (#150) inside the REAL application objects (main window, TX tab, TX image viewer),
// offscreen and without a camera: frames are handed to the TX tab as the camera would, and the tab must show them under the template,
// leave the picture alone while one is being sent or waited for, and go live again afterwards:
//   app <scratch-dir> <fixtures-dir>
// Built and run by tests/beacon/app.sh against an existing build-cmake tree (it links the application's object files).
#include <QtTest>
#include <QtWidgets>
#include <cstdio>
#include <cstdlib>
// the beacon state machine and the viewer's buffers are private; the test steps them without a camera
#define private public
#include "appglobal.h"
#include "configparams.h"
#include "configdialog.h"
#include "dispatcher.h"
#include "editorsetup.h"
#include "gallerywidget.h"
#include "mainwindow.h"
#include "templatedoc.h"
#include "rigcontrol.h"
#include "sstvparam.h"
#include "txfunctions.h"
#include "drmtransmitter.h"
#include "ui_txwidget.h"
#include "ftpfunctions.h"
#include "beaconcapture.h"
#include "imageviewer.h"
#include "txwidget.h"
#undef private

static int passed = 0, failed = 0;
static void check(bool ok, const QString &what)
{
  printf("  %s %s\n", ok ? "ok  " : "FAIL", qPrintable(what));
  ok ? passed++ : failed++;
}

template <typename F> static bool waitFor(F cond, int ms = 6000)
{
  for (int t = 0; t < ms && !cond(); t += 50) QTest::qWait(50);
  return cond();
}

// a picture that is different for every seed
static QImage frame(int w, int h, int seed)
{
  QImage im(w, h, QImage::Format_RGB32);
  for (int y = 0; y < h; y++)
    {
      QRgb *line = reinterpret_cast<QRgb *>(im.scanLine(y));
      for (int x = 0; x < w; x++) line[x] = qRgb((x * 255 / w + seed * 40) & 255, (y * 255 / h + seed * 70) & 255, (seed * 90 + 30) & 255);
    }
  return im;
}

static bool same(const QImage &a, const QImage &b)
{
  return a.size() == b.size() && a.convertToFormat(QImage::Format_ARGB32) == b.convertToFormat(QImage::Format_ARGB32);
}

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IOLBF, 0);
  const QString scratch = argv[1], fixtures = argv[2];
  qputenv("HOME", scratch.toLocal8Bit());
  qputenv("XDG_CONFIG_HOME", (scratch + "/config").toLocal8Bit());
  qputenv("XDG_DATA_HOME", (scratch + "/data").toLocal8Bit());
  qputenv("QT_QPA_PLATFORM", "offscreen");
  // no sound server: a transmission must not play through the speakers or an audio interface of the rig, it finds no sound output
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
  mainWindowPtr->startRunning(false);   // no sound card receiver
  mainWindowPtr->show();
  QTest::qWait(300);
  int boxes = 0;
  QTimer closer;
  QObject::connect(&closer, &QTimer::timeout, [&] {
    if (QWidget *w = QApplication::activeModalWidget()) {boxes++; w->close();}
  });
  closer.start(100);

  txWidget *txw = txWidgetPtr;
  imageViewer *tx = txw->getImageViewerPtr();
  const QString templ = scratch + "/synthetic.templ";
  QFile::copy(fixtures + "/synthetic.templ", templ);

  printf("== the viewer shows a camera frame like a loaded picture (SSTV)\n");
  {
    transmissionModeIndex = TRXSSTV;
    const QImage f1 = frame(640, 480, 1), f2 = frame(640, 480, 2);
    tx->setParam(templ, false, 320, 256);
    tx->openImage(f1);
    tx->applyTemplate();
    const QImage plain = *tx->getDisplayedImage();
    check(plain.size() == QSize(320, 256), "without a template the picture is framed to the mode size");
    check(tx->setLiveFrame(f1) && same(*tx->getDisplayedImage(), plain), "a live frame is rendered the same way");
    check(tx->setLiveFrame(f2) && !same(*tx->getDisplayedImage(), plain), "and the next frame replaces it");

    tx->setParam(templ, true, 320, 256);
    tx->openImage(f1);
    tx->applyTemplate();
    const QImage templated = *tx->getDisplayedImage();
    check(!same(templated, plain), "(the template changes the picture)");
    check(tx->setLiveFrame(f1) && same(*tx->getDisplayedImage(), templated), "with the template on, a live frame is exactly what applyTemplate() makes of it");
    check(same(*tx->getImagePtr(), f1) && tx->getFilename().isEmpty(), "the frame is the source picture and no file is left behind");
    check(tx->compressedImageData.isEmpty(), "nothing is encoded");

    tx->setGrid(2, 1);
    check(!tx->setLiveFrame(f2), "a grid takes no live frame");
    tx->setGrid(1, 1);
    check(!tx->setLiveFrame(QImage()), "nor does a null frame");
  }

  printf("\n== DRM: the template is shown, the picture is not encoded\n");
  {
    transmissionModeIndex = TRXDRM;
    const QImage f1 = frame(1280, 720, 3);
    tx->setParam(templ, true, 0, 0);
    tx->openImage(f1);
    QElapsedTimer t;
    t.start();
    check(tx->setLiveFrame(f1), "a 1280x720 frame is accepted");
    const qint64 ms = t.elapsed();
    check(tx->getDisplayedImage()->size() == f1.size() && !same(*tx->getDisplayedImage(), f1), "shown full size with the template over it");
    check(tx->compressedImageData.isEmpty() && !tx->encodePending(), "and not encoded");
    check(ms < 400, QString("in time for a live picture (%1 ms)").arg(ms));
    transmissionModeIndex = TRXSSTV;
    tx->setParam(templ, true, 320, 256);
  }

  printf("\n== the TX tab: when the live picture may replace the Transmit picture\n");
  {
    // the main tabs: the page that holds the TX tab is selected
    QTabWidget *tabs = mainWindowPtr->findChild<QTabWidget *>("maintabWidget");
    auto showTx = [&] {
      for (int i = 0; tabs && i < tabs->count(); i++)
        if (tabs->widget(i) == txw || tabs->widget(i)->isAncestorOf(txw)) tabs->setCurrentIndex(i);
      QTest::qWait(100);
    };
    showTx();
    check(txw->isVisible(), "the TX tab is showing");
    txw->beaconRunning = true;
    txw->livePaused = false;
    txw->txLocked = false;
    const QImage mine = frame(640, 480, 5), a = frame(640, 480, 6), b = frame(640, 480, 7);
    tx->openImage(mine);
    txw->liveKey = tx->getImagePtr()->cacheKey();
    txw->slotBeaconLive(a);
    check(same(*tx->getImagePtr(), a), "a frame replaces the picture the beacon loaded");
    txw->slotBeaconLive(b);
    check(same(*tx->getImagePtr(), b), "and each next frame the one before");

    // template, mode and size changes re-render the live picture, they do not make the user's picture of it
    txw->applyTemplate();
    txw->slotGetParams();
    txw->slotBeaconLive(a);
    check(same(*tx->getImagePtr(), a) && !txw->livePaused, "changes on the tab do not stop it");

    // a picture loaded by the user stays
    const QImage user = frame(640, 480, 8);
    tx->openImage(user);
    txw->slotBeaconLive(b);
    check(same(*tx->getImagePtr(), user) && txw->livePaused, "a picture the user loads stays");
    txw->slotBeaconLive(a);
    check(same(*tx->getImagePtr(), user), "(and keeps staying)");
    txw->enableButtons(true);
    txw->slotBeaconLive(a);
    check(same(*tx->getImagePtr(), a) && !txw->livePaused, "until a transmission is over: the live picture comes back");

    // a picture on its way to the air
    txw->enableButtons(false);
    check(txw->txLocked, "prepareTx() locks the controls ...");
    txw->slotBeaconLive(b);
    check(same(*tx->getImagePtr(), a), "... and the picture does not change");
    txw->enableButtons(true);
    txw->slotBeaconLive(b);
    check(same(*tx->getImagePtr(), b), "the transmission is over: live again");

    // the camera converts frames often only while somebody can see them, also while an error is showing in the status bar
    txw->beaconError = "not sent";
    txw->enableButtons(false);
    txw->slotBeaconTick();
    check(!txw->beaconCap.previewWanted, "no frames are converted often while a picture is on its way");
    txw->enableButtons(true);
    check(txw->beaconCap.previewWanted, "and they are again when it is over");
    txw->beaconError.clear();
    txw->slotBeaconLive(b);

    const struct {const char *name; bool *flag;} blockers[] = {
      {"a beacon picture on its way", &txw->beaconPending},
      {"a calibration transmission", &txw->calTxActive},
    };
    for (const auto &bl : blockers)
      {
        *bl.flag = true;
        txw->slotBeaconLive(a);
        const bool kept = same(*tx->getImagePtr(), b);
        *bl.flag = false;
        txw->slotBeaconLive(a);
        check(kept && same(*tx->getImagePtr(), a), QString("%1: the picture stays, then goes on").arg(bl.name));
        txw->slotBeaconLive(b);
      }

    txw->beaconRunning = false;
    txw->slotBeaconLive(a);
    check(same(*tx->getImagePtr(), b), "without the beacon there is no live picture");
    txw->beaconRunning = true;

    mainWindowPtr->hide();
    QTest::qWait(100);
    txw->slotBeaconLive(a);
    check(same(*tx->getImagePtr(), b), "nothing is rendered while the tab is not showing");
    mainWindowPtr->show();
    showTx();
    txw->slotBeaconLive(a);
    check(same(*tx->getImagePtr(), a), "and it goes on when it is");
    txw->beaconRunning = false;
  }

  printf("\n== a beacon picture that cannot be sent gives the live picture back\n");
  {
    // the sound output is gone (see the environment above): the transmitter cannot start after the picture was prepared
    txw->beaconRunning = true;
    txw->beaconMinutes = 5;
    txw->beaconHold = false;
    txw->beaconError.clear();
    txw->livePaused = false;
    const QImage cam = frame(640, 480, 9), next = frame(640, 480, 10);
    txw->slotBeaconFrame(cam);
    check(txw->beaconPending || txw->txLocked || !txw->beaconError.isEmpty(), "the picture is committed (prepared, or refused)");
    check(waitFor([&] {return !txw->beaconPending && !txw->txLocked;}, 15000), "when it cannot be sent, the tab is not left locked");
    txw->slotBeaconLive(next);
    check(same(*tx->getImagePtr(), next), "and the live picture goes on: " + txw->beaconError);
    txw->stopBeacon();
  }

  printf("\n== the timer with no camera\n");
  {
    txw->beaconRunning = true;
    txw->beaconMinutes = 5;
    txw->beaconHold = false;
    txw->beaconPending = false;
    txw->beaconError.clear();
    txw->slotBeaconTimer();
    check(txw->beaconError.contains("camera") && txw->beaconTimer.isActive(), "says that the camera gave no picture and tries again in 30 s: " + txw->beaconError);
    txw->stopBeacon();
  }

  printf("\n== pause, resume and send now (#169)\n");
  {
    QString shown;
    bool shownError = false;
    const QMetaObject::Connection shownConnection = QObject::connect(txw, &txWidget::beaconCountdownChanged, [&](const QString &t, bool e) {shown = t; shownError = e;});
    txw->stopBeacon();
    check(txw->ui->beaconPauseToolButton->isHidden() && txw->ui->beaconNowToolButton->isHidden(), "the two buttons are hidden while there is no beacon");
    txw->beaconRunning = true;
    txw->beaconMinutes = 5;
    txw->beaconHold = false;
    txw->beaconPending = false;
    txw->beaconPaused = false;
    txw->beaconError.clear();
    txw->beaconCameraProblem.clear();
    txw->updateBeaconUi();
    check(!txw->ui->beaconPauseToolButton->isHidden() && !txw->ui->beaconNowToolButton->isHidden(), "and shown while it runs");
    txw->beaconTimer.start(60000);
    QTest::qWait(1100);
    txw->slotBeaconPause();
    check(txw->beaconPaused && !txw->beaconTimer.isActive(), "Pause stops the timer");
    check(txw->beaconPausedLeft > 50000 && txw->beaconPausedLeft < 60000, QString("and keeps what was left (%1 ms)").arg(txw->beaconPausedLeft));
    check(shown.contains("paused") && !shownError, "the status bar says so: " + shown);
    check(txw->ui->beaconPauseToolButton->toolTip().contains("Resume"), "the button turns into Resume");
    const int left = txw->beaconPausedLeft;
    QTest::qWait(300);
    check(txw->beaconPausedLeft == left, "the time does not run down while paused");

    // nothing may start the timer while paused: a failed attempt (no camera here) keeps its 30 s retry for Resume
    txw->slotBeaconTimer();
    check(txw->beaconError.contains("camera") && !txw->beaconTimer.isActive() && txw->beaconPausedLeft == 30000, "a failed attempt while paused does not start the timer");
    txw->slotBeaconTick();
    check(shown.contains("paused") && !shownError, "and the paused text stays on show");
    txw->beaconCameraProblem = "camera lost";
    txw->slotBeaconTick();
    check(shownError && shown.contains("camera lost"), "a camera problem is shown in place of it");
    txw->beaconCameraProblem.clear();

    txw->slotBeaconPause();
    check(!txw->beaconPaused && txw->beaconTimer.isActive(), "Resume starts the timer");
    check(txw->beaconTimer.remainingTime() > 28000 && txw->beaconTimer.remainingTime() <= 31000, QString("with the time that was left (%1 ms)").arg(txw->beaconTimer.remainingTime()));
    check(txw->ui->beaconPauseToolButton->toolTip().contains("Pause"), "the button is Pause again");

    // Send now
    txw->beaconPending = true;
    txw->beaconError.clear();
    txw->slotBeaconSendNow();
    check(txw->beaconError.isEmpty() && txw->beaconTimer.isActive(), "Send now does nothing while a picture is on its way");
    txw->beaconPending = false;
    txw->slotBeaconSendNow();
    check(txw->beaconError.contains("camera"), "Send now takes the checks of a scheduled picture: " + txw->beaconError);
    check(txw->beaconTimer.isActive() && txw->beaconTimer.remainingTime() > 28000, "a failed one tries again in 30 s");

    txw->slotBeaconPause();
    txw->beaconError.clear();
    txw->slotBeaconSendNow();
    check(txw->beaconPaused && !txw->beaconTimer.isActive(), "Send now while paused leaves it paused");
    check(txw->beaconPausedLeft == 30000, "with the time of the retry for Resume");

    // a picture that was sent: the interval is armed again, in the paused state too
    txw->beaconRestartInterval();
    check(txw->beaconPaused && !txw->beaconTimer.isActive() && txw->beaconPausedLeft == 300000, "an interval started while paused is kept for Resume");

    txw->stopBeacon();
    check(!txw->beaconPaused && !txw->beaconTimer.isActive(), "stopping the beacon ends the pause");
    check(txw->ui->beaconPauseToolButton->isHidden() && txw->ui->beaconNowToolButton->isHidden(), "and hides the buttons");
    check(shown.isEmpty(), "and clears the status bar");
    QObject::disconnect(shownConnection);   // the lambda holds this block's variables
  }

  printf("\n== the Beacon button, apart from the camera (#160): the picture on the tab\n");
  {
    txw->stopBeacon();
    check(txw->ui->beaconToolButton->toolTip() == "WA8LMF Beacon Mode" && txw->ui->snapshotToolButton->toolTip() == "Camera picture", "the Beacon button and the camera button are two buttons");
    // a picture of the user's own on the tab: the live picture of an earlier section is the last thing there
    check(tx->hasValidImage(), "there is a picture on the tab");
    const QImage mine = *tx->getImagePtr();
    txw->startBeacon(5, false);
    check(txw->beaconRunning && !txw->beaconUsesCamera && txw->beaconHold, "starts, not on the camera");
    check(!txw->beaconCap.isRunning(), "the camera stays off");
    check(txw->beaconTimer.isActive() && txw->beaconTimer.remainingTime() > 3000 && txw->beaconTimer.remainingTime() <= 12000, QString("the first picture is about 10 s away (%1 ms, active %2)").arg(txw->beaconTimer.remainingTime()).arg(txw->beaconTimer.isActive()));
    check(txw->ui->beaconToolButton->toolTip().contains("picture") && txw->ui->beaconToolButton->toolTip().contains("5 min"), "the button says what runs: " + txw->ui->beaconToolButton->toolTip());
    check(!txw->ui->beaconPauseToolButton->isHidden() && !txw->ui->beaconNowToolButton->isHidden(), "Pause and Send now are there");
    check(txw->ui->snapshotToolButton->toolTip() == "Camera picture", "the camera button is not the beacon's");
    check(!txw->liveAllowed(), "no live picture");
    txw->slotBeaconLive(frame(640, 480, 30));
    check(same(*tx->getImagePtr(), mine), "a camera frame does not replace the picture");
    // the picture goes out when the hold is over, with whatever the tab has then
    txw->beaconTimer.stop();
    txw->beaconError.clear();
    txw->slotBeaconTimer();
    check(!txw->beaconHold, "the first picture is taken");
    check(txw->beaconPending || txw->txLocked || !txw->beaconError.isEmpty(), "and committed (prepared, or refused)");
    check(!txw->beaconError.contains("camera"), "the camera is not asked: " + txw->beaconError);
    check(waitFor([&] {return !txw->beaconPending && !txw->txLocked;}, 15000), "the tab is not left locked when it cannot be sent");
    check(txw->beaconTimer.isActive() && txw->beaconTimer.remainingTime() > 28000, "and the next try is armed");
    // the interval picture: no hold, the same path
    txw->beaconTimer.stop();
    txw->beaconError.clear();
    txw->beaconPending = false;
    txw->slotBeaconSendNow();
    check(!txw->beaconError.contains("camera") && (txw->beaconPending || txw->txLocked || !txw->beaconError.isEmpty()), "Send now sends the picture too");
    waitFor([&] {return !txw->beaconPending && !txw->txLocked;}, 15000);
    txw->stopBeacon();
    check(txw->ui->beaconToolButton->toolTip() == "WA8LMF Beacon Mode" && txw->ui->beaconPauseToolButton->isHidden(), "stopping puts the button and the toolbar back");
    // the camera again: the preview is allowed
    txw->startBeacon(3, true);
    check(txw->beaconRunning && txw->beaconUsesCamera && txw->beaconCap.isRunning(), "with the camera it starts the camera");
    check(txw->ui->beaconToolButton->toolTip().contains("webcam"), "and says so");
    txw->stopBeacon();
    check(!txw->beaconCap.isRunning(), "stopping switches it off");
  }

  printf("\n%d passed, %d failed\n", passed, failed);
  return failed ? 1 : 0;
}
