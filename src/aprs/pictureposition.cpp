#include "pictureposition.h"
#include "micereceiver.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QFileInfo>
#include <QLocale>

namespace picturePosition
{

QString sidecarName(const QString &picture)
{
  return picture+".json";
}

QByteArray record(const miceInfo &m,const QDateTime &heard)
{
  QJsonObject o;
  o["format"]="qsstv-mice";
  o["version"]=1;
  o["station"]=m.source.text();          // for people who read the file; call and ssid are what is read back
  o["call"]=m.source.call;
  o["ssid"]=m.source.ssid;
  o["messageName"]=miceMessageName(m.message,m.customNumber);
  o["message"]=m.message;
  o["customNumber"]=m.customNumber;
  o["latitude"]=m.lat;
  o["longitude"]=m.lon;
  o["speedKnots"]=m.speedKnots;
  o["courseDegrees"]=m.courseDegrees;
  o["symbol"]=QString(QChar(m.symbolTable))+QString(QChar(m.symbolCode));
  o["text"]=m.text;
  o["heard"]=heard.toUTC().toString(Qt::ISODate);
  return QJsonDocument(o).toJson(QJsonDocument::Indented);
}

bool parse(const QByteArray &rec,miceInfo &m,QDateTime &heard)
{
  QJsonParseError err;
  const QJsonDocument d=QJsonDocument::fromJson(rec,&err);
  if(err.error!=QJsonParseError::NoError || !d.isObject()) return false;
  const QJsonObject o=d.object();
  if(o.value("format").toString()!="qsstv-mice" || !o.contains("latitude") || !o.contains("longitude")) return false;
  m=miceInfo();
  m.source.call=o.value("call").toString();
  m.source.ssid=o.value("ssid").toInt();
  m.message=o.value("message").toInt(m.message);
  m.customNumber=o.value("customNumber").toInt();
  m.lat=o.value("latitude").toDouble();
  m.lon=o.value("longitude").toDouble();
  m.speedKnots=o.value("speedKnots").toInt();
  m.courseDegrees=o.value("courseDegrees").toInt();
  const QString sym=o.value("symbol").toString();
  if(sym.size()>=2) {m.symbolTable=sym.at(0).toLatin1(); m.symbolCode=sym.at(1).toLatin1();}
  m.text=o.value("text").toString();
  heard=QDateTime::fromString(o.value("heard").toString(),Qt::ISODate);
  return true;
}

bool write(const QString &picture,const QByteArray &rec)
{
  QSaveFile f(sidecarName(picture));
  if(!f.open(QIODevice::WriteOnly)) return false;
  f.write(rec);
  return f.commit();
}

// the file that is read for \a picture: its own, or for a noise-reduced copy (name_clean.png) that of the picture it was made from:
// the copy is made right after the picture is saved, before the burst has been heard
static QString fileToRead(const QString &picture)
{
  if(QFile::exists(sidecarName(picture))) return sidecarName(picture);
  const QFileInfo fi(picture);
  const QString base=fi.completeBaseName();
  if(base.endsWith("_clean"))
    {
      const QString original=fi.path()+"/"+base.left(base.size()-6)+(fi.suffix().isEmpty()?QString():"."+fi.suffix());
      if(QFile::exists(sidecarName(original))) return sidecarName(original);
    }
  return QString();
}

bool read(const QString &picture,miceInfo &m,QDateTime &heard)
{
  const QString name=fileToRead(picture);
  if(name.isEmpty()) return false;
  QFile f(name);
  if(!f.open(QIODevice::ReadOnly)) return false;
  return parse(f.read(64*1024),m,heard);
}

bool exists(const QString &picture)
{
  return !fileToRead(picture).isEmpty();
}

void remove(const QString &picture)
{
  QFile::remove(sidecarName(picture));
}

void copy(const QString &picture,const QString &copy)
{
  const QString name=fileToRead(picture);
  if(name.isEmpty()) return;
  QFile::remove(sidecarName(copy));
  QFile::copy(name,sidecarName(copy));
}

QStringList lines(const QString &picture)
{
  miceInfo m;
  QDateTime heard;
  if(!read(picture,m,heard)) return QStringList();
  QStringList l=micEReceiver::describe(m).split('\n');
  if(heard.isValid()) l<<QLocale().toString(heard.toLocalTime(),QLocale::ShortFormat);
  return l;
}

QString oneLine(const QString &picture)
{
  return lines(picture).join("  |  ");
}

}
