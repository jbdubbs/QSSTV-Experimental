#ifndef SCUNETMODULE_H
#define SCUNETMODULE_H

/**
  \file scunetmodule.h
  \brief the downloadable SCUNet "High Quality" denoise module (issue #236, desktop only)

  SCUNet (Kai Zhang et al., Apache 2.0) is not part of the program: it is a separate download from the module repository on GitHub, a small
  helper program (qsstv-scunet, ONNX Runtime inside) plus the model. This file finds it, downloads it and runs it:

  - installDir(): <user data>/QSSTV-Experimental/modules/scunet (the environment variable QSSTV_SCUNET_DIR overrides it, for tests);
  - Downloader fetches manifest.json (QSSTV_SCUNET_MANIFEST overrides the address), takes the files listed for this platform, checks the
    size and SHA-256 of each and installs them all at once into installDir() (a half finished download leaves nothing behind);
  - run() starts the helper on a picture (a PPM file in a temporary folder) and returns the cleaned picture. It blocks: call it from a worker thread.
*/

#include <QImage>
#include <QObject>
#include <QString>
#include <QUrl>
#include <atomic>
#include <functional>

class QNetworkAccessManager;
class QNetworkReply;
class QFile;
class QCryptographicHash;

namespace scunetModule
{
/** where the module is installed */
QString installDir();
/** the helper program inside installDir() */
QString helperPath();
/** true when a complete module is installed (the helper, the model and the marker the installer writes last) */
bool isInstalled();
/** the version text of the installed module (the marker), empty when none */
QString installedVersion();
/** the address of manifest.json in the module repository */
QUrl manifestUrl();
/** the platform key of the manifest, such as linux-x86_64, windows-x86_64, macos-arm64 */
QString platformKey();

/** true when module version a is newer than b: numbers separated by dots, compared one by one ("3" > "2", "2.1" > "2"); false when either is empty or not a number */
bool isNewerVersion(const QString &a,const QString &b);

/**
  Clean a picture with the helper. Blocks until it is done (the helper needs about a second per 256 x 256 pixels on four cores).
  progress(done,total) is called after every tile; setting *cancel to true stops the helper. A null image on failure, with the reason in *error.
*/
QImage run(const QImage &src,QString *error=nullptr,const std::function<void(int,int)> &progress=nullptr,const std::atomic<bool> *cancel=nullptr);

/**
  Asks the module repository which version is the latest (the manifest only, a few kilobytes; nothing is installed). Lives in the GUI thread.
  start() once per question; finished() comes exactly once: ok, and the version of the manifest for this platform (empty and not ok when there is
  no answer, no module for this system, or the answer is not valid).
*/
class VersionCheck : public QObject
{
  Q_OBJECT
public:
  explicit VersionCheck(QObject *parent=nullptr);
  void start();
  bool running() const {return reply!=nullptr;}

signals:
  void finished(bool ok,const QString &latestVersion);

private slots:
  void slotDone();

private:
  QNetworkAccessManager *nam=nullptr;
  QNetworkReply *reply=nullptr;
};

/**
  Downloads and installs the module. Lives in the GUI thread. start() once; progress() counts bytes of all the files together;
  finished() comes exactly once (ok, or the reason it failed; "Canceled" after abort()).
*/
class Downloader : public QObject
{
  Q_OBJECT
public:
  explicit Downloader(QObject *parent=nullptr);
  ~Downloader() override;
  void start();
  void abort();
  bool running() const {return active;}

signals:
  void progress(qint64 done,qint64 total);
  void finished(bool ok,const QString &error);

private slots:
  void slotManifest();
  void slotReadyRead();
  void slotFileDone();
  void slotProgress(qint64 received,qint64 total);

private:
  struct Item
  {
    QString name,url,sha256;
    qint64 size=0;
    bool exec=false;
  };
  void fail(const QString &why);
  void nextFile();
  bool install();
  QNetworkReply *newGet(const QUrl &url);

  QNetworkAccessManager *nam=nullptr;
  QNetworkReply *reply=nullptr;
  QList<Item> items;
  QString version,tmpDir;
  int index=0;
  qint64 doneBytes=0,totalBytes=0;
  QFile *out=nullptr;
  QCryptographicHash *hash=nullptr;
  qint64 written=0;
  bool active=false,aborted=false;
};
}

#endif
