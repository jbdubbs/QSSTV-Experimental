#include "scunetmodule.h"
#include "appglobal.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QThread>

namespace scunetModule
{

static const char *MARKER="version.txt";           // written last by the installer: its presence means "complete"
static const char *MODEL="scunet256.onnx";

QString installDir()
{
  const QByteArray env=qgetenv("QSSTV_SCUNET_DIR");
  if(!env.isEmpty()) return QDir::cleanPath(QString::fromLocal8Bit(env));
  return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)+"/"+APPNAME+"/modules/scunet";
}

QString helperPath()
{
#ifdef Q_OS_WIN
  return installDir()+"/qsstv-scunet.exe";
#else
  return installDir()+"/qsstv-scunet";
#endif
}

QString installedVersion()
{
  QFile f(installDir()+"/"+MARKER);
  if(!f.open(QIODevice::ReadOnly)) return QString();
  return QString::fromUtf8(f.readAll()).trimmed();
}

bool isInstalled()
{
  const QFileInfo helper(helperPath());
  return helper.isFile() && helper.isExecutable() && QFileInfo(installDir()+"/"+MODEL).isFile() && !installedVersion().isEmpty();
}

QUrl manifestUrl()
{
  const QByteArray env=qgetenv("QSSTV_SCUNET_MANIFEST");
  if(!env.isEmpty()) return QUrl::fromUserInput(QString::fromLocal8Bit(env));
  return QUrl("https://github.com/jbdubbs/QSSTV-Experimental-SCUNet/releases/latest/download/manifest.json");
}

QString platformKey()
{
  QString os=QSysInfo::kernelType();                 // linux, winnt, darwin
  if(os=="winnt") os="windows";
  else if(os=="darwin") os="macos";
  QString cpu=QSysInfo::currentCpuArchitecture();    // x86_64, arm64
  if(cpu=="amd64") cpu="x86_64";
  else if(cpu=="aarch64") cpu="arm64";
  return os+"-"+cpu;
}

bool isNewerVersion(const QString &a,const QString &b)
{
  auto parts=[](const QString &v,QList<int> &out)
  {
    out.clear();
    if(v.trimmed().isEmpty()) return false;
    for(const QString &p:v.trimmed().split('.'))
      {
        bool ok=false;
        const int n=p.toInt(&ok);
        if(!ok || n<0) return false;
        out.append(n);
      }
    return true;
  };
  QList<int> x,y;
  if(!parts(a,x) || !parts(b,y)) return false;
  for(int i=0;i<qMax(x.size(),y.size());i++)
    {
      const int u=i<x.size()?x.at(i):0,v=i<y.size()?y.at(i):0;
      if(u!=v) return u>v;
    }
  return false;
}

QImage run(const QImage &src,QString *error,const std::function<void(int,int)> &progress,const std::atomic<bool> *cancel)
{
  auto fail=[&](const QString &why){if(error) *error=why; return QImage();};
  if(src.isNull()) return fail(QObject::tr("No picture"));
  if(!isInstalled()) return fail(QObject::tr("The SCUNet module is not installed"));
  QTemporaryDir dir;
  if(!dir.isValid()) return fail(QObject::tr("Cannot make a temporary folder"));
  const QString in=dir.filePath("in.ppm"),out=dir.filePath("out.ppm");
  if(!src.convertToFormat(QImage::Format_RGB888).save(in,"PPM")) return fail(QObject::tr("Cannot write the temporary picture"));
  QProcess p;
  p.setProcessChannelMode(QProcess::SeparateChannels);
  p.start(helperPath(),{in,out,"--threads",QString::number(qBound(1,QThread::idealThreadCount(),8))});
  if(!p.waitForStarted(15000)) return fail(QObject::tr("Cannot start the SCUNet module: %1").arg(p.errorString()));
  QByteArray pending;
  QElapsedTimer total;
  total.start();
  while(!p.waitForFinished(200))
    {
      if(p.state()==QProcess::NotRunning) break;
      pending+=p.readAllStandardOutput();
      int nl;
      while((nl=pending.indexOf('\n'))>=0)
        {
          const QList<QByteArray> f=pending.left(nl).trimmed().split(' ');
          pending.remove(0,nl+1);
          if(progress && f.size()==3 && f.at(0)=="PROGRESS") progress(f.at(1).toInt(),f.at(2).toInt());
        }
      if(cancel && cancel->load())
        {
          p.kill();
          p.waitForFinished(3000);
          return fail(QObject::tr("Canceled"));
        }
      if(total.elapsed()>30*60*1000)       // no picture takes half an hour: something is wrong
        {
          p.kill();
          p.waitForFinished(3000);
          return fail(QObject::tr("The SCUNet module took too long"));
        }
    }
  pending+=p.readAllStandardOutput();
  if(progress) for(const QByteArray &l:pending.split('\n'))
    {
      const QList<QByteArray> f=l.trimmed().split(' ');
      if(f.size()==3 && f.at(0)=="PROGRESS") progress(f.at(1).toInt(),f.at(2).toInt());
    }
  if(p.exitStatus()!=QProcess::NormalExit || p.exitCode()!=0)
    {
      const QString msg=QString::fromUtf8(p.readAllStandardError()).trimmed();
      return fail(QObject::tr("The SCUNet module failed: %1").arg(msg.isEmpty()?QString::number(p.exitCode()):msg));
    }
  QImage res(out);
  if(res.isNull() || res.size()!=src.size()) return fail(QObject::tr("The SCUNet module returned no picture"));
  return res.convertToFormat(QImage::Format_RGB32);
}

// ---------------------------------------------------------------- VersionCheck

VersionCheck::VersionCheck(QObject *parent):QObject(parent)
{
  nam=new QNetworkAccessManager(this);
}

void VersionCheck::start()
{
  if(reply) return;
  QNetworkRequest rq(manifestUrl());
  rq.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::NoLessSafeRedirectPolicy);
  rq.setHeader(QNetworkRequest::UserAgentHeader,"QSSTV-Experimental");
  rq.setTransferTimeout(15000);
  reply=nam->get(rq);
  connect(reply,&QNetworkReply::finished,this,&VersionCheck::slotDone);
}

void VersionCheck::slotDone()
{
  QNetworkReply *r=reply;
  reply=nullptr;
  if(!r) return;
  r->deleteLater();
  if(r->error()!=QNetworkReply::NoError) {emit finished(false,QString()); return;}
  const QJsonObject root=QJsonDocument::fromJson(r->readAll()).object();
  const QString version=root.value("version").toVariant().toString();
  const bool hasPlatform=!root.value("platforms").toObject().value(platformKey()).toObject().isEmpty();
  if(version.isEmpty() || !hasPlatform) {emit finished(false,QString()); return;}
  emit finished(true,version);
}

// ---------------------------------------------------------------- Downloader

Downloader::Downloader(QObject *parent):QObject(parent)
{
  nam=new QNetworkAccessManager(this);
}

Downloader::~Downloader()
{
  abort();
  delete hash;
}

QNetworkReply *Downloader::newGet(const QUrl &url)
{
  QNetworkRequest rq(url);
  rq.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::NoLessSafeRedirectPolicy);   // GitHub release files are redirected
  rq.setHeader(QNetworkRequest::UserAgentHeader,"QSSTV-Experimental");
  rq.setTransferTimeout(60000);                                      // a stalled connection ends the download
  return nam->get(rq);
}

void Downloader::start()
{
  if(active) return;
  active=true; aborted=false; items.clear(); index=0; doneBytes=totalBytes=0; version.clear();
  reply=newGet(manifestUrl());
  connect(reply,&QNetworkReply::finished,this,&Downloader::slotManifest);
}

void Downloader::abort()
{
  if(!active) return;
  aborted=true;
  if(reply) reply->abort();      // finished() of the reply comes next and calls fail()
  else fail(tr("Canceled"));
}

void Downloader::fail(const QString &why)
{
  if(!active) return;
  active=false;
  if(reply) {reply->disconnect(this); reply->abort(); reply->deleteLater(); reply=nullptr;}
  if(out) {out->close(); delete out; out=nullptr;}
  delete hash; hash=nullptr;
  if(!tmpDir.isEmpty()) {QDir(tmpDir).removeRecursively(); tmpDir.clear();}   // our own temporary folder next to the install folder
  emit finished(false,aborted?tr("Canceled"):why);
}

void Downloader::slotManifest()
{
  QNetworkReply *r=reply;
  if(!r) return;
  reply=nullptr;
  r->deleteLater();
  if(aborted) {reply=nullptr; fail(QString()); return;}
  if(r->error()!=QNetworkReply::NoError) {fail(tr("Cannot get the module list: %1").arg(r->errorString())); return;}
  QJsonParseError pe;
  const QJsonObject root=QJsonDocument::fromJson(r->readAll(),&pe).object();
  if(pe.error!=QJsonParseError::NoError || root.isEmpty()) {fail(tr("The module list is not valid")); return;}
  version=root.value("version").toVariant().toString();
  const QJsonObject plat=root.value("platforms").toObject().value(platformKey()).toObject();
  if(plat.isEmpty() || version.isEmpty()) {fail(tr("There is no SCUNet module for this system (%1)").arg(platformKey())); return;}
  const QUrl base=manifestUrl();     // not r->url(): GitHub redirects the manifest to a signed address on another host, where the other files are not
  for(const QJsonValue &v:plat.value("files").toArray())
    {
      const QJsonObject o=v.toObject();
      Item it;
      it.name=o.value("name").toString();
      it.url=base.resolved(QUrl(o.value("url").toString())).toString();
      it.sha256=o.value("sha256").toString().toLower();
      it.size=o.value("size").toVariant().toLongLong();
      it.exec=o.value("exec").toBool();
      // the name becomes a file name inside the install folder: a plain name only
      if(it.name.isEmpty() || it.name.contains('/') || it.name.contains('\\') || it.name.startsWith('.') || it.sha256.size()!=64 || it.size<=0)
        {fail(tr("The module list is not valid")); return;}
      items.append(it);
      totalBytes+=it.size;
    }
  if(items.isEmpty()) {fail(tr("The module list is empty")); return;}
  QDir().mkpath(QFileInfo(installDir()).path());
  tmpDir=installDir()+".part";
  QDir(tmpDir).removeRecursively();     // a leftover of an earlier try
  if(!QDir().mkpath(tmpDir)) {tmpDir.clear(); fail(tr("Cannot make the folder for the module")); return;}
  nextFile();
}

void Downloader::nextFile()
{
  if(index>=items.size())
    {
      if(!install()) return;
      active=false;
      emit progress(totalBytes,totalBytes);
      emit finished(true,QString());
      return;
    }
  const Item &it=items.at(index);
  out=new QFile(tmpDir+"/"+it.name);
  if(!out->open(QIODevice::WriteOnly)) {fail(tr("Cannot write %1").arg(it.name)); return;}
  delete hash;
  hash=new QCryptographicHash(QCryptographicHash::Sha256);
  written=0;
  reply=newGet(QUrl(it.url));
  connect(reply,&QNetworkReply::readyRead,this,&Downloader::slotReadyRead);
  connect(reply,&QNetworkReply::downloadProgress,this,&Downloader::slotProgress);
  connect(reply,&QNetworkReply::finished,this,&Downloader::slotFileDone);
}

void Downloader::slotReadyRead()
{
  if(!reply || !out) return;
  const QByteArray b=reply->readAll();
  written+=b.size();
  if(written>items.at(index).size) {fail(tr("%1 is larger than expected").arg(items.at(index).name)); return;}
  hash->addData(b);
  if(out->write(b)!=b.size()) fail(tr("Cannot write %1").arg(items.at(index).name));
}

void Downloader::slotProgress(qint64 received,qint64)
{
  emit progress(doneBytes+received,totalBytes);
}

void Downloader::slotFileDone()
{
  QNetworkReply *r=reply;
  if(!r || !active) return;
  slotReadyRead();
  if(!active) return;
  reply=nullptr;
  r->deleteLater();
  if(aborted) {fail(QString()); return;}
  if(r->error()!=QNetworkReply::NoError) {fail(tr("Download failed: %1").arg(r->errorString())); return;}
  const Item &it=items.at(index);
  out->close(); delete out; out=nullptr;
  const QString sum=QString::fromLatin1(hash->result().toHex());
  delete hash; hash=nullptr;
  if(written!=it.size || sum!=it.sha256) {fail(tr("%1 did not download correctly (the check sum is wrong)").arg(it.name)); return;}
  if(it.exec) QFile::setPermissions(tmpDir+"/"+it.name,QFile::permissions(tmpDir+"/"+it.name)|QFileDevice::ExeOwner|QFileDevice::ExeGroup|QFileDevice::ExeOther);
  doneBytes+=it.size;
  index++;
  nextFile();
}

bool Downloader::install()
{
  QFile marker(tmpDir+"/"+MARKER);
  if(!marker.open(QIODevice::WriteOnly) || marker.write(version.toUtf8()+"\n")<0) {marker.close(); fail(tr("Cannot write the module marker")); return false;}
  marker.close();
  const QString dest=installDir();
  const QString old=dest+".old";
  QDir(old).removeRecursively();
  if(QFileInfo::exists(dest) && !QDir().rename(dest,old)) {fail(tr("Cannot replace the installed module")); return false;}
  if(!QDir().rename(tmpDir,dest))
    {
      if(QFileInfo::exists(old)) QDir().rename(old,dest);
      fail(tr("Cannot install the module"));
      return false;
    }
  tmpDir.clear();
  QDir(old).removeRecursively();
  return true;
}

}
