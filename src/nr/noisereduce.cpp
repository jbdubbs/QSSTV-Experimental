#include "noisereduce.h"
#include "nrnet.h"
#include "nrpost.h"
#include "supportfunctions.h"

#include <QFile>
#include <QFileInfo>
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

QImage clean(const QImage &src)
{
  if(src.isNull() || src.width()<4 || src.height()<4 || !available()) return QImage();
  QImage rgb=src.convertToFormat(QImage::Format_RGB32);
  const int w=rgb.width(),h=rgb.height();
  std::vector<float> in=planes(rgb),out((size_t)3*w*h);
  network().run(in.data(),w,h,out.data(),parallel());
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

QString cleanFile(const QString &inFile,const QString &outFile)
{
  QImage im;
  if(!loadImageAutoRotate(im,inFile)) return QObject::tr("Cannot read %1").arg(inFile);
  if(!available()) return QObject::tr("The noise reduction data is missing");
  QImage res=clean(im);
  if(res.isNull()) return QObject::tr("The picture is too small to clean up");
  QString suffix=QFileInfo(outFile).suffix().toLower();
  if(suffix.isEmpty()) suffix="png";
  if(!saveImageFile(res,outFile,suffix)) return QObject::tr("Cannot write %1").arg(outFile);
  return QString();
}

}
