// The DRM Quality slider and the resolution box (#219), in the REAL application objects (offscreen, throw-away HOME): the tables of
// utils/drmquality, then the TX viewer compressing a picture by quality step and resolution: sizes follow the steps, a fixed divisor
// gives exactly the size over n (also for a small picture), Auto Resolution fits a big picture to about 640x480 pixels, a grid ignores the
// box, and the byte target (the repeater, --encode --drm-size) still works and ends when a step is set.
//   app <scratch-dir> [ignored]     built and run by tests/drmquality/app.sh against an existing build-cmake tree
#include <QtTest>
#include <QtWidgets>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
// the viewer's compressed-data fields are private; the test reads them
#define private public
#include "appglobal.h"
#include "avifenc.h"
#include "drmquality.h"
#include "configparams.h"
#include "dispatcher.h"
#include "drmprofileconfig.h"
#include "gallerywidget.h"
#include "imageviewer.h"
#include "mainwindow.h"
#include "rxwidget.h"
#include "sstvparam.h"
#include "txfunctions.h"
#include "drmtransmitter.h"
#include "ui_txwidget.h"
#include "ftpfunctions.h"
#include "beaconcapture.h"
#include "txwidget.h"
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

static void pick(QComboBox *c, int i)
{
  c->setCurrentIndex(i);
  emit c->activated(i);   // what a click in the list does
}

template <typename F> static bool waitFor(F cond, int ms)
{
  for (int t = 0; t < ms && !cond(); t += 20) QTest::qWait(20);
  return cond();
}

static bool isJp2(const QByteArray &ba) {return ba.startsWith(QByteArray::fromHex("0000000c6a502020"));}

static QStringList leftovers(const QString &tmp) {return QDir(tmp).entryList(QStringList() << "qsstv-*", QDir::Files);}

// the longest time the event loop did not get a turn
struct Watchdog
{
  QTimer timer;
  QElapsedTimer clock;
  qint64 last = 0, maxGap = 0;
  Watchdog()
  {
    timer.setInterval(10);
    QObject::connect(&timer, &QTimer::timeout, [this]() {const qint64 n = clock.elapsed(); maxGap = qMax(maxGap, n - last); last = n;});
    clock.start();
    timer.start();
  }
  void reset() {last = clock.elapsed(); maxGap = 0;}
};

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IOLBF, 0);
  if (argc < 2) return 2;
  const QString scratch = argv[1];
  const QString tmp = scratch + "/tmp";
  QDir().mkpath(tmp);
  qputenv("HOME", scratch.toLocal8Bit());
  qputenv("TMPDIR", tmp.toLocal8Bit());   // QDir::tempPath(): the encoder's temp files are counted here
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
    QSettings qs;   // the first-run questions of the main window would block an offscreen run
    qs.setValue("update/asked", true);
    qs.setValue("update/autoCheck", false);
    qs.setValue("appimage/integrationAsked", true);
  }
  globalInit();
  mainWindowPtr = new mainWindow;
  QTest::qWait(300);
  mainWindowPtr->init();
  mainWindowPtr->hide();
  mainWindowPtr->startRunning(false);   // no sound card receiver
  QTest::qWait(300);

  txWidget *txw = txWidgetPtr;
  imageViewer *tx = txw->getImageViewerPtr();
  QSlider *qualitySlider = txw->findChild<QSlider *>("qualitySlider");
  QComboBox *scaleBox = txw->findChild<QComboBox *>("scaleComboBox");
  QTabWidget *txTabs = txw->findChild<QTabWidget *>("settingsTableWidget");
  const bool avif = avifWriteSupported();
  if (!avif) printf("  (this build has no libavif: only the JPEG2000 checks run)\n");

  printf("== the tables\n");
  {
    bool steady = true;
    for (int s = 2; s <= DRMQUALITYSTEPS; s++)
      {
        const double f = drmBitsPerPixel(s) / drmBitsPerPixel(s - 1);
        steady = steady && f > 1.14 && f < 1.17;
      }
    check(steady && qAbs(drmBitsPerPixel(1) - 0.10) < 1e-9 && qAbs(drmBitsPerPixel(DRMQUALITYSTEPS) - 1.5) < 1e-9, "the steps go from 0.10 to 1.5 bits per pixel, about 15 % more at each step");
    check(drmBudgetBytes(10, 640 * 480) > 13000 && drmBudgetBytes(10, 640 * 480) < 14500 && drmBudgetBytes(1, 10) == 300, "bytes of a picture: about 13.8 kB for step 10 at 640x480, never below 300"); 
    check(drmClampStep(0) == 1 && drmClampStep(99) == DRMQUALITYSTEPS, "a step outside 1..20 is clamped");
    check(drmAutoDivisor(50) == 1 && drmAutoDivisor(51) == 2 && drmAutoDivisor(100) == 2 && drmAutoDivisor(101) == 3
              && drmAutoDivisor(150) == 3 && drmAutoDivisor(151) == 4,
          "the byte target mode: the thresholds of the old size slider (50, 100, 150)");
    check(drmAutoSize(QSize(640, 480)) == QSize(640, 480) && drmAutoSize(QSize(100, 100)) == QSize(100, 100) && drmAutoSize(QSize(1280, 960)) == QSize(640, 480)
              && drmAutoSize(QSize(4000, 3000)) == QSize(640, 480) && drmAutoSize(QSize(3000, 4000)) == QSize(480, 640) && drmAutoSize(QSize(2000, 1000)) == QSize(784, 392),
          "Auto Resolution: up to 640x480 pixels, the same shape, a smaller picture is left alone");
    check(drmScaleCount() == 7 && drmScaleDivisor(0) == 0 && drmScaleDivisor(1) == 1 && drmScaleDivisor(6) == 8 && drmScaleIndexOfDivisor(6) == 5,
          "the resolution box: Auto, 1/1, 1/2, 1/3, 1/4, 1/6, 1/8");
  }

  printf("\n== the Transmit tab\n");
  check(qualitySlider && scaleBox && txTabs, "it has the quality slider, the resolution box and the mode tabs");
  if (!(qualitySlider && scaleBox && txTabs)) finish();
  check(qualitySlider->minimum() == 1 && qualitySlider->maximum() == DRMQUALITYSTEPS && qualitySlider->singleStep() == 1, "the slider has 20 steps of one");
  check(scaleBox->count() == drmScaleCount() && scaleBox->itemText(0) == "Auto Resolution" && scaleBox->itemText(2) == "1/2", "the box lists Auto and the divisors");
  txTabs->setCurrentIndex(TRXDRM);
  QTest::qWait(200);
  check(qualitySlider->isEnabled() && scaleBox->isEnabled(), "both are on in DRM mode");
  {
    QLabel *kb = txw->findChild<QLabel *>("sizeKbLabel"), *secs = txw->findChild<QLabel *>("sizeDurationLabel");
    check(kb && secs && kb->text() == "0KB" && secs->text() == "0 s", QString("no picture loaded: the size and the time read 0KB and 0 s (%1, %2)").arg(kb ? kb->text() : "?", secs ? secs->text() : "?"));
  }
  if (qEnvironmentVariableIsSet("DRMQUALITY_SHOT"))   // to look at the row: DRMQUALITY_SHOT=/path/shot.png
    {
      txw->resize(1000, 700);
      txw->show();
      QTest::qWait(300);
      txw->grab().save(qEnvironmentVariable("DRMQUALITY_SHOT"));
      txw->hide();
    }

  const auto picture = [&](const QString &name, int w, int h)
  {
    QString file = scratch + "/" + name;
    QImage im(w, h, QImage::Format_RGB32);
    quint32 r = 777;
    for (int y = 0; y < h; y++)
      for (int x = 0; x < w; x++)
        {
          r = r * 1664525u + 1013904223u;
          const int n = (r >> 24) & 15;
          im.setPixel(x, y, qRgb(qMin(255, x * 255 / w + n), qMin(255, y * 255 / h + n), qMin(255, (x + y) * 255 / (w + h) + n)));
        }
    im.save(file);
    return file;
  };
  const auto load = [&](QString file)
  {
    tx->openImage(file, false, true, false, false);
    QTest::qWait(300);
    waitFor([&]() {return !tx->encodePending();}, 90000);
  };
  const auto encodeNow = [&](int step, int index)   // synchronous, like the repeater and --encode do
  {
    tx->setAsyncEncode(false);
    tx->setQuality(step, drmScaleDivisor(index), true);
    QByteArray ba;
    tx->copyToBuffer(&ba);
    return ba;
  };
  const auto dims = [&]() {return QString("%1x%2").arg(tx->displayedImage.width()).arg(tx->displayedImage.height());};

  printf("\n== JPEG2000: the size follows the step\n");
  tx->setEncoding(imageViewer::ENCJPEG2000);
  load(picture("small.png", 640, 480));
  {
    int last = 0;
    bool up = true, near = true;
    QStringList seen;
    for (int step : {1, 5, 10, 15, 20})
      {
        QByteArray ba = encodeNow(step, DRMSCALEAUTO);
        const int expected = drmBudgetBytes(step, 640 * 480);
        up = up && ba.size() > last;
        near = near && ba.size() > expected / 2 && ba.size() < expected * 3 / 2;
        last = ba.size();
        seen << QString("%1:%2").arg(step).arg(ba.size());
      }
    check(up, "a higher step gives more bytes (" + seen.join(" ") + ")");
    check(near, "each is near the bytes of its step (bits per pixel times pixels)");
    check(tx->compressedExt == "jp2" && tx->qualityModeOn(), "it is JPEG2000, in quality mode");
  }

  printf("\n== a fixed resolution gives exactly the size over n, also for a small picture\n");
  {
    const int div[] = {1, 2, 3, 4, 6, 8};
    bool all = true;
    QStringList seen;
    for (int i = 0; i < 6; i++)
      {
        encodeNow(10, scaleBox->findText(QString("1/%1").arg(div[i])));
        const QString want = QString("%1x%2").arg(640 / div[i]).arg(480 / div[i]);
        seen << dims();
        all = all && dims() == want;
      }
    check(all, "640x480 at 1/1 1/2 1/3 1/4 1/6 1/8 (" + seen.join(" ") + ")");
    encodeNow(10, DRMSCALEAUTO);
    check(dims() == "640x480", "Auto leaves a picture of 640x480 alone, " + dims());
  }

  printf("\n== Auto Resolution fits a big picture to about 640x480 pixels, at every step\n");
  load(picture("big.png", 1280, 960));
  {
    bool all = true;
    QStringList seen;
    for (int step : {1, 10, 20})
      {
        encodeNow(step, DRMSCALEAUTO);
        all = all && dims() == "640x480";
        seen << dims();
      }
    check(all, "1280x960, JPEG2000 steps 1, 10, 20: 640x480 (" + seen.join(" ") + ")");
    QByteArray ba = encodeNow(10, DRMSCALEAUTO);
    const int expected = drmBudgetBytes(10, 640 * 480);
    check(ba.size() > expected / 2 && ba.size() < expected * 3 / 2, QString("the default step gives about %1 bytes (%2)").arg(expected).arg(ba.size()));
    encodeNow(10, scaleBox->findText("1/4"));
    check(dims() == "320x240", "1/4 overrides Auto: " + dims());
    encodeNow(1, scaleBox->findText("1/1"));
    check(dims() == "1280x960", "1/1 keeps the full size: " + dims());
    if (avif)
      {
        tx->setEncoding(imageViewer::ENCAVIF);
        QByteArray a1 = encodeNow(1, DRMSCALEAUTO);
        check(dims() == "640x480", "AVIF: Auto gives 640x480 too, " + dims());
        check(tx->compressedExt == "avif" && avifSniff(a1), "and the data is AVIF");
        int last = 0, first = 0;
        bool up = true, fits = true;
        QStringList seen2;
        for (int step : {1, 6, 11, 16, 20})
          {
            const int n = encodeNow(step, scaleBox->findText("1/2")).size();   // 640x480 pixels
            up = up && n >= last;   // a smooth test picture: two neighbouring steps can give the same bytes
            fits = fits && n <= drmBudgetBytes(step, 640 * 480) * 11 / 10;   // AVIF searches the highest quality that fits the step's bytes
            if (last == 0) first = n;
            last = n;
            seen2 << QString("%1:%2/%3").arg(step).arg(n).arg(drmBudgetBytes(step, 640 * 480));
          }
        check(fits, "AVIF stays within the bytes of the step (" + seen2.join(" ") + ")");
        check(up && last > first * 5, "AVIF: a higher step never gives fewer bytes, and step 20 many more than step 1");
        tx->setEncoding(imageViewer::ENCJPEG2000);
        const int jp2At10 = encodeNow(10, scaleBox->findText("1/2")).size();
        tx->setEncoding(imageViewer::ENCAVIF);
        const int avifAt10 = encodeNow(10, scaleBox->findText("1/2")).size();
        check(avifAt10 < jp2At10 * 11 / 10 && avifAt10 > jp2At10 / 4, QString("step 10: AVIF %1 bytes and JPEG2000 %2 bytes, the same ballpark").arg(avifAt10).arg(jp2At10));
        tx->setEncoding(imageViewer::ENCJPEG2000);
      }
    load(picture("wide.png", 2000, 1000));
    encodeNow(10, DRMSCALEAUTO);
    check(dims() == "784x392", "2000x1000 (2 MP): 784x392, the same pixels as 640x480, " + dims());
  }

  printf("\n== a picture dropped on the canvas shows its size and its time\n");
  {
    QLabel *kb = txw->findChild<QLabel *>("sizeKbLabel"), *secs = txw->findChild<QLabel *>("sizeDurationLabel");
    QString dropped = picture("dropped.png", 1000, 800);
    txw->slotPicturesDropped(QStringList() << dropped, 0);   // what a drop from the file manager does
    waitFor([&]() {return !tx->encodePending();}, 60000);
    QTest::qWait(500);
    check(kb->text() != "0KB" && secs->text() != "0 s", QString("size %1, time %2").arg(kb->text(), secs->text()));
    check(tx->getFileSize() > 1000, QString("getFileSize() %1").arg(tx->getFileSize()));
  }

  printf("\n== the picture file itself is not sent in place of the compressed picture\n");
  {
    QString flat = scratch + "/flat.png";
    QImage f(96, 72, QImage::Format_RGB32);
    f.fill(QColor(40, 90, 160));
    f.save(flat);   // a few hundred bytes: smaller than the JPEG2000 data of step 20
    load(flat);
    QByteArray ba = encodeNow(20, DRMSCALEAUTO);
    check(isJp2(ba) && QFileInfo(flat).size() < ba.size(), QString("the data is JPEG2000 (%1 bytes), not the file (%2 bytes)").arg(ba.size()).arg(QFileInfo(flat).size()));
    tx->setAsyncEncode(false);
    tx->setSize(30000, true);
    tx->copyToBuffer(&ba);
    check(!isJp2(ba), "the byte target (repeater, --encode) still sends a smaller file as it is");
  }

  printf("\n== a grid fixes the size: the box has no say\n");
  {
    tx->setGrid(2, 2);
    tx->setAsyncEncode(false);
    tx->setQuality(10, drmScaleDivisor(scaleBox->findText("1/1")), true);
    const QString full = dims();
    tx->setQuality(10, drmScaleDivisor(scaleBox->findText("1/4")), true);
    check(dims() == full && tx->resolutionFixed(), "1/4 changes nothing on the 2x2 canvas (" + full + " and " + dims() + ")");
    QTest::qWait(100);
    check(!scaleBox->isEnabled(), "the box is greyed out, with a tooltip saying why (" + scaleBox->toolTip() + ")");
    tx->setGrid(1, 1);
    txw->slotImageChanged();
    QTest::qWait(100);
    check(scaleBox->isEnabled(), "and on again without the grid");
  }

  printf("\n== the byte target (repeater, --encode --drm-size) and the step\n");
  {
    tx->setEncoding(imageViewer::ENCJPEG2000);
    load(picture("small.png", 640, 480));
    tx->setAsyncEncode(false);
    tx->setSize(20000, true);
    QByteArray ba;
    tx->copyToBuffer(&ba);
    check(!tx->qualityModeOn() && ba.size() > 12000 && ba.size() < 28000, QString("20000 bytes asked: %1").arg(ba.size()));
    encodeNow(10, DRMSCALEAUTO);
    check(tx->qualityModeOn(), "setting a step ends the byte target");
    txw->useByteTarget(15000);
    waitFor([&]() {return !tx->encodePending();}, 30000);
    tx->copyToBuffer(&ba);
    check(!tx->qualityModeOn() && ba.size() > 9000 && ba.size() < 22000, QString("the repeater's 15000 bytes: %1").arg(ba.size()));
    qualitySlider->setValue(qualitySlider->value() == 7 ? 8 : 7);
    waitFor([&]() {return !tx->encodePending();}, 30000);
    check(tx->qualityModeOn(), "a move of the slider ends it");
  }
  finish();
}
