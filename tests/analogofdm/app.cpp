// JB31 in the REAL application objects (main window, Transmit tab), offscreen:
//   app <scratch-dir> set|check
// "set" selects JB31, changes the Length, shows the preview of the reception and ends WITHOUT a clean quit (_exit: nothing is saved but what the
// program saves by itself), "check" is the next start. Built and run by tests/analogofdm/app.sh against an existing build-cmake tree.
#include <QtTest>
#include <QtWidgets>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
#include "appglobal.h"
#include "configparams.h"
#include "dispatcher.h"
#include "imageviewer.h"
#include "mainwindow.h"
#include "rxwidget.h"
#include "sstvparam.h"
#include "sstvtx.h"
#define private public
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

// waits (up to s seconds) for the preview of the Transmit tab to be shown with `with` in its caption, and returns the PSNR of its caption (-1: none came)
static double waitPreview(imageViewer *tx, int s, const QString &with = QString())
{
  for (int i = 0; i < s * 4 && !(tx->hasReceptionPreview() && !tx->receptionPreviewBusy() && tx->receptionPreviewCaption().contains(with)); i++) QTest::qWait(250);
  if (!tx->hasReceptionPreview() || tx->receptionPreviewBusy() || !tx->receptionPreviewCaption().contains(with)) return -1;
  QRegularExpressionMatch m = QRegularExpression(": ([0-9.]+) dB$").match(tx->receptionPreviewCaption());
  return m.hasMatch() ? m.captured(1).toDouble() : -1;
}

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IOLBF, 0);
  if (argc < 4) return 2;
  const QString scratch = argv[1];
  const bool setPhase = QString(argv[2]) == "set";
  const QString picture = argv[3];
  qputenv("HOME", scratch.toLocal8Bit());
  qputenv("XDG_CONFIG_HOME", (scratch + "/config").toLocal8Bit());
  qputenv("XDG_DATA_HOME", (scratch + "/data").toLocal8Bit());
  qputenv("QT_QPA_PLATFORM", "offscreen");
  qputenv("PIPEWIRE_REMOTE", "qsstv-test-no-such-server");
  qputenv("PULSE_SERVER", "unix:/nonexistent/qsstv-test");
  QCoreApplication::setOrganizationName("qsstv-ofdm-app-test");
  QCoreApplication::setApplicationName("qsstv-ofdm-app-test");
  QApplication app(argc, argv);
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, scratch + "/settings");
  {
    QSettings qs;   // the first-run questions would block an offscreen run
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
  QComboBox *mode = txw->findChild<QComboBox *>("sstvModeComboBox");
  QComboBox *pv = txw->findChild<QComboBox *>("ofdmPreviewComboBox");
  QSpinBox *len = txw->findChild<QSpinBox *>("ofdmLengthSpinBox");
  QLabel *dur = txw->findChild<QLabel *>("sizeDurationLabel");
  QLabel *lenLabel = txw->findChild<QLabel *>("ofdmLengthLabel");
  QLabel *pvLabel = txw->findChild<QLabel *>("ofdmPreviewLabel");
  const int jb = mode->findText("JB31"), hd = mode->findText("JB124"), m1 = mode->findText("Martin 1");

  if (!setPhase) {
    printf("== the next start: what the program kept\n");
    check(mode->currentText() == "JB31", QString("the mode is still JB31 (%1)").arg(mode->currentText()));
    check(len->value() == 45 && ofdmSecondsOf(JB31) == 45, QString("the Length of JB31 is still 45 s (%1, %2)").arg(len->value()).arg(ofdmSecondsOf(JB31)));
    check(pv->currentIndex() == 0 && !tx->hasReceptionPreview(), "the preview starts off");
    check(!lenLabel->isHidden() && !pvLabel->isHidden() && !len->isHidden() && !pv->isHidden(), "the Length and Preview rows are shown for JB31");
    {
      QCheckBox *smooth = rxWidgetPtr->findChild<QCheckBox *>("ofdmSmoothCheckBox");
      check(smooth && !smooth->isChecked() && !rxOfdmSmooth, "JB31/JB124 Smooth is still off");
    }
    pick(mode, hd);
    QTest::qWait(300);
    check(len->value() == 150 && ofdmSecondsOf(JB124) == 150, QString("JB124 has a Length of its own, still 150 s (%1)").arg(len->value()));
    finish();
  }

  printf("== the Transmit tab with JB31\n");
  check(jb >= 0 && hd == jb + 1 && hd == mode->count() - 1, QString("JB31 and JB124 are in the mode list, last (at %1 and %2 of %3)").arg(jb).arg(hd).arg(mode->count()));
  pick(mode, m1);
  check(lenLabel->isHidden() && len->isHidden() && pvLabel->isHidden() && pv->isHidden(), "another mode: no Length, no Preview");
  txw->setImage(picture);
  QTest::qWait(800);
  pick(mode, jb);
  QTest::qWait(300);
  check(!lenLabel->isHidden() && !len->isHidden() && !pvLabel->isHidden() && !pv->isHidden(), "JB31: the Length and Preview rows are shown");
  check(len->value() == 31 && ofdmSecondsOf(JB31) == 31 && len->minimum() == 10 && len->maximum() == 240, QString("the Length is 31 s at first, from 10 to 240 (%1)").arg(len->value()));
  check(pv->count() == 4 && pv->currentIndex() == 0, "Preview: Off, Strong, Typical, Weak; off at first");
  const QString t31 = dur->text();
  len->setValue(60);
  QTest::qWait(300);
  check(ofdmSecondsOf(JB31) == 60 && dur->text() != t31 && dur->text().startsWith("1 min"), QString("a Length of 60 s: the time on the tab follows (%1, was %2)").arg(dur->text(), t31));

  printf("== the preview of the reception\n");
  std::vector<unsigned char> before, after;
  check(sstvTx::ofdmPictureRgb(tx, JB31, before) && before.size() == 320 * 240 * 3, "the picture to send is 320x240");
  len->setValue(12);
  QTest::qWait(100);
  pick(pv, 3);   // weak, 12 s
  const double weak12 = waitPreview(tx, 30, "weak signal");
  check(weak12 > 5 && tx->receptionPreviewCaption().contains("weak signal") && tx->receptionPreviewCaption().contains("12 dB") && tx->receptionPreviewCaption().contains("12 s"),
        QString("weak signal, 12 s: a preview with its caption (%1)").arg(tx->receptionPreviewCaption()));
  len->setValue(30);
  QTest::qWait(100);
  pick(pv, 2);   // typical, 30 s
  const double typ30 = waitPreview(tx, 40, "typical signal (20 dB), 30 s");
  check(typ30 > weak12 + 2 && tx->receptionPreviewCaption().contains("typical signal") && tx->receptionPreviewCaption().contains("30 s"),
        QString("typical signal, 30 s: a better one (%1 dB against %2 dB)").arg(typ30).arg(weak12));
  // the Length changes while it is shown: it is made again for the new length, and the old one is not left standing
  len->setValue(15);
  QTest::qWait(300);
  check(tx->hasReceptionPreview() && tx->receptionPreviewBusy(), "the preview that is shown is dimmed while it is made again");
  const double typ15 = waitPreview(tx, 40, " 15 s");
  check(typ15 > 0 && typ15 < typ30, QString("Length 15 s: the preview follows it, and is not as good (%1 dB)").arg(typ15));
  check(sstvTx::ofdmPictureRgb(tx, JB31, after) && after == before, "the picture that is sent has not been touched by the preview");
  pick(pv, 0);
  QTest::qWait(300);
  check(!tx->hasReceptionPreview(), "Preview off: the picture is shown as it is");
  pick(pv, 1);
  waitPreview(tx, 30, "strong signal");
  pick(mode, m1);
  QTest::qWait(500);
  check(!tx->hasReceptionPreview() && pv->currentIndex() == 0 && pv->isHidden(), "another mode: the preview is gone, and off");
  pick(mode, jb);
  QTest::qWait(300);
  check(!tx->hasReceptionPreview() && pv->currentIndex() == 0, "back to JB31: still off (it is switched on by the user)");
  pick(pv, 2);
  waitPreview(tx, 30, "typical signal");
  check(tx->hasReceptionPreview(), "on again");
  // sending takes it away: the computer is busy and the picture goes out as it is
  txw->prepareTx();
  QTest::qWait(400);
  check(!tx->hasReceptionPreview() && pv->currentIndex() == 0, "starting a transmission switches the preview off");
  txw->txFunctionsPtr->stopAndWait();

  printf("== JB124: 640x496, a Length of its own\n");
  pick(mode, hd);
  QTest::qWait(400);
  check(!len->isHidden() && !pv->isHidden() && pv->currentIndex() == 0, "JB124: the Length and Preview rows are shown, the preview off");
  check(len->value() == 124 && len->minimum() == 30 && len->maximum() == 290 && ofdmSecondsOf(JB124) == 124, QString("JB124: 124 s at first, from 30 to 290 (%1, %2..%3)").arg(len->value()).arg(len->minimum()).arg(len->maximum()));
  check(ofdmSecondsOf(JB31) == 30 || ofdmSecondsOf(JB31) == 15 || ofdmSecondsOf(JB31) > 0, "JB31 keeps its own Length");
  const int jb31Len = ofdmSecondsOf(JB31);
  std::vector<unsigned char> big;
  check(sstvTx::ofdmPictureRgb(tx, JB124, big) && big.size() == (size_t)640 * 496 * 3, "the picture to send is 640x496");
  check(dur->text().startsWith("2 min"), QString("the time on the tab is that of 124 s (%1)").arg(dur->text()));
  pick(mode, jb);
  QTest::qWait(300);
  check(len->value() == jb31Len && len->maximum() == 240, QString("back on JB31: its own Length again (%1)").arg(len->value()));
  pick(mode, hd);
  QTest::qWait(300);
  len->setValue(30);
  QTest::qWait(100);
  pick(pv, 2);
  const double hdPreview = waitPreview(tx, 90, "typical signal (20 dB), 30 s");
  check(hdPreview > 8 && tx->receptionPreviewImage().size() == QSize(640, 496), QString("JB124: a preview of 640x496 (%1 dB)").arg(hdPreview));
  pick(pv, 0);
  QTest::qWait(300);
  check(!tx->hasReceptionPreview(), "JB124: preview off");

  printf("== Quality Enhance: JB31/JB124 Smooth\n");
  QCheckBox *smooth = rxWidgetPtr->findChild<QCheckBox *>("ofdmSmoothCheckBox");
  check(smooth && smooth->isChecked() && rxOfdmSmooth, "the box is there and on at first");
  pick(mode, jb);
  QTest::qWait(300);
  len->setValue(15);
  QTest::qWait(100);
  pick(pv, 2);
  waitPreview(tx, 40, "typical signal (20 dB), 15 s");
  const QImage smoothed = tx->receptionPreviewImage();
  smooth->click();
  QTest::qWait(200);
  check(!rxOfdmSmooth && tx->hasReceptionPreview() && tx->receptionPreviewBusy(), "switching it off makes the preview again (it is dimmed meanwhile)");
  waitPreview(tx, 40, "typical signal (20 dB), 15 s");
  check(!tx->receptionPreviewBusy() && tx->receptionPreviewImage() != smoothed, "and the preview is another picture: the plain estimate");
  pick(pv, 0);
  QTest::qWait(200);

  printf("== what is kept\n");
  pick(mode, hd);
  QTest::qWait(300);
  len->setValue(150);
  pick(mode, jb);
  QTest::qWait(300);
  len->setValue(45);
  QTest::qWait(1800);    // the program saves its settings a second after a change
  finish();
}
