#include "beaconcapture.h"

#include "appglobal.h"
#include "frameimage.h"

#include <QMediaDevices>
#include <QCameraDevice>
#include <QSettings>
#include <QVideoFrameFormat>

#define BEACONPREVIEWMIN 40      // the live picture is not asked for more often than 25 times a second
#define BEACONPREVIEWMAX 250     // ... nor less often than 4 times, however long a picture takes
#define BEACONPREVIEWWIDTH 800   // a live picture is no wider than this (a bigger camera picture is made smaller for the preview only)
#define BEACONIDLEMS 1000        // a frame is kept for grab() this often while nobody watches the live picture
#define BEACONFIRSTFRAME 10000   // a camera that was started has this long to deliver its first picture
#define BEACONSTALL 5000         // and this long between pictures afterwards
#define BEACONRETRY 5000         // a lost camera is opened again after this long
#define BEACONWANTWIDTH 800      // the camera picture the beacon asks for covers the largest SSTV mode (PD290, 800 x 616) ...
#define BEACONWANTHEIGHT 616     // ... as the smallest one that does, so that a phone has no more to convert than it needs

beaconCapture::beaconCapture(QObject *parent) :
  QObject(parent),
  cameraPtr(nullptr),
  running(false),
  previewWanted(false)
{
  captureSession.setVideoSink(&videoSink);
  connect(&videoSink,&QVideoSink::videoFrameChanged,this,&beaconCapture::slotVideoFrameChanged);
  connect(&mediaDevices,&QMediaDevices::videoInputsChanged,this,&beaconCapture::slotDevicesChanged);
  watchdog.setInterval(1000);
  connect(&watchdog,&QTimer::timeout,this,&beaconCapture::slotWatchdog);
}

beaconCapture::~beaconCapture()
{
  delete cameraPtr;
}

// the camera last used in the snapshot dialog, else the system default
QCameraDevice beaconCapture::chooseDevice() const
{
  QSettings qSettings;
  qSettings.beginGroup("CAMERA");
  QString wanted=qSettings.value("device").toString();
  qSettings.endGroup();
  const QList<QCameraDevice> list=QMediaDevices::videoInputs();
  if(!wanted.isEmpty())
    {
      for(const QCameraDevice &d : list)
        if(d.description()==wanted) return d;
    }
  QCameraDevice def=QMediaDevices::defaultVideoInput();
  if(!def.isNull()) return def;
  return list.isEmpty() ? QCameraDevice() : list.first();
}

// the pixel format and resolution last chosen in the snapshot dialog; else the smallest picture that covers the largest SSTV mode (BEACONWANTWIDTH x
// BEACONWANTHEIGHT, in either orientation: a phone's sensor is sideways), or the biggest the camera has when none does
QCameraFormat beaconCapture::chooseFormat(const QCameraDevice &cd) const
{
  QSettings qSettings;
  qSettings.beginGroup("CAMERA");
  QString wantedDevice=qSettings.value("device").toString();
  QString wantedFormat=qSettings.value("format").toString();
  QString wantedSize=qSettings.value("size").toString();
  qSettings.endGroup();
  for(const QCameraFormat &f : cd.videoFormats())
    {
      if(cd.description()==wantedDevice
         && QVideoFrameFormat::pixelFormatToString(f.pixelFormat())==wantedFormat
         && QString("%1x%2").arg(f.resolution().width()).arg(f.resolution().height())==wantedSize)
        return f;
    }
  QCameraFormat covering,biggest;
  qint64 coveringArea=0,biggestArea=0;
  for(const QCameraFormat &f : cd.videoFormats())
    {
      const int w=f.resolution().width(),h=f.resolution().height();
      const qint64 area=qint64(w)*h;
      if(area>biggestArea) {biggest=f; biggestArea=area;}
      const bool covers=(w>=BEACONWANTWIDTH && h>=BEACONWANTHEIGHT) || (w>=BEACONWANTHEIGHT && h>=BEACONWANTWIDTH);
      // among the pictures that cover it, the smallest
      if(covers && (covering.isNull() || area<coveringArea))
        {
          covering=f;
          coveringArea=area;
        }
    }
  return covering.isNull() ? biggest : covering;
}

void beaconCapture::start()
{
  if(running) return;
  running=true;
  problem.clear();
  watchdog.start();
  openCamera();
}

void beaconCapture::stop()
{
  running=false;
  watchdog.stop();
  closeCamera();
  problem.clear();
}

void beaconCapture::openCamera()
{
  if(cameraPtr) return;
  QCameraDevice dev=chooseDevice();
  if(dev.isNull())
    {
      fail("no camera found");
      return;
    }
  cameraPtr=new QCamera(dev,this);
  captureSession.setCamera(cameraPtr);
  connect(cameraPtr,&QCamera::errorOccurred,this,&beaconCapture::slotCameraError);
  QCameraFormat fmt=chooseFormat(dev);
  if(!fmt.isNull()) cameraPtr->setCameraFormat(fmt);
  lastFrame.invalidate();
  openedAt.start();
  cameraPtr->start();
}

void beaconCapture::closeCamera()
{
  if(!cameraPtr) return;
  cameraPtr->stop();
  captureSession.setCamera(nullptr);
  cameraPtr->deleteLater();
  cameraPtr=nullptr;
  lastFrame.invalidate();
  lastImage=QImage();
  rawImage=QImage();
  lastImageCurrent=false;
  lastImageAt.invalidate();
}

// the camera is lost: close it, say so (once per reason) and let the watchdog open it again
void beaconCapture::fail(const QString &reason)
{
  closeCamera();
  lostAt.start();
  if(reason==problem) return;
  problem=reason;
  addToLog(QString("beacon camera: %1").arg(reason),LOGCAM);
  emit failed(reason);
}

void beaconCapture::slotVideoFrameChanged(const QVideoFrame &frame)
{
  if(!cameraPtr || !frame.isValid()) return;
  lastFrame.start();
  if(!problem.isEmpty())
    {
      problem.clear();
      emit recovered();
    }
  // A frame can only be converted while the camera hands it over (later it is gone), and converting every frame of a
  // webcam takes a good part of a core: so only so often, and grab() gives the last picture converted.
  const int gate=previewWanted ? previewInterval : BEACONIDLEMS;
  if(convertGate.isValid() && !convertGate.hasExpired(gate)) return;
  convertGate.start();
  QElapsedTimer cost;
  cost.start();
  QImage raw=frame.toImage();
  if(raw.isNull())
    {
      addToLog(QString("beacon camera: toImage() failed, pixelFormat=%1")
               .arg(QVideoFrameFormat::pixelFormatToString(frame.pixelFormat())),LOGCAM);
      return;
    }
  rawImage=raw;
  rawRotation=int(frame.rotation());   // turned and mirrored the way the camera says (a phone's sensor is sideways), when a picture is taken
  rawMirrored=frame.mirrored();
  lastImageCurrent=false;
  lastImageAt.start();
  if(previewWanted)
    {
      // the live picture is turned small: a quarter of the pixels is a quarter of the work, here and in the template and the screen after it
      QImage small=raw.width()>BEACONPREVIEWWIDTH ? raw.scaledToWidth(BEACONPREVIEWWIDTH,Qt::FastTransformation) : raw;
      emit liveFrame(orientedImage(small,rawRotation,rawMirrored));
      // everything the live picture takes is in the signal above (it is a direct call): the next one waits three times as long
      previewInterval=qBound(int(BEACONPREVIEWMIN),int(cost.elapsed())*3,int(BEACONPREVIEWMAX));
    }
}

QImage beaconCapture::grab(int maxAgeMs)
{
  if(!cameraPtr || rawImage.isNull() || !lastImageAt.isValid() || lastImageAt.elapsed()>maxAgeMs) return QImage();
  if(!lastImageCurrent)
    {
      lastImage=orientedImage(rawImage,rawRotation,rawMirrored);
      lastImageCurrent=true;
    }
  return lastImage;
}

// reopens a lost camera, and closes one that stopped delivering pictures (unplugged, USB reset, back from sleep)
void beaconCapture::slotWatchdog()
{
  if(!running) return;
  if(!cameraPtr)
    {
      if(lostAt.isValid() && lostAt.hasExpired(BEACONRETRY)) openCamera();
      return;
    }
  if(lastFrame.isValid())
    {
      if(lastFrame.hasExpired(BEACONSTALL)) fail("camera stopped sending pictures");
    }
  else if(openedAt.hasExpired(BEACONFIRSTFRAME))
    {
      fail("camera gave no picture");
    }
}

void beaconCapture::slotCameraError(QCamera::Error error,const QString &errorString)
{
  if(error==QCamera::NoError) return;
  fail(errorString.isEmpty() ? QString("camera error") : QString("camera error: %1").arg(errorString));
}

// a camera was plugged in: do not wait for the next try
void beaconCapture::slotDevicesChanged()
{
  if(running && !cameraPtr) openCamera();
}
