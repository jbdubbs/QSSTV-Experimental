// Configuration > ID (CW and FSK ID) inside the REAL application objects, offscreen: the tab is called ID, CW switches its options on
// and off, both boxes are saved (and an older file with the CW box of the Transmit tab keeps what it did), and a picture is sent with
// every combination of the two into a wav file: the FSK ID is read back by the receiver (the Call box), the CW is found as a tone.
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
#include "cwconfig.h"
#include "dispatcher.h"
#include "filedecoder.h"
#include "mainwindow.h"
#include "operatorconfig.h"
#include "rxwidget.h"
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

// the Call box after the file has been received (the FSK ID puts the call sign there)
static QString receivedCall(const QString &wav)
{
  QLineEdit *call = rxWidgetPtr->findChild<QLineEdit *>("callLineEdit");
  QString seen;
  fileDecoderPtr->decodeFiles(QStringList() << wav);
  QTest::qWait(300);
  for (int t = 0; t < 240000 && fileDecoderPtr->isActive(); t += 50)
    {
      QTest::qWait(50);
      if (!call->text().isEmpty()) seen = call->text();
    }
  for (int t = 0; t < 2000; t += 50)
    {
      QTest::qWait(50);
      if (!call->text().isEmpty()) seen = call->text();
    }
  return seen;
}

// the strongest share of the energy of a 50 ms stretch of the left channel that is a tone of this frequency, over the last seconds of the file
static double toneShareAtEnd(const QString &wav, double hz, double seconds, double *length)
{
  QFile f(wav);
  if (!f.open(QIODevice::ReadOnly)) return -1;
  const QByteArray raw = f.readAll();
  const short *s = reinterpret_cast<const short *>(raw.constData() + 44);
  const long frames = (raw.size() - 44) / 4;   // 48 kHz, stereo
  if (length) *length = frames / 48000.0;
  const long block = 2400;   // 50 ms
  double best = 0;
  for (long start = qMax(0L, frames - long(seconds * 48000)); start + block <= frames; start += block)
    {
      double re = 0, im = 0, energy = 0;
      for (long i = 0; i < block; i++)
        {
          const double x = s[(start + i) * 2], ph = 2 * M_PI * hz * i / 48000.0;
          re += x * std::cos(ph);
          im += x * std::sin(ph);
          energy += x * x;
        }
      if (energy < 1e6) continue;   // silence
      const double share = 2.0 * (re * re + im * im) / (double(block) * energy);   // |X|^2 * 2 / (N * sum x^2): 1 for a pure tone
      best = qMax(best, share);
    }
  return best;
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

  cwConfig *cfg = configDialogPtr->findChild<cwConfig *>();
  QCheckBox *cwBox = cfg->findChild<QCheckBox *>("cwEnableCheckBox"), *fskBox = cfg->findChild<QCheckBox *>("fskIdCheckBox");
  QSpinBox *wpm = cfg->findChild<QSpinBox *>("cwWPMSpinBox"), *tone = cfg->findChild<QSpinBox *>("cwToneSpinBox");
  QLineEdit *text = cfg->findChild<QLineEdit *>("cwTextLineEdit");

  printf("== the ID page\n");
  {
    QTabWidget *tabs = nullptr;
    for (QTabWidget *t : configDialogPtr->findChildren<QTabWidget *>()) for (int i = 0; i < t->count(); i++) if (t->tabText(i) == "ID") tabs = t;
    check(tabs != nullptr, "the tab is called ID");
    bool oldName = false;
    if (tabs) for (int i = 0; i < tabs->count(); i++) if (tabs->tabText(i) == "CW") oldName = true;
    check(!oldName, "and there is no tab called CW");
    check(cwBox && fskBox && wpm && tone && text, "the page has the CW and FSK ID boxes and the CW options");
    for (QTabWidget *t : configDialogPtr->findChildren<QTabWidget *>())
      for (int i = 0; i < t->count(); i++) if (t->tabText(i) == "ID") t->setCurrentIndex(i);
    configDialogPtr->show();   // the places of the boxes are known once the page is shown
    QTest::qWait(300);
    check(cwBox->y() < wpm->y() && wpm->y() < text->y() && text->y() < tone->y() && tone->y() < fskBox->y(),
          QString("CW is above the CW options and FSK ID below them (y: %1, %2, %3, %4, %5)").arg(cwBox->y()).arg(wpm->y()).arg(text->y()).arg(tone->y()).arg(fskBox->y()));
    QWidget *tx = txWidgetPtr;
    check(tx->findChild<QCheckBox *>("cwCheckBox") == nullptr, "the Transmit tab has no CW box any more");

    cwBox->setChecked(true);
    check(wpm->isEnabled() && tone->isEnabled() && text->isEnabled(), "with CW ticked its options are enabled");
    cwBox->setChecked(false);
    check(!wpm->isEnabled() && !tone->isEnabled() && !text->isEnabled(), "without CW they are all disabled");
    check(!cfg->findChild<QLabel *>("wpmLabel")->isEnabled() && !cfg->findChild<QLabel *>("toneLabel")->isEnabled() && !cfg->findChild<QLabel *>("textToSendLabel")->isEnabled(), "and so are their labels");
    check(fskBox->isEnabled(), "the FSK ID box does not depend on CW");
  }

  {
    // the page as the User's Guide shows it
    cwBox->setChecked(true);
    fskBox->setChecked(true);
    wpm->setValue(12);
    tone->setValue(800);
    text->setText("CQ SSTV DE W1AW");
    configDialogPtr->resize(818, 260);
    QTest::qWait(200);
    configDialogPtr->grab().save(scratch + "/cfg-id.png");   // for looking at
  }
  configDialogPtr->hide();

  printf("== what is kept\n");
  {
    QSettings qs;
    // a new user: no CW, and the FSK ID that was always sent when CW was off
    qs.remove("CW/useCW"); qs.remove("CW/useFSKID"); qs.remove("TX/useCW");
    cfg->readSettings();
    check(!useCW && useFSKID && !cwBox->isChecked() && fskBox->isChecked(), "no settings: CW off, FSK ID on");
    // a file from before: the CW box of the Transmit tab was off (the FSK ID went out) or on (CW went out instead)
    qs.setValue("TX/useCW", true);
    cfg->readSettings();
    check(useCW && !useFSKID && cwBox->isChecked() && !fskBox->isChecked(), "an old file with CW on: CW on, FSK ID off, as it was sent");
    check(wpm->isEnabled(), "(and the CW options are enabled)");
    qs.setValue("TX/useCW", false);
    qs.remove("CW/useCW"); qs.remove("CW/useFSKID");
    cfg->readSettings();
    check(!useCW && useFSKID, "an old file with CW off: CW off, FSK ID on");
    // both, saved and read back
    cwBox->setChecked(true);
    fskBox->setChecked(true);
    wpm->setValue(18);
    tone->setValue(700);
    text->setText("TEST DE W1AW");
    cfg->getParams();
    check(cfg->hasChanged() && useCW && useFSKID, "ticking both is noticed");
    cfg->writeSettings();
    useCW = false; useFSKID = false;
    cfg->readSettings();
    check(useCW && useFSKID && cwBox->isChecked() && fskBox->isChecked() && cwWPM == 18 && cwTone == 700 && cwText == "TEST DE W1AW", "written and read back");
    check(QSettings().value("CW/useCW").toBool() && QSettings().value("CW/useFSKID").toBool(), "in the CW group of the settings file");
    cwBox->setChecked(false);
    fskBox->setChecked(false);
    cfg->writeSettings();
    cfg->readSettings();
    check(!useCW && !useFSKID, "both off is kept too (the FSK ID does not come back by itself)");
  }

  printf("== a picture with every combination\n");
  myCallsign = "W1AW";
  cwText = "E E E";
  cwTone = 800;
  cwWPM = 20;
  QImage img(160, 120, QImage::Format_RGB32);
  img.fill(Qt::darkGray);
  struct combo {bool cw, fsk; const char *name;};
  const combo combos[] = {{false, true, "fsk"}, {true, false, "cw"}, {true, true, "both"}, {false, false, "none"}};
  double length[4] = {0, 0, 0, 0};
  for (int k = 0; k < 4; k++)
    {
      useCW = combos[k].cw;
      useFSKID = combos[k].fsk;
      const QString wav = scratch + "/" + combos[k].name + ".wav";
      check(transmit(wav, img), QString("%1: the picture was sent").arg(combos[k].name));
      const double share = toneShareAtEnd(wav, 800, 8, &length[k]);
      check(combos[k].cw ? share > 0.5 : share < 0.05, QString("%1: the CW tone %2 at the end (share of the energy %3)").arg(combos[k].name, combos[k].cw ? "is" : "is not").arg(share, 0, 'f', 2));
      const QString call = receivedCall(wav);
      check(combos[k].fsk ? call == "W1AW" : call.isEmpty(), QString("%1: the FSK ID %2 read by the receiver (Call box \"%3\")").arg(combos[k].name, combos[k].fsk ? "is" : "is not").arg(call));
    }
  check(length[3] < length[0] && length[0] < length[2] && length[1] < length[2], QString("the lengths follow what is sent: none %1 s, FSK ID %2 s, CW %3 s, both %4 s").arg(length[3], 0, 'f', 1).arg(length[0], 0, 'f', 1).arg(length[1], 0, 'f', 1).arg(length[2], 0, 'f', 1));

  printf("\n%d passed, %d failed\n", passed, failed);
  fflush(stdout);
  _exit(failed ? 1 : 0);
}
