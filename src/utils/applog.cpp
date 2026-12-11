#include "applog.h"
#include "appglobal.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJniObject>
#include <QMutex>
#include <QMutexLocker>
#include <QStandardPaths>
#include <QSysInfo>

#include <cstdarg>
#include <cstdio>

namespace
{
const qint64 maxSize=512*1024;   // the file is renamed to .1 past this; the old .1 goes

QMutex mutex;   // lines come from the sound thread, the GUI thread and the callbacks of the audio stream
QFile file;

QString logDir() {return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)+"/log";}
QString logName() {return logDir()+"/qsstv.log";}

QString phone()
{
  const QJniObject model=QJniObject::getStaticObjectField<jstring>("android/os/Build","MODEL");
  const QJniObject maker=QJniObject::getStaticObjectField<jstring>("android/os/Build","MANUFACTURER");
  const int api=QJniObject::getStaticField<jint>("android/os/Build$VERSION","SDK_INT");
  return QString("%1 %2, Android %3 (API %4)").arg(maker.isValid() ? maker.toString() : QString(),model.isValid() ? model.toString() : QString(),QSysInfo::productVersion()).arg(api);
}

// the caller holds the mutex
void writeLine(const QString &line)
{
  if(!appLogFileOn()) return;   // a release build: the Android log only
  if(!file.isOpen())
    {
      QDir().mkpath(logDir());
      file.setFileName(logName());
      if(!file.open(QIODevice::Append|QIODevice::Text)) return;
    }
  else if(file.size()>maxSize)
    {
      file.close();
      QFile::remove(logName()+".1");
      QFile::rename(logName(),logName()+".1");
      if(!file.open(QIODevice::Append|QIODevice::Text)) return;
    }
  file.write(line.toUtf8()+"\n");
  file.flush();
}

QString stamp() {return QDateTime::currentDateTime().toString("MM-dd HH:mm:ss.zzz");}

QtMessageHandler previousHandler=nullptr;

void qtMessage(QtMsgType type,const QMessageLogContext &context,const QString &message)
{
  if(previousHandler) previousHandler(type,context,message);   // the Android log as before
  if(type==QtDebugMsg || type==QtInfoMsg) return;              // only what went wrong: the debug output is a flood
  QMutexLocker locker(&mutex);
  writeLine(QString("%1 qt-%2: %3").arg(stamp(),type==QtWarningMsg ? "warning" : "error",message));
}
}

void appLog(int priority,const char *tag,const char *format,...)
{
  char text[1024];
  va_list args;
  va_start(args,format);
  vsnprintf(text,sizeof(text),format,args);
  va_end(args);
  __android_log_write(priority,tag,text);
  QMutexLocker locker(&mutex);
  writeLine(QString("%1 %2: %3").arg(stamp(),QString::fromUtf8(tag),QString::fromUtf8(text)));
}

void appLogStart()
{
  if(!appLogFileOn()) return;
  {
    QMutexLocker locker(&mutex);
    writeLine(QString("%1 ---- %2, %3").arg(stamp(),qsstvVersion,phone()));
  }
  previousHandler=qInstallMessageHandler(qtMessage);
}

QString appLogShareCopy()
{
  if(!appLogFileOn()) return QString();
  QByteArray all;
  {
    QMutexLocker locker(&mutex);
    if(file.isOpen()) file.flush();
    for(const QString &name:{logName()+".1",logName()})
      {
        QFile f(name);
        if(f.open(QIODevice::ReadOnly)) all+=f.readAll();
      }
  }
  if(all.isEmpty()) return QString();
  // under AppLocalDataLocation, which the share sheet may read; platformFiles::cleanExportCache() removes it at the next start
  const QString dir=QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)+"/export";
  QDir().mkpath(dir);
  const QString out=dir+"/qsstv-log.txt";
  QFile f(out);
  if(!f.open(QIODevice::WriteOnly|QIODevice::Truncate)) return QString();
  f.write(all);
  return out;
}
