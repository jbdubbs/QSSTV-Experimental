#include "soundbase.h"
#include "logging.h"
#include "configparams.h"
#include "arraydumper.h"
#include "rawclock.h"
#include "uimode.h"

#include <QDebug>
#include <QApplication>
#include <QElapsedTimer>
#include <cmath>
#include <unistd.h>
#include <time.h>
#include <sys/time.h>


const QString captureStateStr[soundBase::CPEND+1]=
{
  "Capture Init",
  "Capture Starting",
  "Capture Running",
  "Capture Listen Starting",
  "Capture Listen",
  "Capture End"
};


const QString playbackStateStr[soundBase::PBEND+1]=
{
  "Playback Init",
  "Playback Starting",
  "Playback Running",
  "Playback End"
};



soundBase::soundBase(QObject *parent) : QThread(parent)
{
  captureState=CPINIT;
  playbackState=PBINIT;
  soundDriverOK=false;
  stopThread=false; // objects are single-use (restartSound() recreates), so not reset in run(): that raced an early stopSoundThread()
  fileSource=false;
  fileEof=false;
  fileCancelled=false;
  filePaced=false;
  fileTailLeft=0;
  fileNoiseState=12345;
  overruns=0;
  stampFrames=0;
  downsampleFilterPtr=new downsampleFilter(DOWNSAMPLESIZE,true);

}

soundBase::~soundBase()
{
  delete downsampleFilterPtr;
}

void soundBase::run()
{
  unsigned int delay=0;  //todo check use of delay
  while(!stopThread)
    {
      // Stop pressed during a transmission: the speaker would play on what is queued for it (a second or more) while the receiver, which starts
      // at once, listens through the microphone and takes the end of the picture for a new one. Done before the capture is prepared below.
      if(abortPlaybackRequested.exchange(false)) abortPlayback();
      if((captureState==CPINIT) &&   (playbackState==PBINIT))
        {
          idleTick();
          msleep(100);
          continue;
        }
      switch (captureState)
        {
        case CPINIT:
          break;
        case CPSTARTING:
          prepareCapture();
          flushCapture();
          rxBuffer.reset(); //clear the rxBuffer
          rxVolumeBuffer.reset();
          switchCaptureState(CPRUNNING);
          break;
        case CPRUNNING:
          if (capture()==0) msleep(1);
          break;
        case CPLISTENSTART:
          prepareCapture();
          flushCapture();
          switchCaptureState(CPLISTEN);
          break;
        case CPLISTEN:
          if(captureListen()==0) msleep(1);
          break;
        case CPEND:
          switchCaptureState(CPINIT);
          break;
        }
      switch(playbackState)
        {
        case PBINIT:
          break;
        case PBSTARTING:
          preparePlayback();
          flushPlayback();
          prebuf=true;
          if (play()==0) msleep(10);
          else
            {
              prebuf=false;
              switchPlaybackState(PBRUNNING);
              addToLog("playback started",LOGSOUND);
            }
          break;
        case PBRUNNING:
          if (play()==0)
            {
              if(txFileName.isEmpty() && !txFileDone)
                {
                  // the buffer ran dry before the transmitter said it was done: what it still sends is not played (#229)
                  txUnderruns++;
                  addToLog(QString("playback ended on an empty buffer after %1 s of audio, the transmission was not finished").arg(txFramesPlayed.load()/double(BASESAMPLERATE),0,'f',1),LOGSOUND);
                }
              addToLog(QString("playback stopped: delay=%1").arg(delay),LOGSOUND);
              waitPlaybackEnd();
              msleep(delay);
              waveOut.close();
              addToLog("playback stopped",LOGSOUND);
              switchPlaybackState(PBINIT);
            }
          msleep(0);
          break;
        case PBEND:
          switchPlaybackState(PBINIT);
          break;
        }
    }
}

// seconds of low level noise fed after the end of a decoded file
#define FILETAILSECONDS 5

/*!
  One block of the file source: the next DOWNSAMPLESIZE samples of the recording, then (after the end of the file)
  low level noise. Sets endAfterBlock once the noise tail has been delivered.
*/
int soundBase::readFileBlock(bool &endAfterBlock)
{
  int got=0;
  if(!fileEof)
    {
      got=fileReader.read(tempRXBuffer,DOWNSAMPLESIZE);
      if(got<DOWNSAMPLESIZE) fileEof=true;
      if(got>0 && (fileGainDb!=0 || fileNoiseDbfs<0))
        {
          const double gain=pow(10.0,fileGainDb/20.0);
          const double sigma=(fileNoiseDbfs<0) ? 32768.0*pow(10.0,fileNoiseDbfs/20.0) : 0;
          for(int i=0;i<got;i++)
            {
              double v=tempRXBuffer[i]*gain;
              if(sigma>0)
                {
                  // approximately gaussian: sum of 12 uniforms
                  double g=-6;
                  for(int k=0;k<12;k++)
                    {
                      fileNoiseState=fileNoiseState*1664525u+1013904223u;
                      g+=(fileNoiseState>>8)/16777216.0;
                    }
                  v+=g*sigma;
                }
              tempRXBuffer[i]=(qint16)(v>32767 ? 32767 : (v<-32768 ? -32768 : v));
            }
        }
    }
  if(fileEof)
    {
      for(int i=got;i<DOWNSAMPLESIZE;i++)
        {
          fileNoiseState=fileNoiseState*1664525u+1013904223u;
          tempRXBuffer[i]=(qint16)((int)((fileNoiseState>>16)%7)-3);
        }
      fileTailLeft-=DOWNSAMPLESIZE-got;
      if(fileTailLeft<=0) endAfterBlock=true;
      got=DOWNSAMPLESIZE;
    }
  return got;
}

int soundBase::capture()
{
  int count=0;
  bool endAfterBlock=false;
  if(rxBuffer.spaceLeft()<RXSTRIPE) return 0;
  if(fileSource)
    {
      count=readFileBlock(endAfterBlock);
      if(filePaced) msleep((100*count)/BASESAMPLERATE); // about 10 times real time, so the picture builds up visibly
    }
  else if(soundRoutingInput==SNDINFROMFILE)
    {
      count=waveIn.read((qint16*)tempRXBuffer,DOWNSAMPLESIZE);
      //delay to give realtime feeling
      if(count<0)
        {
          // we have an error in reading the wav file
          waveIn.close();
          switchCaptureState(CPINIT);
        }
      else if(count==0)
        {
          switchCaptureState(CPEND);
        }
      //    msleep((1000*count)/sampleRate);
      msleep((100*count)/sampleRate);
    }
  else if(soundDriverOK)
    {
      // read from soundcard
      count=read(countAvailable);
      if(count==0) return 0;
      if(count !=DOWNSAMPLESIZE)
        {
          switchCaptureState(CPINIT);
        }

      if((storedFrames<=(ulong)recordingSize*1048576L) && (soundRoutingInput==SNDINCARDTOFILE))
        {
          addToLog(QString("written %1 tofile").arg(count),LOGSOUND);
          waveOut.write((quint16*)tempRXBuffer,count,false);
          storedFrames+=count;
        }
    }
  downsampleFilterPtr->useDrmFilter(transmissionModeIndex==TRXDRM);
  downsampleFilterPtr->downSample4(tempRXBuffer);
  volume=downsampleFilterPtr->avgVolumeDb;
  rxBuffer.putNoCheck(downsampleFilterPtr->filteredDataPtr(),RXSTRIPE);
  rxVolumeBuffer.putNoCheck(downsampleFilterPtr->getVolumePtr(),RXSTRIPE);
  if(endAfterBlock) switchCaptureState(CPEND);
  return count;
}

int soundBase::captureListen()
{
  int count=read(countAvailable);
  if(count<=0) return 0;
  if(count>DOWNSAMPLESIZE) count=DOWNSAMPLESIZE;
  {
    // the soundcard's own timeline, whether or not the caller keeps up with rawRxBuffer
    double now=rawMonotonicSeconds();
    QMutexLocker lock(&stampMutex);
    stampFrames+=count;
    if(stamps.size()<100000) stamps.push_back({stampFrames,now});
  }
  if((int)rawRxBuffer.spaceLeft()<count)
    {
      overruns++;
      return count;
    }
  FILTERPARAMTYPE rawSamples[DOWNSAMPLESIZE];
  for(int i=0;i<count;i++) rawSamples[i]=FILTERPARAMTYPE(tempRXBuffer[i]);
  rawRxBuffer.putNoCheck(rawSamples,count);
  return count;
}

bool soundBase::startListen()
{
  if(!soundDriverOK)
    {
      errorHandler(noDeviceText(),"");
      return false;
    }
  switchPlaybackState(PBINIT);
  fileSource=false;
  rawRxBuffer.reset();
  overruns=0;
  {
    QMutexLocker lock(&stampMutex);
    stamps.clear();
    stampFrames=0;
  }
  if(!isRunning()) start();
  switchCaptureState(CPLISTENSTART);
  return true;
}

void soundBase::takeListenStamps(std::vector<listenStamp> &out)
{
  QMutexLocker lock(&stampMutex);
  out.insert(out.end(),stamps.begin(),stamps.end());
  stamps.clear();
}

void soundBase::stopListen()
{
  if(captureState==CPLISTENSTART || captureState==CPLISTEN) switchCaptureState(CPINIT);
  rawRxBuffer.reset();
}


void soundBase::idleTX()
{
  txAborted=true;   // stopped by the user: the frames left over are not a fault (#229)
  abortPlaybackRequested=true;   // before the state: the sound thread drops what is queued for the speaker before anything else is done
  waveOut.closeFile();
  waveIn.closeFile();
  playbackState=PBINIT;
}

void soundBase::idleRX()
{
  if(fileSource && captureState!=CPINIT) fileCancelled=true;   // stopped before the end of the file
  captureState=CPINIT;


  waveOut.closeFile();
  waveIn.closeFile();

}


void soundBase::stopSoundThread()
{
  idleRX();
  idleTX();
  stopThread=true;
  // Bounded: a backend call wedged on a dead device must not hang the GUI forever.
  QElapsedTimer waitTimer;
  waitTimer.start();
  while(isRunning() && waitTimer.elapsed()<3000)
    {
      QApplication::processEvents();
      wait(10);
    }
  if(isRunning())
    {
      addToLog("sound thread did not stop in time; abandoning it",LOGSOUND);
      return; // closeDevices() under a still-running thread would be unsafe
    }
  closeDevices();
}


bool soundBase::startCapture()
{
  switchPlaybackState(PBINIT);
  soundIOPtr->rxBuffer.reset();
//  soundIOPtr->rxVolumeBuffer.reset();
  downsampleFilterPtr->init();
  storedFrames=0;
  switch(soundRoutingInput)
    {
    case SNDINFROMFILE:
      {
        if(!waveIn.openFileForRead("",true))
          {
            errorHandler("File not opened","");
            return false;
          }
      }
      break;
    case SNDINCARDTOFILE:
      {
        if(!soundDriverOK)
          {
            errorHandler(noDeviceText(),"");
            return false;
          }
        if(!waveOut.openFileForWrite("",true,true)) // always output stereo
          {
            errorHandler("File not opened","");
            return false;
          }
      }
      break;
    case SNDINCARD:
      if(!soundDriverOK)
        {
          errorHandler(noDeviceText(),"");
          return false;
        }
      break;
    }
  switchCaptureState(CPSTARTING);
  return true;
}

bool soundBase::startFileCapture(const QString &path,bool realtimePacing,QString &error)
{
  switchPlaybackState(PBINIT);
  soundIOPtr->rxBuffer.reset();
  rawRxBuffer.reset();
  downsampleFilterPtr->init();
  storedFrames=0;
  fileReader.close();
  if(!fileReader.open(path,error))
    {
      fileSource=false;
      return false;
    }
  fileSource=true;
  fileEof=false;
  fileCancelled=false;
  filePaced=realtimePacing;
  fileTailLeft=(long)FILETAILSECONDS*BASESAMPLERATE;
  switchCaptureState(CPSTARTING);
  return true;
}

void soundBase::clearFileSource()
{
  fileReader.close();
  fileSource=false;
  fileEof=false;
  fileCancelled=false;
}

QString soundBase::txFileName;
volatile bool soundBase::txFileDone=false;
volatile bool soundBase::finishPictureOnStop=false;
double soundBase::fileGainDb=0;
double soundBase::fileNoiseDbfs=0;

int soundBase::play()
{
  unsigned int numFrames;
  int framesWritten;
  if(!txFileName.isEmpty() && !prebuf && !txFileDone && txBuffer.count()==0)
    {
      // Encoding to a file nothing paces us like a sound card does: an empty buffer only means the TX
      // thread is behind, not that the transmission is over (waitEnd() sets txFileDone for that).
      msleep(1);
      return 1;
    }
  if(prebuf)
    {
      if(txBuffer.count()<(DOWNSAMPLESIZE*8))
        {
          return 0;
        }
    }
  if((numFrames=txBuffer.count())>=DOWNSAMPLESIZE) numFrames=DOWNSAMPLESIZE;
  if(numFrames>0)
    {
      framesWritten=0;
    }
  // copy first: the ring buffer wraps, so writing straight from its read pointer ran past the end of the buffer
  // whenever a block straddled the wrap (garbage in the wav every 65536 frames)
  txBuffer.copyNoCheck(tempTXBuffer,numFrames);
  if(soundRoutingOutput==SNDOUTTOFILE || !txFileName.isEmpty())  // output the wav-file
    {

      if(storedFrames<=(ulong)recordingSize*1048576L)
        {
          waveOut.write((quint16*)tempTXBuffer,numFrames,true); //always stereo
          storedFrames+=numFrames;
        }
    }
  addToLog(QString("frames to write: %1 at %2 buffered:%3").arg(numFrames).arg(txBuffer.getReadIndex()).arg(txBuffer.count()),LOGSOUND);

  //  framesWritten=write(numFrames);
  if(!txFileName.isEmpty()) return numFrames;   // encoding to a file: no sound card
  framesWritten=write(DOWNSAMPLESIZE);
  addToLog(QString("frames written: %1").arg(framesWritten),LOGSOUND);
  if(framesWritten<0)
    {
      // the frames are gone from the ring and the device did not take them: the rest of the transmission is not heard (#229)
      if(txFramesLost.fetch_add(numFrames)==0)
        {
          addToLog(QString("Sound write error after %1 s of audio: %2").arg(txFramesPlayed.load()/double(BASESAMPLERATE),0,'f',1).arg(lastErrorStr),LOGSOUND);
        }
      else
        {
          addToLog("Sound write error",LOGSOUND);
        }
    }
  else txFramesPlayed+=numFrames;
  return numFrames;
}

bool soundBase::startPlayback()
{
  switchCaptureState(CPINIT);
  if(!soundDriverOK && txFileName.isEmpty())
    {
      errorHandler(noDeviceText(),"");
      return false;
    }
  storedFrames=0;
  txFileDone=false;
  txAborted=false;
  txFramesLost=0;
  txFramesDropped=0;
  txFramesPlayed=0;
  txUnderruns=0;
  soundIOPtr->txBuffer.reset();
  if(!txFileName.isEmpty())
    {
      if(!waveOut.openFileForWrite(txFileName,false,true))
        {
          errorHandler("File not opened",txFileName);
          return false;
        }
    }
  else if(soundRoutingOutput==SNDOUTTOFILE)
    {

      if(!waveOut.openFileForWrite("",true,true)) // indicate stereo
        {
          errorHandler("File not opened","");
          return false;
        }
    }
  playbackState=PBSTARTING;

  addToLog(QString("start playback, txbuffercount: %1").arg(txBuffer.count()),LOGSOUND);
  return true;
}


QString soundBase::noDeviceText()
{
  return uiMode::qml() ? QStringLiteral("No valid sound device (see Settings > Audio and radio)") : QStringLiteral("No valid sound device (see configuration)");
}

void soundBase::errorHandler(QString title, QString info)
{
  addToLog(title+" "+info,LOGSOUND);
  lastErrorStr=title+" "+info;
}

void soundBase::switchCaptureState(ecaptureState cs)
{
  addToLog(QString("Switching from captureState %1 to %2").arg(captureStateStr[captureState]).arg(captureStateStr[cs]),LOGSOUND);
  captureState=cs;
}

void soundBase::switchPlaybackState(eplaybackState ps)
{
  addToLog(QString("Switching from playbackState %1 to %2").arg(playbackStateStr[playbackState]).arg(playbackStateStr[ps]),LOGSOUND);
  playbackState=ps;
}
