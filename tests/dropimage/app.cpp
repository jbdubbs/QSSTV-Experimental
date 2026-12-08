// Pictures dragged from a file manager or the desktop onto the TX picture (issue #230), in the REAL application objects, offscreen:
//   app <scratch-dir>
//   - a drag of picture files (or of picture data with no file) is accepted, one of text files or a remote URL is refused
//   - a drop on a single picture makes it the TX picture, as the Open button does
//   - on a grid the file lands in the cell under the pointer, more files fill the cells after it, what does not fit is left out
//   - a running transmission refuses the drop (status bar line), the picture stays
//   - a file that is not a picture under a picture name: a message, no crash
// Built and run by tests/dropimage/app.sh against an existing build-cmake tree (it links the application's object files).
#include <QtTest>
#include <QtWidgets>
#include <QDir>
#include <atomic>
#include <memory>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
#define private public
#define protected public
#include "imageviewer.h"
#undef private
#undef protected
#include "appglobal.h"
#include "directoriesconfig.h"
#include "imagematrix.h"
#include "gallerywidget.h"
#include "dispatcher.h"
#include "mainwindow.h"
#include "txfunctions.h"
#include "txwidget.h"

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
static bool waitFor(std::function<bool()> f, int ms)
{
  QElapsedTimer t; t.start();
  while (t.elapsed() < ms) { if (f()) return true; QTest::qWait(5); }
  return f();
}

static QMimeData *urlsOf(const QStringList &files)
{
  QMimeData *md = new QMimeData;
  QList<QUrl> urls;
  for (const QString &f : files) urls << (f.contains("://") ? QUrl(f) : QUrl::fromLocalFile(f));
  md->setUrls(urls);
  return md;
}
// what a file manager does: enter, move, drop. Returns whether the drop was taken.
static bool dragEnter(imageViewer *v, const QMimeData *md, const QPoint &pos)
{
  QDragEnterEvent e(pos, Qt::CopyAction, md, Qt::LeftButton, Qt::NoModifier);
  e.ignore();
  QCoreApplication::sendEvent(v, &e);
  return e.isAccepted();
}
static bool dropAt(imageViewer *v, const QMimeData *md, const QPoint &pos)
{
  dragEnter(v, md, pos);
  QDropEvent e(QPointF(pos), Qt::CopyAction, md, Qt::LeftButton, Qt::NoModifier);
  e.ignore();
  QCoreApplication::sendEvent(v, &e);
  return e.isAccepted();
}
// the middle of grid cell (col,row) as the picture is laid out in the widget now
static QPoint cellCentre(imageViewer *v, int col, int row)
{
  const QRect r = v->pictureRect();
  return QPoint(r.left() + (2 * col + 1) * r.width() / (2 * v->gridColumns()), r.top() + (2 * row + 1) * r.height() / (2 * v->gridRowCount()));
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

  imageViewer *v = txWidgetPtr->getImageViewerPtr();
  check(v != nullptr, "the TX picture exists");
  if (!v) finish();
  transmissionModeIndex = TRXSSTV;
  txWidgetPtr->changeTransmissionMode(TRXSSTV);
  v->resize(480, 400);

  // files
  const QString dir = scratch + "/files";
  QDir().mkpath(dir);
  auto makePng = [&](const QString &name, QColor c, const char *fmt = "PNG")
  {
    QImage im(320, 256, QImage::Format_RGB32);
    im.fill(c);
    const QString p = dir + "/" + name;
    im.save(p, fmt);
    return p;
  };
  const QString red = makePng("red.png", Qt::red), green = makePng("green.png", Qt::green), blue = makePng("blue.png", Qt::blue);
  const QString jpg = makePng("yellow.jpg", Qt::yellow, "JPG");
  const QString txt = dir + "/notes.txt";
  { QFile f(txt); f.open(QIODevice::WriteOnly); f.write("not a picture"); }
  const QString bad = dir + "/broken.png";
  { QFile f(bad); f.open(QIODevice::WriteOnly); f.write("this is not a png at all"); }

  printf("\n== what a drag may carry\n");
  QMimeData *md;
  md = urlsOf({red});
  check(dragEnter(v, md, QPoint(50, 50)), "a PNG file is accepted");
  check(v->dropCell == 0, "a drag over a single picture marks it as the target");
  delete md; md = urlsOf({jpg});
  check(dragEnter(v, md, QPoint(50, 50)), "a JPEG file is accepted");
  delete md; md = urlsOf({txt});
  check(!dragEnter(v, md, QPoint(50, 50)), "a text file is refused");
  delete md; md = urlsOf({"https://example.org/pic.png"});
  check(!dragEnter(v, md, QPoint(50, 50)), "a web address is refused");
  delete md; md = urlsOf({txt, red});
  check(dragEnter(v, md, QPoint(50, 50)), "a mix is accepted (the pictures are used)");
  delete md; md = new QMimeData;
  md->setImageData(QImage(64, 48, QImage::Format_RGB32));
  check(dragEnter(v, md, QPoint(50, 50)), "picture data without a file is accepted");
  delete md; md = new QMimeData;
  md->setText("just words");
  check(!dragEnter(v, md, QPoint(50, 50)), "text is refused");
  delete md;
  QDragLeaveEvent leave;
  QCoreApplication::sendEvent(v, &leave);
  check(v->dropCell == -1, "leaving the picture clears the target");

  printf("\n== a drop on a single picture\n");
  md = urlsOf({red});
  check(dropAt(v, md, QPoint(60, 60)), "the drop is taken");
  check(waitFor([&] { return v->hasValidImage() && v->getFilename() == red; }, 3000), "the dropped file is the TX picture");
  check(v->dropCell == -1, "the target mark is gone after the drop");
  delete md; md = urlsOf({green, blue});
  dropAt(v, md, QPoint(60, 60));
  check(waitFor([&] { return v->getFilename() == green; }, 3000), "two files on a single picture: the first is used");
  delete md;

  printf("\n== image data without a file\n");
  QDir().mkpath(txStockImagesPath);
  const int stockBefore = QDir(txStockImagesPath).entryList({"clipboard-*.png"}).size();
  md = new QMimeData;
  QImage data(200, 160, QImage::Format_RGB32);
  data.fill(QColor(200, 100, 0));
  md->setImageData(data);
  check(dropAt(v, md, QPoint(60, 60)), "the drop is taken");
  check(QDir(txStockImagesPath).entryList({"clipboard-*.png"}).size() == stockBefore + 1, "the picture is kept in the TX stock folder");
  check(waitFor([&] { return v->getFilename().contains("clipboard-"); }, 3000), "and it is the TX picture");
  delete md;

  printf("\n== a running transmission refuses\n");
  const QString keep = v->getFilename();
  statusBarPtr->clearMessage();
  txWidgetPtr->functionsPtr()->startTX(txFunctions::TXSENDDRMTXT);   // a state that stays busy (and sends nothing)
  check(waitFor([] { return txWidgetPtr->functionsPtr()->txBusy(); }, 2000), "the transmitter is busy");
  md = urlsOf({blue});
  dropAt(v, md, QPoint(60, 60));
  QTest::qWait(100);
  check(v->getFilename() == keep, "the picture is unchanged");
  check(statusBarPtr->currentMessage().contains("Not transmitting"), "the status bar says why");
  delete md;
  txWidgetPtr->slotStop();
  check(waitFor([] { return !txWidgetPtr->functionsPtr()->txBusy(); }, 3000), "(the transmitter is idle again)");

  printf("\n== a grid\n");
  v->setGrid(2, 2);
  check(txWidgetPtr->txGridSegments() == 4, "a 2 x 2 grid");
  md = urlsOf({red});
  dragEnter(v, md, cellCentre(v, 1, 0));
  check(v->dropCell == 1, "the drag marks the cell under the pointer (top right)");
  dragEnter(v, md, cellCentre(v, 0, 1));
  check(v->dropCell == 2, "and follows it (bottom left)");
  dropAt(v, md, cellCentre(v, 1, 0));
  check(v->segFiles.value(1) == red, "one file lands in the cell it was dropped on");
  check(v->segFiles.value(0) != red && v->segFiles.value(2) != red, "and in no other");
  delete md; md = urlsOf({green, blue, jpg});
  dropAt(v, md, cellCentre(v, 0, 1));
  check(v->segFiles.value(2) == green && v->segFiles.value(3) == blue, "three files on the third cell: it and the next one are filled");
  check(v->segFiles.value(1) == red, "(the cell before it is as it was)");
  check(statusBarPtr->currentMessage().contains("2 of 3"), "the status bar says one did not fit");
  delete md;
  v->setGrid(1, 1);

  printf("\n== a broken file with a picture name, and a file that is no picture\n");
  const QString before = v->getFilename();
  check(!before.isEmpty() && v->hasValidImage(), "a picture is on the tab");
  md = urlsOf({bad});
  check(dragEnter(v, md, QPoint(50, 50)), "the drag is accepted (the suffix says picture)");
  dropAt(v, md, QPoint(60, 60));
  QTest::qWait(300);
  check(v->hasValidImage() && v->getFilename() == before, "the load fails and the TX picture is as it was");
  bool loaderBox = false;
  for (QWidget *w : QApplication::topLevelWidgets()) if (QMessageBox *m = qobject_cast<QMessageBox *>(w)) if (m->isVisible() && m->windowTitle() == "Image Loader" && m->text().contains("broken.png")) { loaderBox = true; m->close(); }
  check(loaderBox, "a box says the file could not be loaded");
  delete md;
  check(!isPictureFile(txt) && isPictureFile(bad) && !pictureReadable(bad) && pictureReadable(red), "isPictureFile / pictureReadable tell the two apart");

  printf("\n== the TX Stock page\n");
  imageMatrix *stock = galleryWidgetPtr->findChild<imageMatrix *>("txStockMatrix");
  check(stock != nullptr, "the TX Stock page exists");
  if (!stock) finish();
  stock->init(2, 3, txStockImagesPath, imageViewer::TXSTOCKTHUMB);   // as the gallery builds it
  QWidget *page = stock->parentWidget();   // the thumbnails are laid out on the page the matrix sits on
  auto stockFiles = [&] { return QDir(txStockImagesPath).entryList(QDir::Files, QDir::Name); };
  for (const QString &f : stockFiles()) QFile::remove(txStockImagesPath + "/" + f);
  auto enterStock = [&](const QMimeData *m) { QDragEnterEvent e(QPoint(20, 20), Qt::CopyAction, m, Qt::LeftButton, Qt::NoModifier); e.ignore(); QCoreApplication::sendEvent(page, &e); return e.isAccepted(); };
  auto dropStock = [&](const QMimeData *m) { enterStock(m); QDropEvent e(QPointF(20, 20), Qt::CopyAction, m, Qt::LeftButton, Qt::NoModifier); e.ignore(); QCoreApplication::sendEvent(page, &e); return e.isAccepted(); };
  check(page->acceptDrops(), "the page accepts drops");
  bool thumbsAccept = false;
  for (imageViewer *t : page->findChildren<imageViewer *>()) thumbsAccept |= t->acceptDrops();
    check(!page->findChildren<imageViewer *>().isEmpty() && !thumbsAccept, "its thumbnails do not (the drop goes up to the page)");
  md = urlsOf({txt});
  check(!enterStock(md), "a text file is refused");
  delete md; md = urlsOf({"https://example.org/a.png"});
  check(!enterStock(md), "a web address is refused");
  delete md; md = urlsOf({red, jpg, txt, bad});
  check(dropStock(md), "pictures with a text file and a broken one: taken");
  check(stockFiles() == QStringList({"red.png", "yellow.jpg"}), "the two good pictures are copied into the stock folder: " + stockFiles().join(","));
  check(QFile::exists(red) && QFile::exists(jpg), "the originals stay where they were");
  bool box = false;
  for (QWidget *w : QApplication::topLevelWidgets()) if (QMessageBox *m = qobject_cast<QMessageBox *>(w)) if (m->isVisible() && m->windowTitle() == "TX Stock" && m->text().contains("broken.png")) { box = true; m->close(); }
  check(box, "a box names the file that is not a picture");
  check(!stockFiles().contains("broken.png") && !stockFiles().contains("notes.txt"), "and those two are not copied");
  check(statusBarPtr->currentMessage().contains("added to TX Stock"), "the status bar says what was added");
  check(stock->getFileList().size() == 2, "the page lists them");
  delete md; md = urlsOf({red});
  dropStock(md);
  check(stockFiles().contains("red-1.png") && stockFiles().size() == 3, "the same name again: a numbered copy, nothing overwritten");
  delete md; md = urlsOf({txStockImagesPath + "/red.png"});
  dropStock(md);
  check(stockFiles().size() == 3, "a file that is in the stock folder already is not copied again");
  delete md; md = new QMimeData;
  md->setImageData(data);
  dropStock(md);
  check(stockFiles().size() == 4 && !QDir(txStockImagesPath).entryList({"clipboard-*.png"}).isEmpty(), "picture data without a file is stored too");
  delete md;

  finish();
}
