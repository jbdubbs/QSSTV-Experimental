// The noise reduction in the REAL application objects (main window, receive tab, picture viewer), offscreen (issue #218):
//   gui <scratch-dir>
// 1. a saved received picture can be cleaned (canDenoise), a picture with no file, a DRM picture and a _clean copy cannot
// 2. the viewer's "Clean up noise" writes <name>_clean.png in a worker thread, the picture itself is not changed, the event loop keeps running meanwhile
// 3. "Denoise (exp)" of the Receive tab: a picture the receive tab saves (dispatcher::saveRxSSTVImage) comes with its _clean copy, which is also what the
//    Receive tab's picture shows when it is ready; without the setting nothing of that; a new picture started meanwhile is not overwritten
// 4. the viewer window's "Denoise (settings on receive tab)" check box shows a temporary denoised picture in the same window, writes no file, and the original is back unchecked
// 5. Fast / High Quality (issue #236): the SCUNet module row, the download from a fake local server (progress, check sum, cancel), the steps hidden once
//    installed, clean() using the module and falling back to the fast chain when it fails
// Built and run by tests/nr/gui.sh against an existing build-cmake tree (it links the application's object files).
#include <QtTest>
#include <QtWidgets>
#include <QtNetwork>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
// the application keeps what the test reads private (all of its headers see the define; the Qt headers were included before)
#define private public
#include "appglobal.h"
#include "configparams.h"
#include "dispatcher.h"
#include "directoriesconfig.h"
#include "mainwindow.h"
#include "rxwidget.h"
#include "sstvparam.h"
#include "imageviewer.h"
#include "extviewer.h"
#include "noisereduce.h"
#include "scunetmodule.h"
#undef private

static int passed = 0, failed = 0;
static void check(bool ok, const QString &what)
{
  printf("  %s %s\n", ok ? "ok  " : "FAIL", qPrintable(what));
  ok ? passed++ : failed++;
}

static QImage noisyPicture()
{
  QImage im(320, 256, QImage::Format_RGB32);
  quint32 r = 777;
  auto rnd = [&]() {r = r * 1664525u + 1013904223u; return int((r >> 16) & 0xff) - 128;};
  for (int y = 0; y < im.height(); y++)
    for (int x = 0; x < im.width(); x++)
      {
        const int base = 60 + x * 120 / im.width() + (y > 128 ? 40 : 0);
        im.setPixel(x, y, qRgb(qBound(0, base + rnd() / 3, 255), qBound(0, 90 + rnd() / 3, 255), qBound(0, 200 - y / 3 + rnd() / 3, 255)));
      }
  return im;
}

static bool waitFor(const QString &file, int ms)
{
  for (int t = 0; t < ms; t += 100)
    {
      if (QFileInfo::exists(file) && QFileInfo(file).size() > 0) return true;
      QTest::qWait(100);
    }
  return false;
}


// a small HTTP server on localhost for the module download: /manifest.json, the files, and /stall (sends part of a file and then waits)
class FakeServer : public QTcpServer
{
public:
  QMap<QString, QByteArray> files;
  FakeServer() {connect(this, &QTcpServer::newConnection, [this]() {while (QTcpSocket *c = nextPendingConnection()) handle(c);});}
  void handle(QTcpSocket *c)
  {
    connect(c, &QTcpSocket::readyRead, [this, c]()
    {
      const QByteArray req = c->readAll();
      const QString path = QString::fromLatin1(req.split(' ').value(1)).section('?', 0, 0);
      if (path == "/latest/manifest.json")       // like GitHub: the manifest is redirected to a signed address elsewhere
        {
          c->write("HTTP/1.1 302 Found\r\nLocation: /signed/abc?sig=1\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"); c->disconnectFromHost(); return;
        }
      if (path == "/stall")
        {
          c->write("HTTP/1.1 200 OK\r\nContent-Length: 100000000\r\n\r\n" + QByteArray(100000, 'x'));
          return;                                   // and nothing more
        }
      if (!files.contains(path)) {c->write("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"); c->disconnectFromHost(); return;}
      const QByteArray b = files.value(path);
      c->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(b.size()) + "\r\nConnection: close\r\n\r\n" + b);
      c->disconnectFromHost();
    });
  }
};

static QByteArray manifest(const QMap<QString, QByteArray> &f, const QString &exec, bool badSum, const QString &stallName = QString(), int version = 7)
{
  QJsonArray arr;
  for (auto it = f.begin(); it != f.end(); ++it)
    {
      QJsonObject o;
      o["name"] = it.key();
      o["url"] = "files/" + it.key();     // relative to the address of the manifest (not to where a redirect leads)
      QByteArray sum = QCryptographicHash::hash(it.value(), QCryptographicHash::Sha256).toHex();
      if (badSum) sum = QByteArray(64, '0');
      o["sha256"] = QString::fromLatin1(sum);
      o["size"] = it.value().size();
      o["exec"] = it.key() == exec;
      if (it.key() == stallName) {o["url"] = "/stall"; o["size"] = 100000000;}
      arr.append(o);
    }
  QJsonObject plat; plat["files"] = arr;
  QJsonObject plats; plats[scunetModule::platformKey()] = plat;
  QJsonObject root; root["version"] = version; root["platforms"] = plats;
  return QJsonDocument(root).toJson();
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
  mainWindowPtr->startRunning(false);
  QTest::qWait(300);

  const QString dir = scratch + "/rx";
  QDir().mkpath(dir);
  rxSSTVImagesPath = dir + "/";
  imageViewer *v = rxWidgetPtr->getImageViewerPtr();
  transmissionModeIndex = TRXSSTV;

  printf("== what can be cleaned\n");
  const QString pic = dir + "/M2_20261201_120000.png";
  noisyPicture().save(pic);
  v->setFilename("");
  check(!v->canDenoise(), "a picture without a file cannot be cleaned");
  v->setFilename(pic);
  check(v->canDenoise(), "a saved received picture can");
  transmissionModeIndex = TRXDRM;
  check(!v->canDenoise(), "not in the DRM tab");
  transmissionModeIndex = TRXSSTV;
  v->setFilename(dir + "/M2_20261201_120000_clean.png");
  check(!v->canDenoise(), "a _clean copy is not cleaned again");

  printf("\n== Clean up noise\n");
  v->setFilename(pic);
  QFile f(pic); f.open(QIODevice::ReadOnly); const QByteArray before = f.readAll(); f.close();
  const QString clean = dir + "/M2_20261201_120000_clean.png";
  QElapsedTimer t; t.start();
  QTimer tick; int ticks = 0; QObject::connect(&tick, &QTimer::timeout, [&]() {ticks++;}); tick.start(10);   // the event loop must keep going
  v->slotDenoise();
  check(waitFor(clean, 30000), "the cleaned copy is written");
  QTest::qWait(300);
  QFile g(pic); g.open(QIODevice::ReadOnly);
  check(g.readAll() == before, "the picture itself is unchanged");
  check(ticks > 3, QString("the window went on while it worked (%1 timer ticks, %2 ms)").arg(ticks).arg(t.elapsed()));
  QImage a(pic), b(clean);
  check(!b.isNull() && b.size() == a.size(), "the copy is a picture as large as the original");
  double d = 0; for (int y = 0; y < a.height(); y += 3) for (int x = 0; x < a.width(); x += 3) d += qAbs(qGray(a.pixel(x, y)) - qGray(b.pixel(x, y)));
  check(d > 0, "and it is not the same picture");

  printf("\n== Also save a cleaned copy\n");
  autoSave = true;
  v->createImage(QSize(320, 256), Qt::gray, false);
  for (int y = 0; y < 256; y++) memcpy(v->getScanLineAddress(y), noisyPicture().constScanLine(y), 320 * 4);   // a picture the receiver "received"
  QSet<QString> have;
  for (const QFileInfo &fi : QDir(dir).entryInfoList(QDir::Files)) have.insert(fi.fileName());
  autoCleanCopy = false;
  dispatcherPtr->saveRxSSTVImage(M2);
  QTest::qWait(1500);
  QStringList fresh;
  for (const QFileInfo &fi : QDir(dir).entryInfoList(QDir::Files)) if (!have.contains(fi.fileName())) fresh << fi.fileName();
  check(fresh.size() == 1 && !fresh.first().contains("_clean"), "off: a received picture is saved alone (" + fresh.join(",") + ")");
  autoCleanCopy = true;
  rxWidgetPtr->findChild<QCheckBox *>("autoCleanCopyCheckBox")->setChecked(true);   // the steps under it only work while it is checked
  QTest::qWait(1100);   // the file name has the second in it
  have.clear();
  for (const QFileInfo &fi : QDir(dir).entryInfoList(QDir::Files)) have.insert(fi.fileName());
  v->createImage(QSize(320, 256), Qt::gray, false);
  for (int y = 0; y < 256; y++) memcpy(v->getScanLineAddress(y), noisyPicture().constScanLine(y), 320 * 4);
  dispatcherPtr->saveRxSSTVImage(M2);
  fresh.clear();
  for (int w = 0; w < 300 && fresh.size() < 2; w++)
    {
      QTest::qWait(100);
      fresh.clear();
      for (const QFileInfo &fi : QDir(dir).entryInfoList(QDir::Files)) if (!have.contains(fi.fileName())) fresh << fi.fileName();
    }
  fresh.sort();
  check(fresh.size() == 2 && fresh.last().endsWith("_clean.png") && fresh.first() + "" != fresh.last()
        && fresh.last().startsWith(fresh.first().left(fresh.first().lastIndexOf('.'))), "on: the picture and its _clean copy (" + fresh.join(", ") + ")");

  QTest::qWait(800);
  {
    QImage shown = v->displayedImage.convertToFormat(QImage::Format_RGB32);
    QImage cleanFile(dir + "/" + fresh.last());
    check(!cleanFile.isNull() && shown == cleanFile.convertToFormat(QImage::Format_RGB32), "and the Receive tab's picture is that denoised picture");
  }

  printf("\n== the boxes under Denoise (Quality Enhance (exp)) run the chain again on the picture shown\n");
  {
    QCheckBox *smooth = rxWidgetPtr->findChild<QCheckBox *>("nrSmoothingCheckBox"), *sharpen = rxWidgetPtr->findChild<QCheckBox *>("nrEdgeSharpenCheckBox");
    QCheckBox *blanker = rxWidgetPtr->findChild<QCheckBox *>("noiseBlankerCheckBox");
    const QString cleanPath = dir + "/" + fresh.last();
    const QImage shown0 = v->displayedImage.convertToFormat(QImage::Format_RGB32);
    auto shownNow = [&]() {return v->displayedImage.convertToFormat(QImage::Format_RGB32);};
    auto fileNow = [&]() {return QImage(cleanPath).convertToFormat(QImage::Format_RGB32);};
    // waits until the picture shown is `want` and stays so for a moment (a late job of an older setting would replace it)
    auto settlesOn = [&](const QImage &want) {
      for (int w = 0; w < 300; w++) {QTest::qWait(100); if (shownNow() == want) break;}
      QTest::qWait(1500);
      return shownNow() == want;
    };
    if (smooth && sharpen && blanker && !smooth->isChecked() && sharpen->isChecked())   // Smoothing starts off, Edge Sharpen on
      {
        smooth->click();
        const QImage want = noiseReduce::clean(noisyPicture(), v->confidenceMap());      // the picture as received, with the steps now chosen (Smoothing on)
        check(want != shown0, "(Smoothing on makes another picture)");
        check(settlesOn(want), "Smoothing on: the picture shown is denoised again, from the picture as received");
        check(fileNow() == want, "and its _clean copy is saved again");
        smooth->click();
        check(settlesOn(shown0) && fileNow() == shown0, "Smoothing off again: the first denoised picture, shown and saved");
        smooth->click(); smooth->click(); smooth->click();           // quick clicks: the last setting wins (Smoothing on)
        const QImage want2 = noiseReduce::clean(noisyPicture(), v->confidenceMap());
        check(want2 == want && settlesOn(want2) && fileNow() == want2, "three quick clicks on Smoothing: the picture of the last setting (on), shown and saved");
        smooth->click();
        check(settlesOn(shown0), "Smoothing off again");
        // Edge Sharpen acts only on edges the gate finds (none in this test picture): the chain runs again and gives the same picture
        sharpen->click();
        check(settlesOn(shown0), "Edge Sharpen off: denoised again (no edges here: the same picture)");
        sharpen->click();
        QTest::qWait(3000);                                          // that run ends and writes the copy
        const QDateTime saved = QFileInfo(cleanPath).lastModified();
        QTest::qWait(1100);
        blanker->click();
        QTest::qWait(2500);
        check(shownNow() == shown0 && QFileInfo(cleanPath).lastModified() == saved, "Noise Blanker (an audio box): nothing is denoised again");
        blanker->click();
        rxWidgetPtr->findChild<QCheckBox *>("autoCleanCopyCheckBox")->setChecked(true);   // a click on the Receive tab reads every box (now and when
        autoCleanCopy = true;                                                              // it saves the settings): the test had set this one without its box
      }
    else check(false, "the boxes are there, Smoothing off and Edge Sharpen on");
  }

  printf("\n== a new picture started while it was denoising\n");
  QTest::qWait(1100);
  have.clear();
  for (const QFileInfo &fi : QDir(dir).entryInfoList(QDir::Files)) have.insert(fi.fileName());
  v->createImage(QSize(320, 256), Qt::gray, false);
  for (int y = 0; y < 256; y++) memcpy(v->getScanLineAddress(y), noisyPicture().constScanLine(y), 320 * 4);
  dispatcherPtr->saveRxSSTVImage(M2);
  v->createImage(QSize(320, 256), QColor(10, 200, 10), false);   // the next picture starts at once
  fresh.clear();
  for (int w = 0; w < 300 && fresh.size() < 2; w++)
    {
      QTest::qWait(100);
      fresh.clear();
      for (const QFileInfo &fi : QDir(dir).entryInfoList(QDir::Files)) if (!have.contains(fi.fileName())) fresh << fi.fileName();
    }
  QTest::qWait(500);
  check(fresh.size() == 2, "the copy of the first picture is still saved (" + fresh.join(", ") + ")");
  check(v->displayedImage.pixelColor(160, 128) == QColor(10, 200, 10), "and the new picture is left alone");

  printf("\n== the wording\n");
  {
    // the boxes are in the Quality Enhance (exp) dialog, without the (exp) tag: the button on the Receive tab opens it
    auto txt = [&](const char *n) {QCheckBox *c = rxWidgetPtr->findChild<QCheckBox *>(n); return c ? c->text() : QString("(missing)");};
    check(txt("autoCleanCopyCheckBox") == "Denoise (image chain)" && txt("noiseBlankerCheckBox") == "Noise Blanker (audio chain)" && txt("avgPhaseCheckBox") == "Av. Phase (audio chain)",
          "the dialog: Denoise (image chain), Noise Blanker (audio chain), Av. Phase (audio chain)");
    check(txt("nrSmoothingCheckBox") == "Smoothing" && txt("nrEdgeSharpenCheckBox") == "Edge Sharpen" && txt("nrLineFillCheckBox") == "Line Fill"
          && txt("nrFlatCleanCheckBox") == "Flat Clean" && txt("nrTintFixCheckBox") == "Tint Fix", "and the five steps, none with (exp)");
    QCheckBox *nb = rxWidgetPtr->findChild<QCheckBox *>("noiseBlankerCheckBox"), *ap = rxWidgetPtr->findChild<QCheckBox *>("avgPhaseCheckBox");
    check(nb && nb->isChecked() && ap && ap->isChecked(), "Noise Blanker and Av. Phase are on");
  }
  check(v->denoiseAct->text() == "Denoise (&Exp)", "the menu: Denoise (Exp)");

  if (qEnvironmentVariableIsSet("NR_SHOT"))   // a look at the Receive tab
    {
      rxWidgetPtr->resize(520, 420); rxWidgetPtr->show(); QTest::qWait(300);
      rxWidgetPtr->grab().save(qEnvironmentVariable("NR_SHOT") + "-receive.png");
      rxWidgetPtr->hide();
    }
  {
    // the order of the settings: Auto Slant, Autosave, the Quality Enhance (exp) button, Sensitivity, Mode, Default Image format
    QGridLayout *gl = nullptr;   // the settings are in a grid layout somewhere below the tab: the one that holds the Autosave box
    QWidget *autoSaveBox = rxWidgetPtr->findChild<QWidget *>("autoSaveCheckBox");
    for (QGridLayout *l : rxWidgetPtr->findChildren<QGridLayout *>()) if (l->indexOf(autoSaveBox) >= 0) gl = l;
    auto rowOf = [&](const char *name) {QWidget *w = rxWidgetPtr->findChild<QWidget *>(name); int idx = gl ? gl->indexOf(w) : -1; int r = -1, c, rs, cs; if (idx >= 0) gl->getItemPosition(idx, &r, &c, &rs, &cs); return r;};
    const int ra = rowOf("autoSlantAdjustCheckBox"), rb = rowOf("autoSaveCheckBox"), rq = rowOf("qualityButton"), rd = rowOf("sensitivityComboBox"), re = rowOf("sstvModeComboBox"), rf = rowOf("defaultImageFormatComboBox");
    check(gl && ra < rb && rb + 1 == rq && rq < rd && rd < re && re < rf, QString("the Quality Enhance (exp) row is just under Autosave (rows %1 %2 %3 %4 %5 %6)").arg(ra).arg(rb).arg(rq).arg(rd).arg(re).arg(rf));
    QPushButton *button = rxWidgetPtr->findChild<QPushButton *>("qualityButton");
    QDialog *dlg = rxWidgetPtr->findChild<QDialog *>("qualityDialog");
    check(button && button->text() == "Options" && dlg && dlg->isHidden(), "it is an Options button, and the dialog is closed at first");
    QLabel *qlabel = rxWidgetPtr->findChild<QLabel *>("qualityLabel");
    check(qlabel && qlabel->text() == "Quality Enhance (exp)" && rowOf("qualityLabel") == rq, "with the label Quality Enhance (exp) in front, on the same row");
    if (button && dlg) {button->click(); QTest::qWait(200);}
    check(dlg && dlg->isVisible() && dlg->windowTitle() == "Quality Enhance (experimental)", "the button opens the dialog, titled Quality Enhance (experimental)");
    // in the dialog: Noise Blanker, Av. Phase, Denoise, and the five steps, in that order; every box is in it, none on the tab
    QStringList order;
    if (dlg && dlg->layout())
      for (int i = 0; i < dlg->layout()->count(); i++)
        {
          QLayoutItem *it = dlg->layout()->itemAt(i);
          if (QWidget *w = it->widget()) order << w->objectName();
          else if (it->layout() && it->layout()->count() && it->layout()->itemAt(0)->widget()) order << it->layout()->itemAt(0)->widget()->objectName();
        }
    order.removeAll(QString());
    check(order.mid(0, 9) == QStringList({"noiseBlankerCheckBox", "avgPhaseCheckBox", "autoCleanCopyCheckBox", "scunetWidget", "nrSmoothingCheckBox", "nrEdgeSharpenCheckBox", "nrLineFillCheckBox", "nrFlatCleanCheckBox", "nrTintFixCheckBox"}),
          "the dialog: Noise Blanker, Av. Phase, Denoise, SCUNet module row, Smoothing, Edge Sharpen, Line Fill, Flat Clean, Tint Fix (" + order.join(",") + ")");
    // the steps only work while Denoise is checked
    QCheckBox *dn = rxWidgetPtr->findChild<QCheckBox *>("autoCleanCopyCheckBox");
    const QStringList steps = {"nrSmoothingCheckBox", "nrEdgeSharpenCheckBox", "nrLineFillCheckBox", "nrFlatCleanCheckBox", "nrTintFixCheckBox"};
    auto stepsEnabled = [&](bool want) {for (const QString &n : steps) {QCheckBox *c = rxWidgetPtr->findChild<QCheckBox *>(n); if (!c || c->isEnabled() != want) return false;} return true;};
    check(dn && dn->isChecked() && stepsEnabled(true), "Denoise checked: the five steps can be changed");
    if (dn) {dn->click(); QTest::qWait(100);}
    check(dn && !dn->isChecked() && stepsEnabled(false), "Denoise unchecked: the five steps are greyed out");
    if (dn) {dn->click(); QTest::qWait(100);}
    check(dn && dn->isChecked() && stepsEnabled(true), "checked again: they are back");
    if (dlg) dlg->hide();
  }

  printf("\n== the viewer window\n");
  {
    QStringList before; for (const QFileInfo &fi : QDir(dir).entryInfoList(QDir::Files)) before << fi.fileName();
    extViewer *ev = new extViewer(nullptr);
    ev->setup(pic);
    QCheckBox *cb = ev->findChild<QCheckBox *>("denoiseCheckBox");
    imageViewer *iv = ev->findChild<imageViewer *>("imViewer");
    check(cb && cb->isHidden(), "the check box is not there for a picture that cannot be denoised");
    ev->setDenoisable(true);
    check(cb && !cb->isHidden() && cb->text() == "Denoise (settings on receive tab)", "it is there for a received picture, labeled Denoise (settings on receive tab)");
    const QImage original = *iv->getImagePtr();
    cb->setChecked(true);
    bool changed = false;
    for (int w = 0; w < 300 && !changed; w++) {QTest::qWait(100); changed = !(*iv->getImagePtr()).isNull() && *iv->getImagePtr() != original;}
    check(changed, "checked: the window shows another picture (the denoised one)");
    QLineEdit *line = ev->findChild<QLineEdit *>("lineEdit");
    check(line && line->text().contains("denoised"), "and says so under the picture (" + (line ? line->text() : QString()) + ")");
    const QImage denoised = *iv->getImagePtr();
    cb->setChecked(false);
    check(*iv->getImagePtr() == original, "unchecked: the original is back");
    cb->setChecked(true);
    check(*iv->getImagePtr() == denoised, "checked again: the same denoised picture at once");
    {
      QCheckBox *smooth = rxWidgetPtr->findChild<QCheckBox *>("nrSmoothingCheckBox");
      smooth->click();                                             // Smoothing on
      bool redone = false;
      for (int w = 0; w < 300 && !redone; w++) {QTest::qWait(100); redone = *iv->getImagePtr() != denoised && *iv->getImagePtr() != original;}
      check(redone, "an image box under Quality Enhance (exp): the window denoises again");
      smooth->click();                                             // off again
      bool back = false;
      for (int w = 0; w < 300 && !back; w++) {QTest::qWait(100); back = *iv->getImagePtr() == denoised;}
      check(back, "and off again: the first denoised picture");
      cb->setChecked(false);
      smooth->click(); QTest::qWait(1500);
      check(*iv->getImagePtr() == original, "unchecked: a box change leaves the original shown");
      smooth->click();
      cb->setChecked(true);
      back = false;
      for (int w = 0; w < 300 && !back; w++) {QTest::qWait(100); back = *iv->getImagePtr() == denoised;}
      check(back, "checked again: denoised with the steps now chosen");
    }
    if (qEnvironmentVariableIsSet("NR_SHOT"))   // a look at the window: NR_SHOT=/path/prefix tests/nr/gui.sh
      {
        ev->resize(560, 460); ev->show(); QTest::qWait(300);
        ev->grab().save(qEnvironmentVariable("NR_SHOT") + "-denoised.png");
        cb->setChecked(false); QTest::qWait(300);
        ev->grab().save(qEnvironmentVariable("NR_SHOT") + "-original.png");
        cb->setChecked(true); QTest::qWait(300);
      }
    QStringList after; for (const QFileInfo &fi : QDir(dir).entryInfoList(QDir::Files)) after << fi.fileName();
    check(before == after, "no file was written");
    ev->done(0);
    delete ev;
    after.clear(); for (const QFileInfo &fi : QDir(dir).entryInfoList(QDir::Files)) after << fi.fileName();
    check(before == after, "and none when the window is closed");
  }

  printf("\n== Fast / High Quality (SCUNet module)\n");
  {
    const QString mod = scratch + "/module";
    qputenv("QSSTV_SCUNET_DIR", mod.toLocal8Bit());
    FakeServer srv;
    check(srv.listen(QHostAddress::LocalHost), "fake module server is listening");
    const QString base = "http://127.0.0.1:" + QString::number(srv.serverPort());
    qputenv("QSSTV_SCUNET_MANIFEST", (base + "/latest/manifest.json").toLocal8Bit());
    QMap<QString, QByteArray> good;
    good["qsstv-scunet"] = "#!/bin/sh\necho PROGRESS 1 1\ncp \"$1\" \"$2\"\n";     // the "module": returns the picture unchanged
    good["scunet256.onnx"] = QByteArray(300000, 'm');
    srv.files["/latest/files/qsstv-scunet"] = good["qsstv-scunet"];
    srv.files["/latest/files/scunet256.onnx"] = good["scunet256.onnx"];

    QDialog *dlg = rxWidgetPtr->findChild<QDialog *>("qualityDialog");
    QComboBox *mode = rxWidgetPtr->findChild<QComboBox *>("qualityModeComboBox");
    QWidget *row = rxWidgetPtr->findChild<QWidget *>("scunetWidget");
    QPushButton *dl = rxWidgetPtr->findChild<QPushButton *>("scunetDownloadButton"), *cancel = rxWidgetPtr->findChild<QPushButton *>("scunetCancelButton");
    QLabel *status = rxWidgetPtr->findChild<QLabel *>("scunetStatusLabel");
    const QStringList steps = {"nrSmoothingCheckBox", "nrEdgeSharpenCheckBox", "nrLineFillCheckBox", "nrFlatCleanCheckBox", "nrTintFixCheckBox"};
    auto stepsShown = [&](bool want) {for (const QString &n : steps) {QCheckBox *c = rxWidgetPtr->findChild<QCheckBox *>(n); if (!c || c->isHidden() == want) return false;} return true;};
    auto waitDone = [&](int ms) {for (int t = 0; t < ms && !scunetModule::isInstalled() && !(status && status->text().startsWith("Download failed")); t += 50) QTest::qWait(50);};
    if (dlg) {dlg->show(); QTest::qWait(100);}
    QCheckBox *dnBox = rxWidgetPtr->findChild<QCheckBox *>("autoCleanCopyCheckBox");
    QHBoxLayout *drow = nullptr;      // the line of Denoise holds its check box and then the Fast / High Quality box
    for (QHBoxLayout *l : dlg->findChildren<QHBoxLayout *>()) if (dnBox && l->indexOf(dnBox) >= 0) drow = l;
    check(drow && mode && drow->indexOf(mode) == drow->indexOf(dnBox) + 1, "Fast / High Quality is on the line of Denoise, to the right of its label");
    check(!dlg->findChildren<QLabel *>().isEmpty() && [&]() {for (QLabel *l : dlg->findChildren<QLabel *>()) if (l->buddy() == mode || l->text().startsWith("Denoise Quality")) return false; return true;}(), "and has no label of its own");
    if (dnBox && mode)
      {
        const bool wasOn = dnBox->isChecked();
        if (!wasOn) dnBox->click();
        QTest::qWait(100);
        const bool enabledOn = mode->isEnabled();
        dnBox->click(); QTest::qWait(100);
        const bool enabledOff = mode->isEnabled();
        dnBox->click(); QTest::qWait(100);
        check(enabledOn && !enabledOff && mode->isEnabled(), "available while Denoise is checked, greyed out when it is not");
        if (!wasOn) {dnBox->click(); QTest::qWait(100);}
      }
    check(mode && mode->count() == 2 && mode->itemText(0) == "Fast" && mode->itemText(1) == "High Quality", "the choice is Fast / High Quality");
    check(mode && mode->currentIndex() == 0 && noiseReduce::qualityMode() == 0 && row && row->isHidden() && stepsShown(true), "Fast at first: no module row, all the steps");
    const QImage in = noisyPicture();
    const QImage fast = noiseReduce::clean(in);
    check(!fast.isNull() && fast != in, "Fast cleans with the chain of the program");

    if (mode) mode->setCurrentIndex(1);
    QTest::qWait(100);
    check(noiseReduce::qualityMode() == 1 && row && !row->isHidden() && dl && !dl->isHidden() && status && status->text().contains("not installed"), "High Quality without the module: it says so and offers Download");
    check(stepsShown(true), "the steps stay while the module is missing (the fast chain still runs)");
    check(!noiseReduce::usingHighQuality() && noiseReduce::clean(in) == fast, "and the fast chain still does the work");

    // a wrong check sum: nothing is installed, nothing is left behind
    srv.files["/signed/abc"] = manifest(good, "qsstv-scunet", true);
    if (dl) dl->click();
    waitDone(5000);
    check(status && status->text().startsWith("Download failed") && status->text().contains("check sum") && !scunetModule::isInstalled(), "a wrong check sum is refused: " + (status ? status->text() : QString()));
    check(!QFileInfo::exists(mod) && !QFileInfo::exists(mod + ".part"), "and nothing is left on the disk");
    check(dl && !dl->isHidden(), "the Download button is back");

    // cancel: a file that never ends
    srv.files["/signed/abc"] = manifest(good, "qsstv-scunet", false, "scunet256.onnx");
    if (dl) dl->click();
    QTest::qWait(600);
    check(cancel && !cancel->isHidden() && dl && dl->isHidden() && rxWidgetPtr->findChild<QProgressBar *>("scunetProgressBar") && !rxWidgetPtr->findChild<QProgressBar *>("scunetProgressBar")->isHidden(), "while downloading: progress bar and Cancel, no Download button");
    if (cancel) cancel->click();
    QTest::qWait(300);
    check(status && status->text() == "Download canceled" && !scunetModule::isInstalled() && !QFileInfo::exists(mod + ".part") && dl && !dl->isHidden(), "Cancel stops it and leaves nothing: " + (status ? status->text() : QString()));

    // the real thing
    srv.files["/signed/abc"] = manifest(good, "qsstv-scunet", false);
    if (dl) dl->click();
    waitDone(8000);
    check(scunetModule::isInstalled() && scunetModule::installedVersion() == "7", "the module is installed (version 7)");
    check(status && status->text().contains("installed (version 7)") && dl && dl->isHidden(), "the row says so and the Download button is gone");
    check(stepsShown(false), "High Quality with the module: the steps of the chain are hidden");
    QCheckBox *dn = rxWidgetPtr->findChild<QCheckBox *>("autoCleanCopyCheckBox");
    check(dn && !dn->isHidden(), "Denoise itself stays");
    check(QFileInfo(mod + "/qsstv-scunet").isExecutable() && QFileInfo(mod + "/scunet256.onnx").size() == 300000, "files in place, the helper is executable");
    check(noiseReduce::usingHighQuality() && noiseReduce::clean(in) == in.convertToFormat(QImage::Format_RGB32), "clean() hands the picture to the module");
    check(noiseReduce::lastHighQualityError().isEmpty(), "with no error");

    // a newer module in the repository: opening the dialog asks, the row offers Update, Update installs it
    QPushButton *options = rxWidgetPtr->findChild<QPushButton *>("qualityButton");
    check(scunetModule::isNewerVersion("8", "7") && scunetModule::isNewerVersion("7.1", "7") && scunetModule::isNewerVersion("10", "9") &&
          !scunetModule::isNewerVersion("7", "7") && !scunetModule::isNewerVersion("6", "7") && !scunetModule::isNewerVersion("", "7") && !scunetModule::isNewerVersion("x", "7"),
          "isNewerVersion compares number by number");
    if (dlg) dlg->hide();
    srv.files["/signed/abc"] = manifest(good, "qsstv-scunet", false, QString(), 8);
    if (options) options->click();
    for (int t = 0; t < 5000 && !(status && status->text().contains("is available")); t += 50) QTest::qWait(50);
    check(status && status->text().contains("installed (version 7); version 8 is available"), "a newer module: the row says so: " + (status ? status->text() : QString()));
    check(dl && !dl->isHidden() && dl->text() == "Update", "and the button reads Update");
    check(scunetModule::installedVersion() == "7", "nothing is installed by the question");
    if (dl) dl->click();
    for (int t = 0; t < 8000 && scunetModule::installedVersion() != "8"; t += 50) QTest::qWait(50);
    QTest::qWait(100);
    check(scunetModule::isInstalled() && scunetModule::installedVersion() == "8" && status && status->text().contains("installed (version 8)") && !status->text().contains("available") && dl && dl->isHidden(),
          "Update installed version 8, the button is gone: " + (status ? status->text() : QString()));

    // the module fails: the fast chain
    QFile h(mod + "/qsstv-scunet"); h.open(QIODevice::WriteOnly); h.write("#!/bin/sh\necho broken >&2\nexit 1\n"); h.close();
    h.setPermissions(h.permissions() | QFileDevice::ExeOwner);
    check(noiseReduce::clean(in) == fast && noiseReduce::lastHighQualityError().contains("broken"), "a module that fails falls back to the fast chain: " + noiseReduce::lastHighQualityError());

    // back to Fast: the steps come back, and the setting is saved
    if (mode) mode->setCurrentIndex(0);
    QTest::qWait(100);
    check(stepsShown(true) && row && row->isHidden() && !noiseReduce::usingHighQuality(), "Fast again: the steps are back");
    mode->setCurrentIndex(1); QTest::qWait(100);
    rxWidgetPtr->writeSettings();
    check(QSettings().value("RX/qualityMode").toInt() == 1, "the choice is saved (RX/qualityMode)");
    mode->setCurrentIndex(0); QTest::qWait(100);
    rxWidgetPtr->writeSettings();
    check(QSettings().value("RX/qualityMode").toInt() == 0, "and Fast too");
    if (dlg) dlg->hide();
  }

  printf("\n%d passed, %d failed\n", passed, failed);
  fflush(stdout);
  _exit(failed ? 1 : 0);
}
