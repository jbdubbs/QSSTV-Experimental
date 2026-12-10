#include "noisereduce.h"
#include "pictureposition.h"
#include "nrnet.h"
#include "nrpost.h"
#include "supportfunctions.h"
#ifndef Q_OS_ANDROID
#include "scunetmodule.h"
#endif

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QSettings>
#include <QThread>
#include <atomic>
#include <memory>
#include <vector>

namespace
{

/** the chain of nrpost.h: first network, bilateral filter, edge gate, correction network */
const nr::Pipeline &network()
{
  static const nr::Pipeline chain=[]       // a function local static is initialized once, thread safe
  {
    nr::Pipeline p;
    QFile f(":/nr/weights.bin"),g(":/nr/corr.bin");
    if(f.open(QIODevice::ReadOnly) && g.open(QIODevice::ReadOnly))
      {
        const QByteArray a=f.readAll(),c=g.readAll();
        p.load(reinterpret_cast<const uint8_t *>(a.constData()),(size_t)a.size(),reinterpret_cast<const uint8_t *>(c.constData()),(size_t)c.size());
      }
    return p;
  }();
  return chain;
}

/** the steps of the chain that run (setSteps); read from the settings the first time if nobody set them (the command line, the phone) */
QMutex stepsMutex;
bool stepsKnown=false;
nr::Steps currentSteps;

/** Fast (0) or High Quality (1): setQualityMode, else the saved setting */
QMutex qualityMutex;
int qualityKnown=-1;
QString highQualityError;

/** the bands of a picture on up to four threads of our own */
nr::ParallelFor parallel()
{
  return [](int count,const std::function<void(int)> &body)
  {
    const int n=std::max(1,std::min(std::min(QThread::idealThreadCount(),4),count));
    if(n==1)
      {
        for(int i=0;i<count;i++) body(i);
        return;
      }
    std::atomic<int> next(0);
    auto work=[&]{for(int i=next++;i<count;i=next++) body(i);};
    std::vector<std::unique_ptr<QThread>> th;
    for(int k=1;k<n;k++)
      {
        th.emplace_back(QThread::create(work));
        th.back()->start();
      }
    work();
    for(auto &t:th) t->wait();
  };
}

/** planar float RGB 0..1 of a picture */
std::vector<float> planes(const QImage &rgb)
{
  const int w=rgb.width(),h=rgb.height();
  std::vector<float> p((size_t)3*w*h);
  for(int y=0;y<h;y++)
    {
      const QRgb *s=reinterpret_cast<const QRgb *>(rgb.constScanLine(y));
      for(int x=0;x<w;x++)
        {
          const size_t i=(size_t)y*w+x;
          p[i]=qRed(s[x])/255.0f; p[(size_t)w*h+i]=qGreen(s[x])/255.0f; p[(size_t)2*w*h+i]=qBlue(s[x])/255.0f;
        }
    }
  return p;
}

}

namespace noiseReduce
{

bool available()
{
  return network().isLoaded();
}

double noiseLevel(const QImage &src)
{
  if(src.width()<2 || src.height()<2) return 0;
  QImage rgb=src.convertToFormat(QImage::Format_RGB32);
  std::vector<float> p=planes(rgb);
  return nr::noiseLevel(p.data(),rgb.width(),rgb.height());
}

void setQualityMode(int mode)
{
  QMutexLocker lock(&qualityMutex);
  qualityKnown=qBound(0,mode,1);
}

int qualityMode()
{
#ifdef Q_OS_ANDROID
  return 0;
#else
  QMutexLocker lock(&qualityMutex);
  if(qualityKnown<0)
    {
      QSettings qSettings;
      qualityKnown=qBound(0,qSettings.value("RX/qualityMode",0).toInt(),1);
    }
  return qualityKnown;
#endif
}

bool usingHighQuality()
{
#ifdef Q_OS_ANDROID
  return false;
#else
  return qualityMode()==1 && scunetModule::isInstalled();
#endif
}

QString lastHighQualityError()
{
  QMutexLocker lock(&qualityMutex);
  return highQualityError;
}

QImage clean(const QImage &src,const QImage &confidence)
{
  if(src.isNull() || src.width()<4 || src.height()<4) return QImage();
#ifndef Q_OS_ANDROID
  if(usingHighQuality())
    {
      QString err;
      QImage res=scunetModule::run(src,&err);
      {
        QMutexLocker lock(&qualityMutex);
        highQualityError=res.isNull()?err:QString();
      }
      if(!res.isNull()) return res;
      // the module failed: the fast chain below still gives a picture
    }
#endif
  if(!available()) return QImage();
  QImage rgb=src.convertToFormat(QImage::Format_RGB32);
  const int w=rgb.width(),h=rgb.height();
  std::vector<float> in=planes(rgb),out((size_t)3*w*h),conf;
  if(!confidence.isNull() && confidence.size()==rgb.size())
    {
      const QImage g=confidence.convertToFormat(QImage::Format_Grayscale8);
      conf.resize((size_t)w*h);
      for(int y=0;y<h;y++)
        {
          const uchar *r=g.constScanLine(y);
          for(int x=0;x<w;x++) conf[(size_t)y*w+x]=r[x]/255.0f;
        }
    }
  network().run(in.data(),conf.empty()?nullptr:conf.data(),w,h,out.data(),parallel(),steps());
  QImage res(w,h,QImage::Format_RGB32);
  auto to8=[](float v){int i=(int)(v*255.0f+0.5f);return i<0?0:(i>255?255:i);};
  for(int y=0;y<h;y++)
    {
      QRgb *d=reinterpret_cast<QRgb *>(res.scanLine(y));
      for(int x=0;x<w;x++)
        {
          const size_t i=(size_t)y*w+x;
          d[x]=qRgb(to8(out[i]),to8(out[(size_t)w*h+i]),to8(out[(size_t)2*w*h+i]));
        }
    }
  return res;
}

nr::Steps stepsFromSettings()
{
  QSettings qSettings;
  qSettings.beginGroup("RX");
  nr::Steps st;
  st.bilateral=qSettings.value("nrSmoothing",false).toBool();     // off until the user turns it on (the others are on)
  st.correction=qSettings.value("nrEdgeSharpen",true).toBool();
  st.fill=qSettings.value("nrLineFill",true).toBool();
  st.flatClean=qSettings.value("nrFlatClean",true).toBool();
  st.neutral=qSettings.value("nrTintFix",true).toBool();
  qSettings.endGroup();
  return st;
}

void setSteps(const nr::Steps &st)
{
  QMutexLocker lock(&stepsMutex);
  currentSteps=st; stepsKnown=true;
}

nr::Steps steps()
{
  QMutexLocker lock(&stepsMutex);
  if(!stepsKnown) {currentSteps=stepsFromSettings(); stepsKnown=true;}
  return currentSteps;
}

QString cleanedName(const QString &fileName)
{
  QFileInfo fi(fileName);
  QString base=fi.completeBaseName();
  if(base.endsWith("_clean")) return fileName;
  QString dir=fi.path();
  QString suffix=fi.suffix();
  QString name=base+"_clean"+(suffix.isEmpty()?QString():"."+suffix);
  return dir.isEmpty() || dir=="."?name:dir+"/"+name;
}

QString confidenceName(const QString &pictureFile)
{
  QFileInfo fi(pictureFile);
  QString dir=fi.path();
  return (dir.isEmpty()?QString("."):dir)+"/.confidence/"+fi.completeBaseName()+".png";
}

bool saveConfidence(const QImage &map,const QString &pictureFile)
{
  if(map.isNull()) return false;
  bool any=false;
  for(int y=0;y<map.height() && !any;y++)
    {
      const uchar *r=map.constScanLine(y);
      for(int x=0;x<map.width();x++) if(r[x]) {any=true; break;}
    }
  if(!any) return false;                    // a DRM picture, or a picture no mode wrote to
  const QString name=confidenceName(pictureFile);
  QDir().mkpath(QFileInfo(name).path());
  return map.save(name,"PNG");
}

QImage loadConfidence(const QString &pictureFile,const QSize &pictureSize)
{
  const QString name=confidenceName(pictureFile);
  if(!QFileInfo::exists(name)) return QImage();
  QImage map(name);
  if(map.isNull() || map.size()!=pictureSize) return QImage();
  return map.convertToFormat(QImage::Format_Grayscale8);
}

QString cleanFile(const QString &inFile,const QString &outFile,const QImage &confidence)
{
  QImage im;
  if(!loadImageAutoRotate(im,inFile)) return QObject::tr("Cannot read %1").arg(inFile);
  if(!available()) return QObject::tr("The noise reduction data is missing");
  QImage res=clean(im,confidence.isNull()?loadConfidence(inFile,im.size()):confidence);
  if(res.isNull()) return QObject::tr("The picture is too small to clean up");
  QString suffix=QFileInfo(outFile).suffix().toLower();
  if(suffix.isEmpty()) suffix="png";
  if(!saveImageFile(res,outFile,suffix)) return QObject::tr("Cannot write %1").arg(outFile);
  picturePosition::copy(inFile,outFile);   // the Mic-E burst of the picture (#84), if it has one
  return QString();
}

}
