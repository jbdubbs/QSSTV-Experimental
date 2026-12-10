// VOX and the PTT tone on the Sound page of Configuration, inside the REAL application objects, offscreen: VOX is the last option of the
// page, left justified, with the PTT tone directly below it; the PTT tone does not depend on VOX (it is off only with both channels); the
// box is saved (an older file with the VOX box of the Transmit tab keeps what it did); and a picture sent with VOX starts with the
// leading tone, which is found in the wav file.
//   app <scratch-dir>
#include <QtTest>
#include <QtWidgets>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include "appglobal.h"
#include "configparams.h"
#include "configdialog.h"
#include "soundconfig.h"
#include "dispatcher.h"
#include "mainwindow.h"
#include "sound/soundbase.h"
#include "txfunctions.h"
#define private public
#include "txwidget.h"
#undef private

static int passed = 0, failed = 0;
static void check(bool ok, const QString &what)
{
  printf("  %s %s\n", ok ? "ok  " : "FAIL", qPrintable(what));
  ok ? passed++ : failed++;
}

static bool transmit(const QString &wav, const QImage &img)
{
  bool done = false;
  QMetaObject::Connection c = QObject::connect(txWidgetPtr, &txWidget::calibrationTxFinished, [&done] {done = true;});
  soundBase::txFileName = wav;
  QFile::remove(wav);
  if (!txWidgetPtr->sendCalibrationImage(esstvMode(M2), img)) {QObject::disconnect(c); return false;}
  for (int t = 0; t < 300000 && !done; t += 100) QTest::qWait(100);
  QObject::disconnect(c);
  return done;
}

// the share of the energy of each 50 ms stretch that is a tone of this frequency, between two times (seconds from the start)
static double toneShare(const QString &wav, double hz, double from, double to)
{
  QFile f(wav);
  if (!f.open(QIODevice::ReadOnly)) return -1;
  const QByteArray raw = f.readAll();
  const short *s = reinterpret_cast<const short *>(raw.constData() + 44);
  const long frames = (raw.size() - 44) / 4;   // 48 kHz, stereo
  const long block = 2400;
  double worst = 1.0;   // the weakest stretch: the tone has to be there all the time
  long n = 0;
  for (long start = long(from * 48000); start + block <= frames && start + block <= long(to * 48000); start += block)
    {
      double re = 0, im = 0, energy = 0;
      for (long i = 0; i < block; i++)
        {
          const double x = s[(start + i) * 2], ph = 2 * M_PI * hz * i / 48000.0;
          re += x * std::cos(ph);
          im += x * std::sin(ph);
          energy += x * x;
        }
      worst = qMin(worst, energy < 1e3 ? 0.0 : 2.0 * (re * re + im * im) / (double(block) * energy));
      n++;
    }
  return n ? worst : -1;
}

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IOLBF, 0);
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
  {QSettings qs; qs.setValue("update/asked", true); qs.setValue("update/autoCheck", false); qs.setValue("appimage/integrationAsked", true);}
  globalInit();
  mainWindowPtr = new mainWindow;
  QTest::qWait(300);
  mainWindowPtr->init();
  mainWindowPtr->hide();
  mainWindowPtr->startRunning(true);
  QTest::qWait(300);
  if (transmissionModeIndex != TRXSSTV) mainWindowPtr->switchMode(TRXSSTV);

  soundConfig *cfg = configDialogPtr->findChild<soundConfig *>();
  QCheckBox *vox = cfg->findChild<QCheckBox *>("voxCheckBox"), *ptt = cfg->findChild<QCheckBox *>("pttToneCheckBox");
  QCheckBox *dup = cfg->findChild<QCheckBox *>("duplicateChannelCheckBox"), *swap = cfg->findChild<QCheckBox *>("swapChannelCheckBox");
  QSpinBox *mb = cfg->findChild<QSpinBox *>("mbSpinBox");

  printf("== the Sound page\n");
  {
    check(vox && ptt && dup && swap && mb, "the page has the VOX and PTT tone boxes");
    check(txWidgetPtr->findChild<QCheckBox *>("voxCheckBox") == nullptr, "the Transmit tab has no VOX box any more");
    for (QTabWidget *t : configDialogPtr->findChildren<QTabWidget *>())
      for (int i = 0; i < t->count(); i++) if (t->tabText(i) == "Sound") t->setCurrentIndex(i);
    configDialogPtr->show();
    QTest::qWait(300);
    const QPoint v = vox->mapTo(cfg, QPoint(0, 0)), p = ptt->mapTo(cfg, QPoint(0, 0)), s = swap->mapTo(cfg, QPoint(0, 0)), m = mb->mapTo(cfg, QPoint(0, 0));
    check(v.y() > m.y() && v.y() > s.y(), QString("VOX is below the other options (y %1, the last of them %2)").arg(v.y()).arg(m.y()));
    check(v.x() == s.x(), QString("and left justified, like the first column of the page (x %1, %2)").arg(v.x()).arg(s.x()));
    check(p.y() > v.y() && p.y() - (v.y() + vox->height()) < 12 && p.x() == v.x(), QString("the PTT tone is directly below it (y %1 after %2, x %3 and %4)").arg(p.y()).arg(v.y()).arg(p.x()).arg(v.x()));
    configDialogPtr->resize(818, 560);
    QTest::qWait(200);
    configDialogPtr->grab().save(scratch + "/cfg-sound.png");   // for looking at

    dup->setChecked(false);
    vox->setChecked(false);
    check(ptt->isEnabled(), "without VOX the PTT tone is available: the two do not depend on each other");
    vox->setChecked(true);
    check(ptt->isEnabled(), "with VOX too");
    dup->setChecked(true);
    check(!ptt->isEnabled() && !swap->isEnabled(), "only the audio to both channels switches it (and the swap) off");
    dup->setChecked(false);
    vox->setChecked(false);
    check(ptt->isEnabled(), "and back");
  }
  configDialogPtr->hide();

  txWidgetPtr->grab().save(scratch + "/tx-tab.png");   // for looking at

  printf("== what is kept\n");
  {
    QSettings qs;
    qs.remove("SOUND/useVOX");
    qs.remove("TX/useVOX");
    cfg->readSettings();
    check(!useVOX && !vox->isChecked(), "no settings: VOX off");
    qs.setValue("TX/useVOX", true);   // a file from before, with the box on the Transmit tab
    cfg->readSettings();
    check(useVOX && vox->isChecked(), "an old file with VOX on keeps it");
    qs.setValue("TX/useVOX", false);
    qs.remove("SOUND/useVOX");
    cfg->readSettings();
    check(!useVOX && !vox->isChecked(), "an old file with VOX off keeps that");
    vox->setChecked(true);
    cfg->getParams();
    check(useVOX, "ticking it is taken over");
    cfg->writeSettings();
    useVOX = false;
    cfg->readSettings();
    check(useVOX && vox->isChecked() && QSettings().value("SOUND/useVOX").toBool(), "written and read back (group SOUND)");
    vox->setChecked(false);
    cfg->writeSettings();
    cfg->readSettings();
    check(!useVOX, "and off again");
  }

  printf("== a picture with and without VOX\n");
  QImage img(160, 120, QImage::Format_RGB32);
  img.fill(Qt::darkGray);
  for (int k = 0; k < 2; k++)
    {
      useVOX = (k == 0);
      const QString wav = scratch + (k == 0 ? "/vox.wav" : "/novox.wav");
      check(transmit(wav, img), QString("%1: the picture was sent").arg(useVOX ? "VOX" : "no VOX"));
      const double lead = toneShare(wav, 1700, 0.1, 0.9);
      check(useVOX ? lead > 0.9 : lead < 0.3, QString("%1: the first second %2 a 1700 Hz tone (weakest stretch %3)").arg(useVOX ? "VOX" : "no VOX", useVOX ? "is" : "is not").arg(lead, 0, 'f', 2));
    }

  printf("\n%d passed, %d failed\n", passed, failed);
  fflush(stdout);
  _exit(failed ? 1 : 0);
}
