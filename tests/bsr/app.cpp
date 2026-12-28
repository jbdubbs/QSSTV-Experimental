// "Fix File" from end to end (issue #255), in the REAL application objects, offscreen:
//   app <scratch-dir>
//   A 4-QAM DRM picture is sent to a wav file and received with two gaps in it; a repair request (BSR) is sent for it, in both forms; the
//   sender hears the request, is asked, sends the missing segments, and the picture becomes complete. One program plays both stations: what
//   it has sent is in its transmit list, what it has received in its receive list, as on two computers.
// Built and run by tests/bsr/app.sh against an existing build-cmake tree (it links the application's object files).
#include <QtTest>
#include <QtWidgets>
#include <QDir>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
#define private public
#include "txwidget.h"
#include "txfunctions.h"
#include "drmtx.h"
#undef private
#include "appglobal.h"
#include "dispatcher.h"
#include "mainwindow.h"
#include "soundbase.h"
#include "filedecoder.h"
#include "sourcedecoder.h"
#include "drmrx.h"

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
  while (t.elapsed() < ms) { if (f()) return true; QTest::qWait(10); }
  return f();
}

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

  // the dialogs and boxes that appear, and what is done with them
  QString requestButton = "compatiblePushButton", fixButton = "fixPushButton";
  int fixAsked = 0;
  QStringList boxes;
  QTimer clicker;
  QObject::connect(&clicker, &QTimer::timeout, [&] {
    QWidget *w = QApplication::activeModalWidget();
    if (!w) return;
    const QString cls = w->metaObject()->className();
    if (cls == "bsrForm") w->findChild<QPushButton *>(requestButton)->click();
    else if (cls == "fixForm") { fixAsked++; w->findChild<QPushButton *>(fixButton)->click(); }
    else if (auto *m = qobject_cast<QMessageBox *>(w)) { boxes << m->text(); m->accept(); }
  });
  clicker.start(100);
  auto boxesSaying = [&](const char *text) {
    int n = 0;
    for (const QString &b : std::as_const(boxes)) n += b.contains(text);
    for (QWidget *w : QApplication::topLevelWidgets())   // the receiver's boxes are not modal and go away by themselves
      if (auto *m = qobject_cast<QMessageBox *>(w)) n += m->isVisible() && m->text().contains(text);
    return n;
  };
  auto txIdle = [&] { return !txWidgetPtr->functionsPtr()->txBusy(); };
  auto receive = [&](const QString &fn) {
    fileDecoderPtr->decodeFiles(QStringList() << fn);
    waitFor([&] { return fileDecoderPtr->isActive(); }, 3000);
    waitFor([&] { return !fileDecoderPtr->isActive(); }, 180000);
    QTest::qWait(1500);
    waitFor(txIdle, 180000);   // the repair goes out from inside the reception of the request
  };

  // 1. the picture is sent
  QImage img(320, 240, QImage::Format_RGB32);
  srand(7);
  for (int y = 0; y < img.height(); y++)
    for (int x = 0; x < img.width(); x++)
      img.setPixel(x, y, qRgb((x * 255 / 319 + rand() % 60) & 255, (y * 255 / 239 + rand() % 60) & 255, ((x + y) * 255 / 560 + rand() % 60) & 255));
  drmTxParams prm = drmParams;
  prm.robMode = 1;       // B
  prm.qam = 0;           // 4-QAM: the one a mix-up of the QAM numbers turns into 64-QAM
  prm.protection = 0;    // high
  prm.interleaver = 1;   // short
  prm.reedSolomon = 0;
  prm.callsign = "N0CALL";
  const QString sent = scratch + "/sent.wav";
  soundBase::txFileName = sent;
  bool done = false, encodeFailed = false;
  QObject::connect(txWidgetPtr, &txWidget::calibrationTxFinished, &app, [&] { done = true; }, Qt::QueuedConnection);
  QObject::connect(txWidgetPtr, &txWidget::calibrationTxFailed, &app, [&](const QString &) { encodeFailed = true; });
  check(txWidgetPtr->sendDrmTestImage(prm, img, 12000, -1), "the DRM picture is handed to the transmitter");
  check(waitFor([&] { return done || encodeFailed; }, 240000) && done && waitFor(txIdle, 10000), "it is sent");

  // 2. and received with two gaps in it
  const QString holes = scratch + "/holes.wav";
  {
    QFile in(sent);
    if (!in.open(QIODevice::ReadOnly)) finish();
    QByteArray d = in.readAll();
    const int n = d.size() - 44;
    for (int at : {30, 62})   // percent of the transmission
      memset(d.data() + 44 + (n / 4 * at / 100) * 4, 0, (n / 4 * 8 / 100) * 4);
    QFile out(holes);
    if (!out.open(QIODevice::WriteOnly)) finish();
    out.write(d);
  }
  receive(holes);
  check(srcDecoder->getBSR()->size() == 1, "one picture is incomplete");
  if (srcDecoder->getBSR()->size() != 1) finish();
  transportBlock *block = srcDecoder->getBSR()->first().tbPtr;
  QList<unsigned short> missing;
  int gaps = 0;
  for (int i = 0; i < block->dataSegmentPtrList.count(); i++)
    if (!block->dataSegmentPtrList.at(i)->hasData()) { if (missing.isEmpty() || missing.last() != i - 1) gaps++; missing << i; }
  check(gaps >= 2 && missing.size() < block->totalSegments / 2,
        QString("%1 of %2 segments are missing, in %3 places").arg(missing.size()).arg(block->totalSegments).arg(gaps));

  // 3. the request, in both forms
  drmTx *tx = txWidgetPtr->functionsPtr()->drmTxPtr;
  QString request;
  for (const char *form : {"easypalPushButton", "compatiblePushButton"}) {
    requestButton = form;
    request = scratch + "/" + form + ".wav";
    soundBase::txFileName = request;
    txWidgetPtr->sendBSR();
    check(waitFor([&] { return txWidgetPtr->functionsPtr()->txBusy(); }, 5000) && waitFor(txIdle, 180000), QString("%1: the request is sent").arg(form));
    check(tx->drmTxParameters.qam == prm.qam, QString("%1: with the QAM of the picture (%2, sent %3)").arg(form).arg(prm.qam).arg(tx->drmTxParameters.qam));
    tx->processFIX(block->baBSR);
    check(fixBlockList == missing, QString("%1: it asks for the missing segments and no others (%2 asked)").arg(form).arg(fixBlockList.size()));
  }

  // 4. the sender hears it: asked, and the missing segments go out
  const QString repair = scratch + "/repair.wav";
  soundBase::txFileName = repair;
  boxes.clear();
  receive(request);   // its receiver is busy with the request, which must not matter
  check(fixAsked == 1, QString("the sender is asked whether to fix (asked %1 times)").arg(fixAsked));
  check(QFileInfo(repair).size() > 1000000, "the repair is sent");
  check(boxesSaying("already received") == 0, "no 'bsr.bin already received' from the repeats of the request");
  if (!QFileInfo::exists(repair)) finish();

  // 5. the picture is complete
  const QString name = block->fileName;
  receive(repair);
  check(srcDecoder->getBSR()->isEmpty() && QFileInfo::exists(scratch + "/data/QSSTV-Experimental/rx_drm/" + name), "the repair completes the picture");

  // 6. every station's first request has the same transport ID: one that comes later is asked about again, and only once, although its last
  //    blocks go out under the next ID
  QTest::qWait(BSR_REPEAT_GAP_MS + 500);
  fixButton = "cancelPushButton";
  soundBase::txFileName = scratch + "/not-sent.wav";
  receive(request);
  check(fixAsked == 2, QString("a later request with the same transport ID is asked about again (asked %1 times)").arg(fixAsked));
  check(!QFileInfo::exists(scratch + "/not-sent.wav"), "Cancel sends nothing");

  finish();
}
