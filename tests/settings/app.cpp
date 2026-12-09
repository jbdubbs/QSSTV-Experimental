// The Transmit and Receive tab settings in the REAL application objects (main window, TX tab, RX tab), offscreen (issue #149):
//   app <scratch-dir> set|check|gone [jp2]
//   app <scratch-dir> badsens <value>   the settings file holds RX/sensitivity=<value> (out of range): the receiver must end up on a row
//                                       of the sensitivity table (issue #221)
// "set" changes the settings the way a user does, waits for the program to save them and ends WITHOUT a clean quit (_exit: no
// closeEvent, no writeSettings(), like a Windows shutdown with the program open, End Task or a crash); "check" is the next start.
// "gone" is a start after the selected template was deleted; "jp2" runs the DRM size with JPEG2000 (the default encoding) instead of AVIF.
// Built and run by tests/settings/app.sh against an existing build-cmake tree (it links the application's object files).
#include <QtTest>
#include <QtWidgets>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
#include "appglobal.h"
#include "avifenc.h"
#include "configparams.h"
#include "dispatcher.h"
#include "drmprofileconfig.h"
#include "gallerywidget.h"
#include "imageviewer.h"
#include "mainwindow.h"
#include "noisereduce.h"
#include "rxwidget.h"
#include "sstvparam.h"
#include "txfunctions.h"
#include "drmtransmitter.h"
#include "ui_txwidget.h"
#include "ftpfunctions.h"
#include "beaconcapture.h"
#include "templatedoc.h"
// the TX tab keeps its members private; the test reads them
#define private public
#include "txwidget.h"
#undef private

static int passed = 0, failed = 0;
static void check(bool ok, const QString &what)
{
  printf("  %s %s\n", ok ? "ok  " : "FAIL", qPrintable(what));
  ok ? passed++ : failed++;
}

static const esstvMode kMode = PD290;   // larger than 512x400, so the grid box is enabled

// an item of the box that neither of the two profiles has: the setting must come from the user, not from a profile
static int differentFrom(QComboBox *c, int a, int b)
{
  for (int i = 0; i < c->count(); i++)
    if (i != a && i != b) return i;
  return 0;
}

// a box with two items cannot differ from both profiles: then at least from profile 0, which a restore bug would put back
static int distinctPick(QComboBox *c, int a, int b)
{
  for (int i = 0; i < c->count(); i++)
    if (i != a && i != b) return i;
  for (int i = 0; i < c->count(); i++)
    if (i != a) return i;
  return 0;
}

static void pick(QComboBox *c, int i)
{
  c->setCurrentIndex(i);
  emit c->activated(i);   // what a click in the list does
}

[[noreturn]] static void finish()
{
  printf("\n%d passed, %d failed\n", passed, failed);
  fflush(stdout);
  _exit(failed ? 1 : 0);   // no destructors, no closeEvent: nothing is saved here
}

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IOLBF, 0);
  if (argc < 3) return 2;
  const QString scratch = argv[1];
  const bool setPhase = QString(argv[2]) == "set";
  const bool gonePhase = QString(argv[2]) == "gone";
  const bool jp2 = argc > 3 && QString(argv[3]) == "jp2";
  const bool badSens = QString(argv[2]) == "badsens";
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
    // the first-run questions of the main window would block an offscreen run
    QSettings qs;
    qs.setValue("update/asked", true);
    qs.setValue("update/autoCheck", false);
    qs.setValue("appimage/integrationAsked", true);
    if (badSens) qs.setValue("RX/sensitivity", argc > 3 ? atoi(argv[3]) : 99);
  }
  // templates: the TX tab lists the templates of the templates folder, sorted by path (the gallery drops what it cannot open)
  const QString templatesDir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/" + APPNAME + "/templates/";
  QDir().mkpath(templatesDir);
  const auto templateFile = [&](const QString &n) {return templatesDir + n + "." + tpl::nativeExtension;};
  const auto seedTemplate = [&](const QString &n)
  {
    tpl::TemplateDocument d;
    d.canvas = QRectF(0, 0, 320, 256);
    tpl::saveFile(templateFile(n), d);
  };
  for (const char *n : {"b", "c", "d"}) seedTemplate(n);
  if (!setPhase) seedTemplate("0-new");   // a template added since: it sorts in front of the others
  if (gonePhase) QFile::remove(templateFile("c"));
  globalInit();
  mainWindowPtr = new mainWindow;
  QTest::qWait(300);
  mainWindowPtr->init();
  mainWindowPtr->hide();
  mainWindowPtr->startRunning(false);   // no sound card receiver
  QTest::qWait(300);

  txWidget *txw = txWidgetPtr;
  rxWidget *rxw = rxWidgetPtr;
  imageViewer *tx = txw->getImageViewerPtr();
  auto txBox = [&](const char *n) {return txw->findChild<QComboBox *>(n);};
  auto txCheck = [&](const char *n) {return txw->findChild<QCheckBox *>(n);};
  auto txLine = [&](const char *n) {return txw->findChild<QLineEdit *>(n);};
  auto txText = [&](const char *n) {return txw->findChild<QPlainTextEdit *>(n);};
  QComboBox *mode = txBox("sstvModeComboBox"), *framing = txBox("sstvResizeComboBox"), *drmFraming = txBox("drmResizeComboBox");
  QComboBox *grid = txBox("sstvGridComboBox"), *drmGrid = txBox("drmGridComboBox"), *profile = txBox("drmProfileComboBox");
  QComboBox *qam = txBox("drmTxQAMComboBox"), *bandwidth = txBox("drmTxBandwidthComboBox"), *encoding = txBox("drmEncodingComboBox");
  QCheckBox *vox = txCheck("voxCheckBox"), *cw = txCheck("cwCheckBox"), *hybrid = txCheck("hybridCheckBox"), *useTemplate = txCheck("templateCheckBox");
  QTabWidget *txTabs = txw->findChild<QTabWidget *>("settingsTableWidget");
  QLineEdit *toCall = txLine("toCallLineEdit"), *op = txLine("operatorLineEdit"), *rsv = txLine("rsvLineEdit");
  QLineEdit *lat = txLine("latLineEdit"), *lon = txLine("lonLineEdit"), *place = txLine("placeLineEdit");
  QPlainTextEdit *cx = txText("xPlainTextEdit"), *cy = txText("yPlainTextEdit"), *cz = txText("zPlainTextEdit");
  QComboBox *rxMode = rxw->findChild<QComboBox *>("sstvModeComboBox"), *sensitivity = rxw->findChild<QComboBox *>("sensitivityComboBox");
  QComboBox *rxFormat = rxw->findChild<QComboBox *>("defaultImageFormatComboBox");
  QCheckBox *autoSave = rxw->findChild<QCheckBox *>("autoSaveCheckBox"), *autoSlant = rxw->findChild<QCheckBox *>("autoSlantAdjustCheckBox");
  QCheckBox *cleanCopy = rxw->findChild<QCheckBox *>("autoCleanCopyCheckBox");   // also save a noise-reduced copy (#218)
  QCheckBox *blanker = rxw->findChild<QCheckBox *>("noiseBlankerCheckBox"), *avgPhase = rxw->findChild<QCheckBox *>("avgPhaseCheckBox");   // #218
  QComboBox *pictureFilter = rxw->findChild<QComboBox *>("pictureFilterComboBox");   // Standard / Sharp / Sharpest (#235)
  QSpinBox *complete = rxw->findChild<QSpinBox *>("completeSpinBox");
  // the steps of the denoise chain (#218): Smoothing (off at first) is turned on, Line Fill and Tint Fix off, the other two stay on
  QCheckBox *nrSmooth = rxw->findChild<QCheckBox *>("nrSmoothingCheckBox"), *nrSharpen = rxw->findChild<QCheckBox *>("nrEdgeSharpenCheckBox");
  QCheckBox *nrFill = rxw->findChild<QCheckBox *>("nrLineFillCheckBox"), *nrFlat = rxw->findChild<QCheckBox *>("nrFlatCleanCheckBox");
  QCheckBox *nrTint = rxw->findChild<QCheckBox *>("nrTintFixCheckBox");
  const bool nrBoxes = nrSmooth && nrSharpen && nrFill && nrFlat && nrTint;
  QPushButton *quality = rxw->findChild<QPushButton *>("qualityButton");   // Quality Enhance (exp): the button that opens the dialog with the boxes above
  QDialog *qualityPanel = rxw->findChild<QDialog *>("qualityDialog");
  QSlider *qualitySlider = txw->findChild<QSlider *>("qualitySlider");
  QComboBox *scaleBox = txw->findChild<QComboBox *>("scaleComboBox");
  QComboBox *interleave = txBox("drmTxInterleaveComboBox"), *protection = txBox("drmTxProtectionComboBox");
  QComboBox *robMode = txBox("drmTxModeComboBox"), *reedSolomon = txBox("drmTxReedSolomonComboBox"), *templates = txBox("templatesComboBox");

  if (badSens) {
    printf("== RX/sensitivity=%d in the settings file\n", argc > 3 ? atoi(argv[3]) : 99);
    check(::sensitivity >= 0 && ::sensitivity < NUMBEROFSENSITIVITIES, QString("the sensitivity in use is a row of the table (%1)").arg(::sensitivity));
    check(rxMode && sensitivity && sensitivity->currentIndex() >= 0 && sensitivity->currentIndex() < NUMBEROFSENSITIVITIES, "and the box shows one of the settings");
    finish();
  }

  printf("== the tabs\n");
  check(mode && framing && drmFraming && grid && drmGrid && profile && qam && bandwidth && encoding && vox && cw && hybrid && useTemplate && txTabs,
        "the Transmit tab has the boxes");
  check(toCall && op && rsv && lat && lon && place && cx && cy && cz, "and the boxes of one QSO");
  check(rxMode && sensitivity && rxFormat && autoSave && autoSlant && cleanCopy && complete, "the Receive tab has the boxes");
  check(interleave && protection && robMode && reedSolomon && templates, "the DRM tab has the other option boxes and the template box");
  if (!(mode && framing && drmFraming && grid && drmGrid && profile && qam && bandwidth && encoding && vox && cw && hybrid && useTemplate && txTabs
        && toCall && op && rsv && lat && lon && place && cx && cy && cz && rxMode && sensitivity && rxFormat && autoSave && autoSlant && cleanCopy && complete && qualitySlider && scaleBox
        && interleave && protection && robMode && reedSolomon && templates))
    finish();
  check(profile->count() >= 2 && qam->count() >= 3 && bandwidth->count() >= 3 && sensitivity->count() == 4, "(the boxes have the items the test uses)");

  const int qamPick = differentFrom(qam, drmPFArray[0].params.qam, drmPFArray[1].params.qam);
  const int bwPick = differentFrom(bandwidth, drmPFArray[0].params.bandwith, drmPFArray[1].params.bandwith);
  const int rxModePick = 5, rxFormatPick = rxFormat->count() - 1;
  const int encodingPick = (avifWriteSupported() && !jp2) ? imageViewer::ENCAVIF : imageViewer::ENCJPEG2000;
  const drmTxParams &p0 = drmPFArray[0].params, &p1 = drmPFArray[1].params;
  const int ilPick = distinctPick(interleave, p0.interleaver, p1.interleaver), prPick = distinctPick(protection, p0.protection, p1.protection);
  const int rmPick = distinctPick(robMode, p0.robMode, p1.robMode), rsPick = distinctPick(reedSolomon, p0.reedSolomon, p1.reedSolomon);
  const int templateIdx = templates->findText("c");

  if (setPhase)
    {
      printf("\n== the settings are changed\n");
      check(!QSettings().contains("TX/sstvModeIndexTx"), "(a first run: nothing is saved yet)");
      pick(mode, kMode);
      pick(framing, 2);   // Fit
      pick(grid, 3);      // Grid 2x2
      vox->setChecked(true);
      cw->setChecked(true);
      hybrid->setChecked(true);
      useTemplate->setChecked(true);
      txTabs->setCurrentIndex(TRXDRM);
      pick(profile, 1);
      txw->reloadProfiles();   // Configuration > DRM was closed after a change of the profiles
      check(profile->currentIndex() == 1, QString("the profile box still shows its profile after the profiles were reloaded (%1)").arg(profile->currentIndex()));
      pick(qam, qamPick);
      pick(bandwidth, bwPick);
      pick(encoding, encodingPick);
      pick(interleave, ilPick);
      pick(protection, prPick);
      pick(robMode, rmPick);
      pick(reedSolomon, rsPick);
      check(templateIdx >= 0, "(the template box lists the seeded templates)");
      pick(templates, templateIdx);
      qualitySlider->setValue(15);
      pick(scaleBox, 3);   // 1/3
      // what belongs to one QSO
      toCall->setText("N0CALL");
      op->setText("Pat");
      rsv->setText("595");
      lat->setText("47 36.37N");
      lon->setText("122 19.93W");
      place->setText("Seattle, WA");
      cx->setPlainText("one");
      cy->setPlainText("two");
      cz->setPlainText("three");
      for (QLineEdit *e : {toCall, op, rsv, lat, lon, place}) emit e->editingFinished();
      for (QPlainTextEdit *e : {cx, cy, cz}) e->setPlainText(e->toPlainText());
      txw->slotGetParams();
      // the receiver
      sensitivity->setCurrentIndex(3);
      autoSave->click();
      autoSlant->click();
      check(!cleanCopy->isChecked(), "(the cleaned copy is off until the user asks for it)");
      cleanCopy->click();
      check(blanker && avgPhase && blanker->isChecked() && avgPhase->isChecked() && ::rxNoiseBlanker && ::rxAvgPhase, "(the noise blanker and the averaged phase are on until the user turns them off)");
      if (blanker) blanker->click();
      if (avgPhase) avgPhase->click();
      check(pictureFilter && pictureFilter->currentIndex() == 0 && ::rxPictureFilter == 0, "(the picture filter is Standard until the user chooses another)");
      check(avgPhase && avgPhase->isEnabled(), "(Av. Phase can be changed while the filter is Standard)");
      if (pictureFilter) pictureFilter->setCurrentIndex(2);
      check(avgPhase && !avgPhase->isEnabled() && !avgPhase->isChecked(), "Av. Phase is disabled (and keeps its choice) while the filter is Sharp or Sharpest");
      {
        const nr::Steps st = noiseReduce::steps();
        check(nrBoxes && !nrSmooth->isChecked() && nrSharpen->isChecked() && nrFill->isChecked() && nrFlat->isChecked() && nrTint->isChecked()
              && !st.bilateral && st.correction && st.fill && st.flatClean && st.neutral, "(Smoothing starts off, the other four denoise steps on)");
      }
      {
        bool inside = qualityPanel != nullptr && nrBoxes;
        for (QWidget *c : {(QWidget *)blanker, (QWidget *)avgPhase, (QWidget *)cleanCopy, (QWidget *)nrSmooth, (QWidget *)nrSharpen, (QWidget *)nrFill, (QWidget *)nrFlat, (QWidget *)nrTint})
          inside = inside && c && qualityPanel->isAncestorOf(c);
        check(inside, "noise blanker, averaged phase, Denoise and the five steps are in the Quality Enhance (exp) dialog");
      }
      check(quality && qualityPanel && qualityPanel->isHidden(), "(the Quality Enhance (exp) dialog starts closed)");
      if (quality) quality->click();
      check(quality && qualityPanel && qualityPanel->isVisible() && blanker->isVisibleTo(qualityPanel) && nrTint->isVisibleTo(qualityPanel), "the button opens the dialog: its boxes show");
      check(nrBoxes && nrSmooth->isEnabled() && nrTint->isEnabled(), "(the five steps are enabled while Denoise is checked)");
      if (nrBoxes) {nrSmooth->click(); nrFill->click(); nrTint->click();}   // Smoothing on, Line Fill and Tint Fix off
      {
        const nr::Steps st = noiseReduce::steps();
        check(st.bilateral && st.correction && !st.fill && st.flatClean && !st.neutral, "the denoise chain follows the boxes at once");
      }
      complete->setValue(60);
      rxFormat->setCurrentIndex(rxFormatPick);
      rxMode->setCurrentIndex(rxModePick);

      QTest::qWait(2500);   // the program saves a moment after the last change
      printf("\n== saved without a quit\n");
      QSettings qs;
      check(qs.value("TX/sstvModeIndexTx").toInt() == kMode, "the SSTV mode");
      check(qs.value("TX/framing").toInt() == 2 && qs.value("TX/gridLayout").toInt() == 3, "the framing and the grid");
      check(qs.value("TX/drmProfile").toInt() == 1 && qs.value("TX/drmQAM").toInt() == qamPick && qs.value("TX/drmBandWith").toInt() == bwPick, "the DRM profile and its options");
      check(qs.value("TX/drmInterLeaver").toInt() == ilPick && qs.value("TX/drmProtection").toInt() == prPick
            && qs.value("TX/drmRobMode").toInt() == rmPick && qs.value("TX/drmReedSolomon").toInt() == rsPick, "the DRM interleaver, protection, mode and Reed-Solomon");
      check(qs.value("TX/templateName").toString() == "c", QString("the template, by its name (%1)").arg(qs.value("TX/templateName").toString()));
      check(qs.value("TX/drmImageEncoding").toInt() == encodingPick && qs.value("TX/drmQuality").toInt() == 15 && qs.value("TX/drmScale").toInt() == 3,
            QString("the DRM encoding, quality and resolution (%1 / %2, %3 / 15, %4 / 3)").arg(qs.value("TX/drmImageEncoding").toInt()).arg(encodingPick).arg(qs.value("TX/drmQuality").toInt()).arg(qs.value("TX/drmScale").toInt()));
      check(qs.value("TX/useVOX").toBool() && qs.value("TX/useCW").toBool() && qs.value("TX/useHybrid").toBool() && qs.value("TX/useTemplate").toBool(), "VOX, CW, Hybrid and Template");
      check(qs.value("MAIN/transmissionModeIndex").toInt() == TRXDRM, "the SSTV / DRM tab");
      check(qs.value("RX/sensitivity").toInt() == 3 && !qs.value("RX/autoSave").toBool() && qs.value("RX/autoSlantAdjust").toBool(), "the receiver: sensitivity, auto save, auto slant");
      check(qs.value("RX/autoCleanCopy").toBool(), "the receiver: also save a cleaned copy");
      check(qs.value("RX/pictureFilter").toInt() == 2, "the receiver: the picture filter (Sharpest)");
      check(qs.contains("RX/noiseBlanker") && !qs.value("RX/noiseBlanker").toBool() && qs.contains("RX/avgPhase") && !qs.value("RX/avgPhase").toBool(),
            "the receiver: noise blanker and averaged phase off");
      check(qs.value("RX/nrSmoothing", false).toBool() && qs.value("RX/nrEdgeSharpen", false).toBool() && !qs.value("RX/nrLineFill", true).toBool()
            && qs.value("RX/nrFlatClean", false).toBool() && !qs.value("RX/nrTintFix", true).toBool(), "the receiver: the denoise steps (Line Fill and Tint Fix off)");
      check(qs.value("RX/minCompletion").toInt() == 60 && qs.value("RX/defaultImageFormat").toString() == rxFormat->itemText(rxFormatPick)
            && qs.value("RX/sstvModeIndexRx").toInt() == rxModePick, "the receiver: save if complete, picture format, mode");
      check(!qs.contains("TX/latitude") && !qs.contains("TX/longitude") && !qs.contains("TX/place"), "not the position or the place");
      finish();
    }

  printf("\n== the next start\n");
  check(sstvModeIndexTx == kMode && mode->currentIndex() == kMode, QString("the SSTV mode is back (%1)").arg(mode->currentText()));
  check(framing->currentIndex() == 2 && drmFraming->currentIndex() == 2 && tx->fitMode() == 2, "the framing, in both boxes and in the picture");
  check(grid->currentIndex() == 3 && txw->gridLayout == 3, "the grid");
  check(vox->isChecked() && cw->isChecked() && hybrid->isChecked() && useTemplate->isChecked(), "VOX, CW, Hybrid and Template");
  check(txTabs->currentIndex() == TRXDRM && transmissionModeIndex == TRXDRM, "the DRM tab");
  check(profile->currentIndex() == 1, "the DRM profile");
  if (gonePhase)
    {
      check(templates->count() > 0 && templates->currentIndex() >= 0, QString("the template is gone: another one is selected (%1)").arg(templates->currentText()));
      finish();
    }
  check(templates->currentText() == "c", QString("the template is back, although another one sorts in front of it (%1)").arg(templates->currentText()));
  check(interleave->currentIndex() == ilPick && protection->currentIndex() == prPick && robMode->currentIndex() == rmPick && reedSolomon->currentIndex() == rsPick,
        QString("the DRM interleaver, protection, mode and Reed-Solomon (%1 %2 %3 %4)").arg(interleave->currentIndex()).arg(protection->currentIndex()).arg(robMode->currentIndex()).arg(reedSolomon->currentIndex()));
  check(qam->currentIndex() == qamPick && bandwidth->currentIndex() == bwPick,
        QString("the DRM options are not replaced by profile 0 (QAM item %1, bandwidth item %2)").arg(qam->currentIndex()).arg(bandwidth->currentIndex()));
  // the quality and the resolution do not depend on the picture: the slider and the box show them at once
  check(encoding->currentIndex() == encodingPick && txw->qualityStep == 15 && qualitySlider->value() == 15 && scaleBox->currentIndex() == 3,
        QString("the DRM encoding, quality and resolution (%1, %2 / 15, slider %3, box %4 / 3)").arg(encoding->currentIndex()).arg(txw->qualityStep).arg(qualitySlider->value()).arg(scaleBox->currentIndex()));
  {
    QImage big(640, 480, QImage::Format_RGB32);   // noise: a real encode
    quint32 r = 12345;
    for (int y = 0; y < big.height(); y++)
      for (int x = 0; x < big.width(); x++) {r = r * 1664525u + 1013904223u; big.setPixel(x, y, 0xff000000u | (r >> 8));}
    // Hybrid is on (it was restored): a picture in DRM mode works out the transmit time through hybridCrypt (issue #155)
    QString bigFile = scratch + "/noise.png";
    big.save(bigFile);
    tx->openImage(bigFile, false, true, false, false);   // like File > Open: the viewer tells the TX tab
    QTest::qWait(3000);
    check(txw->qualityStep == 15 && qualitySlider->value() == 15 && scaleBox->currentIndex() == 3,
          QString("and a picture does not change them (%1, slider %2, box %3)").arg(txw->qualityStep).arg(qualitySlider->value()).arg(scaleBox->currentIndex()));
  }
  check(toCall->text().isEmpty() && op->text().isEmpty() && rsv->text().isEmpty(), "To, Op and RSV are empty");
  check(lat->text().isEmpty() && lon->text().isEmpty() && place->text().isEmpty(), "Lat, Long and Place are empty");
  check(cx->toPlainText().isEmpty() && cy->toPlainText().isEmpty() && cz->toPlainText().isEmpty(), "X, Y and Z are empty");
  check(sensitivity->currentIndex() == 3 && !autoSave->isChecked() && autoSlant->isChecked(), "the receiver: sensitivity, auto save, auto slant");
  check(complete->value() == 60 && rxFormat->currentIndex() == rxFormatPick && rxMode->currentIndex() == rxModePick, "the receiver: save if complete, picture format, mode");
  check(cleanCopy->isChecked() && ::autoCleanCopy, "the receiver: also save a cleaned copy");
  check(pictureFilter && pictureFilter->currentIndex() == 2 && ::rxPictureFilter == 2, "the receiver: the picture filter (Sharpest)");
  check(avgPhase && !avgPhase->isEnabled(), "after a restart Av. Phase is still disabled under Sharpest");
  check(blanker && avgPhase && !blanker->isChecked() && !avgPhase->isChecked() && !::rxNoiseBlanker && !::rxAvgPhase, "the receiver: noise blanker and averaged phase off");
  {
    const nr::Steps st = noiseReduce::steps();
    check(nrBoxes && nrSmooth->isChecked() && nrSharpen->isChecked() && !nrFill->isChecked() && nrFlat->isChecked() && !nrTint->isChecked()
          && st.bilateral && st.correction && !st.fill && st.flatClean && !st.neutral, "the receiver: the denoise steps, in the boxes and in the chain");
    check(nrBoxes && nrSmooth->isEnabled() && nrTint->isEnabled(), "the receiver: Denoise is checked, so the steps are enabled");
  }
  finish();
}
