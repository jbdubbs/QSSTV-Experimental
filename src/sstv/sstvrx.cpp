#include "sstvrx.h"
#include <algorithm>
#include <cmath>
#include <QApplication>
#include "appglobal.h"
#include "configparams.h"
#include "dispatcher.h"
#include "filterparam.h"
#include "filters.h"
#include "noiseblanker.h"
#include "cnrmeter.h"
#include <cstdlib>
#include <cstring>
#include "modes/modebase.h"
#include "rxtrace.h"


#ifndef QT_NO_DEBUG
#include "arraydumper.h"
#include "scope/scopeview.h"
#include "scope/scopeoffset.h"
#endif

QString defaultImageFormat;
int minCompletion;

#define DECAY 0.9956

const QString stateStr[sstvRx::END+1]=
{
  "Hunting",
  "Processing",
  "WaitForSync",
  "SlantAdjust",
  "Restart",
  "Sync Lost",
  "Wait",
  "OfdmRx",
  "End"
};


sstvRx::sstvRx(QObject *parent) : QObject(parent),syncNarrowProc(true),syncWideProc(false)
{
  // direct: the slot runs in the thread that processes the audio, which is the only one that touches lastMicEText
  connect(&syncWideProc,SIGNAL(micEReceived(QString,QString,QByteArray,QByteArray)),SLOT(slotMicE(QString,QString,QByteArray,QByteArray)),Qt::DirectConnection);
  syncFilterPtr=NULL;
  videoFilterPtr=NULL;
  for(int k=0;k<VIDEOTRACKS-1;k++)
    {
      videoFilterAltPtr[k]=NULL;
      videoFilterBackfill[k]=NULL;
      bufferVideoDemodAlt[k]=new buffer<quint16,22>;
    }
  altWanted=false;
  altLive=false;
  altValidBack=0;
  altMask=0;
  audioHist=0;
  videoTrack=0;
  forcedTrack=-1;
  avgWindow=7;
  if(qEnvironmentVariableIsSet("QSSTV_AVGPHASE")) avgWindow=qEnvironmentVariableIntValue("QSSTV_AVGPHASE");   // tests: 1 = off
  if(avgWindow<1) avgWindow=1;
  if(avgWindow>15) avgWindow=15;
  avgWindow|=1;
  if(qEnvironmentVariableIsSet("QSSTV_VIDEO_TRACK")) forcedTrack=qEnvironmentVariableIntValue("QSSTV_VIDEO_TRACK");   // tests: 0..3 a track, -2 the first only
  syncProcPtr=NULL;
  endCause="imageend";
#ifndef QT_NO_DEBUG
  scopeViewerData=new scopeView("Data Scope");
  scopeViewerSyncNarrow=new scopeView("Sync Scope Narrow");
  scopeViewerSyncWide=new scopeView("Sync Scope Wide");
#endif
}

void sstvRx::init()
{
  if(!blankerPtr)
    {
      const char *e=getenv("QSSTV_NOISE_BLANKER");
      if(!(e && e[0]=='0')) blankerPtr=new noiseBlanker(RXSTRIPE,SAMPLERATE);
    }
  if(blankerPtr) blankerPtr->reset();
  if(cnrPtr) cnrPtr->reset();
  memset(volHeld,0,sizeof(volHeld));
  setFilters(); // setup sstvRx Filters
  resetParams(true);
  rxTraceLatency()=blankerPtr?RXSTRIPE:0;     // after resetParams, which clears it
#ifndef QT_NO_DEBUG
  scopeViewerData->setAlternativeScaleMultiplier(SUBSAMPLINGFACTOR/rxClock);
  scopeViewerData->setCurveName("RX VOL",SCDATA1);
  scopeViewerData->setCurveName("TEST",SCDATA2);
  scopeViewerData->setCurveName("STATE",SCDATA3);
  scopeViewerData->setCurveName("DEMOD",SCDATA4);
  scopeViewerData->setAxisTitles("Samples","int","State");
  scopeViewerSyncNarrow->setAlternativeScaleMultiplier(SUBSAMPLINGFACTOR/rxClock);
  scopeViewerSyncWide->setAlternativeScaleMultiplier(SUBSAMPLINGFACTOR/rxClock);
#endif
}
void sstvRx::resetParams(bool bufferReset)
{
  if(ofdm.active()) ofdm.abort();     // (a stop or a restart: nothing of the picture is kept; the end of a picture goes through endOfdm())
  SSTVState=HUNTING;
  bufferCounter=0;
  videoTrack=0;
  altOff();
  if(bufferReset)
    {
      addToLog("reset Buffers",LOGRXMAIN);
      agcVolume=0;
      audioHist=0;
      bufferVideoDemod.reset();
      bufferVideoDemodAvg.reset();
      bufferConfidence.reset();
      for(int k=0;k<VIDEOTRACKS-1;k++) bufferVideoDemodAlt[k]->reset();
      bufferSync1200Vol.reset();
      bufferSync1900Vol.reset();
      bufferInputVol.reset();
      bufferInputAudio.reset();
      bufferRawAudio.reset();
      syncNarrowProc.reset();
      syncWideProc.reset();
      rxTraceLatency()=0;      // the sample counters start again: from here on they count from this point of the input, the blanker's delay is no longer in them
    }
  else
    {
      syncNarrowProc.init();
      syncWideProc.init();
    }
}

sstvRx::~sstvRx()
{
  delete blankerPtr;
  delete cnrPtr;
  if(videoFilterPtr!=NULL) delete videoFilterPtr;
  for(int k=0;k<VIDEOTRACKS-1;k++)
    {
      if(videoFilterAltPtr[k]!=NULL) delete videoFilterAltPtr[k];
      if(videoFilterBackfill[k]!=NULL) delete videoFilterBackfill[k];
      delete bufferVideoDemodAlt[k];
    }
  if(syncFilterPtr !=NULL) delete syncFilterPtr;
}

void sstvRx::setFilters()
{
  if(videoFilterPtr==NULL)
    videoFilterPtr=new videoFilter(RXSTRIPE,1.0,avgWindow);
  else
    videoFilterPtr->init();
  static const double scale[VIDEOTRACKS]={1.0,1.3,1.7,2.2};
  for(int k=0;k<VIDEOTRACKS-1;k++)
    {
      if(videoFilterAltPtr[k]==NULL) videoFilterAltPtr[k]=new videoFilter(RXSTRIPE,scale[k+1]);
      else videoFilterAltPtr[k]->init();
    }
  if(syncFilterPtr==NULL) syncFilterPtr=new syncFilter(RXSTRIPE);
  else syncFilterPtr->init();
}


//void sstvRx::run(DSPFLOAT *dataPtr, unsigned int *inputVolumePtr)
void sstvRx::run(DSPFLOAT *dataPtr,DSPFLOAT *volumePtr)
{
  DSPFLOAT cleaned[RXSTRIPE],volume[RXSTRIPE];
  float rawAudio[RXSTRIPE];
  for(int i=0;i<RXSTRIPE;i++) rawAudio[i]=(float)dataPtr[i];
  bufferRawAudio.putNoCheck(rawAudio,RXSTRIPE);
  if(blankerPtr)
    {
      // bursts of static out before every filter of the receiver; the audio comes out one stripe later, so does the volume. Switched off on the
      // Receive tab, the blanker still delays the audio by the stripe (nothing moves in time when it is switched during a picture)
      blankerPtr->setEnabled(rxNoiseBlanker);
      blankerPtr->process(dataPtr,cleaned);
      memcpy(volume,volHeld,sizeof(volume));
      memcpy(volHeld,volumePtr,sizeof(volHeld));
      dataPtr=cleaned;
      volumePtr=volume;
    }
  bufferCounter++;
  if(videoFilterPtr==NULL)
    {
      errorOut() << "videoFltr NULL";
      return;
    }
  videoFilterPtr->process(dataPtr);
  bufferVideoDemod.putNoCheck(videoFilterPtr->demodPtr,RXSTRIPE);
  if(videoFilterPtr->demodAvgPtr) bufferVideoDemodAvg.putNoCheck(videoFilterPtr->demodAvgPtr,RXSTRIPE);
  else bufferVideoDemodAvg.advance(RXSTRIPE);
  {
    // confidence: the carrier-to-noise ratio of the sample (cnrMeter), and 0 where the noise blanker made the audio up. The video filter delays by half its length, so a
    // made-up input sample shows in the demodulated sample that much later; 0.5 ms either side as well
    quint16 conf[RXSTRIPE];
    if(!cnrPtr) cnrPtr=new cnrMeter(SAMPLERATE,videoFilterCoefFIR,VIDEOFIRNUMTAPS,VIDEOFIRGAIN);
    cnrPtr->process(dataPtr,videoFilterPtr->demodPowPtr,conf,RXSTRIPE);
    const int D=(VIDEOFIRNUMTAPS-1)/2,W=SAMPLERATE/2000;
    if((int)bridgedTail.size()!=D+W) bridgedTail.assign(D+W,0);
    if(blankerPtr)
      {
        const char *m=blankerPtr->bridged();
        std::vector<char> all(bridgedTail);                    // the marks still to come out of the filter, then this stripe's
        all.insert(all.end(),m,m+RXSTRIPE);
        // demodulated sample i is input sample i-D: all[i-D+(D+W)] = all[i+W]
        for(int i=0;i<RXSTRIPE;i++)
          {
            bool b=false;
            for(int j=i;j<=i+2*W && !b;j++) b=all[j]!=0;      // input samples i-D-W .. i-D+W
            if(b) conf[i]=0;
          }
        bridgedTail.assign(all.end()-(D+W),all.end());
      }
    bufferConfidence.putNoCheck(conf,RXSTRIPE);
  }
  // the audio as float, as it is kept in bufferInputAudio: the wider tracks filter this copy, live or filled in later from the history, so
  // that both give the same result
  float audio[RXSTRIPE];
  for(int i=0;i<RXSTRIPE;i++) audio[i]=(float)dataPtr[i];
  if(forcedTrack!=-2)
    {
      if(altLive)
        {
          DSPFLOAT audioD[RXSTRIPE];
          for(int i=0;i<RXSTRIPE;i++) audioD[i]=audio[i];
          for(int k=0;k<VIDEOTRACKS-1;k++)
            {
              if(altMask&(1u<<k))
                {
                  videoFilterAltPtr[k]->process(audioD);
                  bufferVideoDemodAlt[k]->putNoCheck(videoFilterAltPtr[k]->demodPtr,RXSTRIPE);
                }
              else bufferVideoDemodAlt[k]->advance(RXSTRIPE);        // a track nobody reads is not filtered (only its write index follows)
            }
          altValidBack+=RXSTRIPE;
          if(altValidBack>(bufferVideoDemod.getBufferSize()-4*RXSTRIPE)) altValidBack=bufferVideoDemod.getBufferSize()-4*RXSTRIPE;
        }
      else
        {
          for(int k=0;k<VIDEOTRACKS-1;k++) bufferVideoDemodAlt[k]->advance(RXSTRIPE);
        }
    }
  audioHist+=RXSTRIPE;
  if(audioHist>bufferVideoDemod.getBufferSize()-4*RXSTRIPE) audioHist=bufferVideoDemod.getBufferSize()-4*RXSTRIPE;
  syncFilterPtr->process(dataPtr);
  bufferSync1200Vol.putNoCheck(syncFilterPtr->detect1200Ptr,RXSTRIPE);
  bufferSync1900Vol.putNoCheck(syncFilterPtr->detect1900Ptr,RXSTRIPE);
  bufferInputVol.putNoCheck(volumePtr ,RXSTRIPE);
  bufferInputAudio.putNoCheck(audio,RXSTRIPE);
  // an analog OFDM picture takes the audio itself, the stripes that follow the one that started it
  if(SSTVState==OFDMRX && !ofdm.feed(rawAudio,RXSTRIPE)) endOfdm(ofdm.receiving() ? "carrier" : "no lock");

  while (bufferVideoDemod.count())
    {
      syncWideProc.freqPtr=bufferVideoDemod.readPointer();
      syncNarrowProc.freqPtr=bufferVideoDemod.readPointer();
      syncWideProc.syncVolumePtr =bufferSync1200Vol.readPointer();
      syncNarrowProc.syncVolumePtr =bufferSync1900Vol.readPointer();
      syncWideProc.inputVolumePtr=bufferInputVol.readPointer();
      syncNarrowProc.inputVolumePtr=bufferInputVol.readPointer();
      syncWideProc.audioPtr=bufferInputAudio.readPointer();
      syncNarrowProc.audioPtr=bufferInputAudio.readPointer();

      displaySyncEvent* ce;
      if(syncProcPtr)
        {
          ce = new displaySyncEvent(syncProcPtr->syncQuality);
        }
      else
        {
          ce = new displaySyncEvent(0);
        }
      QApplication::postEvent(dispatcherPtr, ce);
#ifndef QT_NO_DEBUG
      scopeViewerData->addData(SCDATA1,bufferInputVol.readPointer(),syncWideProc.sampleCounter,RXSTRIPE);
      scopeViewerData->addData(SCDATA2,dataPtr,syncWideProc.sampleCounter,RXSTRIPE);
      scopeViewerData->addData(SCDATA4,bufferVideoDemod.readPointer(),syncWideProc.sampleCounter,RXSTRIPE);
#endif

      process();
    }
  //  addToLog(QString("After process readIndex:=%1 sampleCounter:=%2").arg(bufferVideoDemod.getReadIndex()).arg(syncProcPtr->sampleCounter),LOGRXFUNC);
}

quint16 *sstvRx::modeDemodPtr()
{
  if(activeTrack()>0) return bufferVideoDemodAlt[activeTrack()-1]->readPointer();
  if(avgWindow>1 && rxAvgPhase) return bufferVideoDemodAvg.readPointer();
  return bufferVideoDemod.readPointer();
}

/**
  \brief let the mode of the picture process the stripe: it reads the pixels from the track of the video filter chosen, and measures the noise on the first
*/

modeBase::eModeBase sstvRx::processMode(unsigned int syncPos,bool goToSync,unsigned int rxPos)
{
  static const double widthScale[VIDEOTRACKS]={1.0,1.3,1.7,2.2};
  syncProcPtr->currentModePtr->setConfidenceDemod(bufferConfidence.readPointer());
  syncProcPtr->currentModePtr->setVideoWidthScale(widthScale[activeTrack()]);
  return syncProcPtr->currentModePtr->process(modeDemodPtr(),syncPos,goToSync,rxPos);
}

void sstvRx::demodSkip(unsigned int n)
{
  bufferVideoDemod.skip(n);
  bufferVideoDemodAvg.skip(n);
  bufferConfidence.skip(n);
  if(forcedTrack!=-2) for(int k=0;k<VIDEOTRACKS-1;k++) bufferVideoDemodAlt[k]->skip(n);
}

// The stripes are read in one piece from readPointer(), so the read index must stay a multiple of RXSTRIPE: a rewind is rounded down to
// whole stripes (all the callers already give whole stripes), and one that the buffer refuses is logged instead of going unnoticed (#221).
void sstvRx::demodRewind(unsigned int n)
{
  n-=n%RXSTRIPE;
  bool ok=bufferVideoDemod.rewind(n);
  ok=bufferVideoDemodAvg.rewind(n) && ok;
  ok=bufferConfidence.rewind(n) && ok;
  if(forcedTrack!=-2) for(int k=0;k<VIDEOTRACKS-1;k++) ok=bufferVideoDemodAlt[k]->rewind(n) && ok;
  if(!ok) addToLog(QString("rewind of %1 samples refused by the buffer").arg(n),LOGRXFUNC);
  if(altWanted) ensureAlt(bufferVideoDemod.count()+ALTMARGIN);
}

void sstvRx::demodSetReadIndex(unsigned int idx)
{
  bufferVideoDemod.setReadIndex(idx);
  bufferVideoDemodAvg.setReadIndex(idx);
  bufferConfidence.setReadIndex(idx);
  if(forcedTrack!=-2) for(int k=0;k<VIDEOTRACKS-1;k++) bufferVideoDemodAlt[k]->setReadIndex(idx);
  if(altWanted) ensureAlt(bufferVideoDemod.count()+ALTMARGIN);
}

/**
  \brief make the wider tracks valid from needBack samples before the write index on (issue #224)

  They are not run while nothing is received that can use them. When the mode of a picture says they are needed, they are started and run over
  the audio history (bufferInputAudio, which is indexed like the demodulator buffers) from needBack samples ago, one stripe earlier for the
  filters to settle (181 taps), up to the present, and go on live from there. A picture that is read from further back than that later (a new
  clock, a retrace) is served by the same over a span before what is valid, with filters of its own so that the live ones are not disturbed.
*/

void sstvRx::ensureAlt(unsigned int needBack)
{
  if(forcedTrack==-2) return;
  const unsigned int size=bufferVideoDemod.getBufferSize();
  if(needBack>audioHist) needBack=audioHist;            // no audio before that
  if(needBack>size-4*RXSTRIPE) needBack=size-4*RXSTRIPE;
  needBack=(needBack+RXSTRIPE-1)/RXSTRIPE*RXSTRIPE;     // whole stripes: the write index is a multiple of RXSTRIPE
  if(altLive && needBack<=altValidBack) return;
  const bool wasLive=altLive;
  unsigned int from=needBack;                             // back from the write index where filtering starts
  unsigned int to=wasLive?altValidBack:0;                 // and where it stops
  unsigned int warm=(from+RXSTRIPE<=audioHist)?RXSTRIPE:0;
  from+=warm;
  videoFilter *flt[VIDEOTRACKS-1];
  static const double scale[VIDEOTRACKS]={1.0,1.3,1.7,2.2};
  for(int k=0;k<VIDEOTRACKS-1;k++)
    {
      flt[k]=NULL;
      if(!(altMask&(1u<<k))) continue;
      if(wasLive)
        {
          if(videoFilterBackfill[k]==NULL) videoFilterBackfill[k]=new videoFilter(RXSTRIPE,scale[k+1]);
          else videoFilterBackfill[k]->init();
          flt[k]=videoFilterBackfill[k];
        }
      else
        {
          videoFilterAltPtr[k]->init();
          flt[k]=videoFilterAltPtr[k];
        }
    }
  const unsigned int wr=bufferVideoDemod.getWriteIndex();
  const unsigned int mask=size-1;
  float audio[RXSTRIPE];
  DSPFLOAT audioD[RXSTRIPE];
  for(unsigned int back=from;back>to;back-=RXSTRIPE)
    {
      unsigned int idx=(wr-back)&mask;
      bufferInputAudio.copyAt(idx,audio,RXSTRIPE);
      for(int i=0;i<RXSTRIPE;i++) audioD[i]=audio[i];
      for(int k=0;k<VIDEOTRACKS-1;k++)
        {
          if(flt[k]==NULL) continue;
          flt[k]->process(audioD);
          bufferVideoDemodAlt[k]->putAt(idx,flt[k]->demodPtr,RXSTRIPE);
        }
    }
  altLive=true;
  altValidBack=needBack>altValidBack?needBack:altValidBack;
  if(rxTraceOn())
    {
      rxTrace("ALTFILTER",QString("%1\t%2\tback=%3\tspan=%4\ttracks=%5").arg(wasLive?"extend":"on").arg(syncProcPtr?((double)syncProcPtr->sampleCounter-rxTraceLatency())/SAMPLERATE:0.,0,'f',2)
              .arg(needBack).arg(from-to).arg(altMask));
    }
}

/// the wider tracks stop (nothing is received that can use them)
void sstvRx::altOff()
{
  if(altLive && rxTraceOn()) rxTrace("ALTFILTER",QString("off\t%1").arg(syncProcPtr?((double)syncProcPtr->sampleCounter-rxTraceLatency())/SAMPLERATE:0.,0,'f',2));
  altWanted=false;
  altLive=false;
  altValidBack=0;
}

/**
  \brief the track the pictures of every mode are read from, from the Picture filter setting (issue #235): standard 0, sharp 1, sharpest 2

  MMSSTV's edges are 35 to 40 % narrower than the standard filter's on a clean Martin, Scottie or PD picture, and Robot 36 (3600 pixels a second, three
  pixels of rise time) gains most of all (issue #213). The setting reads every mode through one of the wider filters from the start of the picture. The
  noise a wider filter lets in is the user's choice: the automatic choice by the noise of the sync pulses (issue #213), which had to run all the wider
  filters at once, was replaced by the setting.
*/

int sstvRx::pictureFilterTrack()
{
  static const int track[3]={0,1,2};
  int s=rxPictureFilter;
  if(s<0) s=0;
  if(s>2) s=2;
  return track[s];
}

/**
  \brief which of the wider tracks (bit k: track k+1) run for a picture: only the one that is read (issue #235)

  The mask is taken when the picture starts: a change of the setting during a picture takes effect with the next one (activeTrack() falls back to
  the first track for a track that is not running). A test that forces a track (QSSTV_VIDEO_TRACK) gets that one.
*/

unsigned int sstvRx::altMaskFor() const
{
  if(forcedTrack==-2) return 0;
  const int t=forcedTrack>=0?(forcedTrack<VIDEOTRACKS?forcedTrack:VIDEOTRACKS-1):pictureFilterTrack();
  return t>=1?1u<<(t-1):0;
}

/// the track the picture is read from: the chosen one if it runs, the first track otherwise
int sstvRx::activeTrack() const
{
  if(videoTrack>0 && forcedTrack!=-2 && (altMask&(1u<<(videoTrack-1)))) return videoTrack;
  return 0;
}

/// the track the picture being received is read from: the one the setting (or a test) asks for
void sstvRx::updateVideoTrack()
{
  if(forcedTrack==-2 || syncProcPtr==NULL || syncProcPtr->currentModePtr==NULL)
    {
      videoTrack=0;
      return;
    }
  videoTrack=forcedTrack>=0?(forcedTrack<VIDEOTRACKS?forcedTrack:VIDEOTRACKS-1):pictureFilterTrack();
}

/// a Mic-E burst was heard (#84): the status line shows it until the next picture starts, and the Call box gets the call sign
void sstvRx::slotMicE(QString call,QString text,QByteArray record,QByteArray frame)
{
  lastMicEText=text;
  emit micECallReceived(call);
  QApplication::postEvent(dispatcherPtr,new rxMicEEvent(record,frame));   // the position of the picture (the file next to it); Qt will delete it when done
}

void sstvRx::advanceBuffers()
{
  syncWideProc.sampleCounter+=RXSTRIPE;
  syncNarrowProc.sampleCounter+=RXSTRIPE;
  demodSkip(RXSTRIPE);
  bufferSync1200Vol.skip(RXSTRIPE);
  bufferSync1900Vol.skip(RXSTRIPE);
  bufferInputVol.skip(RXSTRIPE);
  bufferInputAudio.skip(RXSTRIPE);
}

void sstvRx::rewindBuffers(uint rlen)
{
  altOff();              // the picture is over (and the next one decides again): no wider tracks to fill in for the rewind
  rlen-=rlen%RXSTRIPE;   // whole stripes, as demodRewind() does
  syncWideProc.sampleCounter-=rlen;
  syncNarrowProc.sampleCounter-=rlen;
  demodRewind(rlen);
  bufferSync1200Vol.rewind(rlen);
  bufferSync1900Vol.rewind(rlen);
  bufferInputVol.rewind(rlen);
  bufferInputAudio.rewind(rlen);
}




void sstvRx::process()
{
//  unsigned int ri;
  quint32 block;
  quint32 syncPosition;
  quint32 sampleCounterLatch;
  quint32 diff;

  syncProcessor::esyncProcessState syncStateWide;
  syncProcessor::esyncProcessState syncStateNarrow;
  syncProcessor::esyncProcessState syncState;
  rxSSTVStatusEvent *stce;

  if(ofdm.active() && SSTVState!=OFDMRX) ofdm.abort();      // the state was changed from outside (the user stopped the reception)
  if(SSTVState==OFDMRX)
    {
      // the line machinery does not look at this audio: the receiver of the picture has it (run()), the buffers only move on; but the call sign
      // that follows the picture (FSK ID, Mic-E) is read from it, as it would be after any picture (it starts while the picture is still being ended)
      syncWideProc.processIdOnly();
      advanceBuffers();
      return;
    }
  syncWideProc.process();
  {
    esstvMode om;
    if(syncWideProc.takeOfdmVis(om) && SSTVState==HUNTING && syncWideProc.getSyncState(syncPosition)==syncProcessor::MODEDETECT)
      {
        startOfdm(om);
        if(SSTVState==OFDMRX)
          {
            advanceBuffers();
            return;
          }
      }
  }

  syncStateWide=syncWideProc.getSyncState(syncPosition);

  if(syncStateWide!=syncProcessor::MODEDETECT)
    {
      usingWide=true;
      syncNarrowProc.setSyncDetectionEnabled(false);
      syncProcPtr=&syncWideProc;
     }
  else
    {
      syncNarrowProc.process();
      syncStateNarrow=syncNarrowProc.getSyncState(syncPosition);
      if(syncStateNarrow!=syncProcessor::MODEDETECT)
        {
          usingWide=false;
          syncWideProc.setSyncDetectionEnabled(false);
          syncProcPtr=&syncNarrowProc;
        }
      else
        {
          syncProcPtr=NULL;
          syncState=syncProcessor::MODEDETECT;
          if(SSTVState!=HUNTING)
            {
              switchState(HUNTING);
            }
        }
     }
  if(syncProcPtr)
    {
      syncState=syncProcPtr->getSyncState(syncPosition);
    }


  if((syncProcPtr!=0) && (syncProcPtr->getSyncState(syncPosition)==syncProcessor::SYNCLOST))
    {
      switchState(SYNCLOST);
    }
  updateVideoTrack();
  switch (SSTVState)
    {
    case HUNTING:
      if(syncProcPtr==NULL)
        {
          {
            QString idle=lastModeLongStr.isEmpty() ? QString("No sync") : QString("No sync (last: ")+lastModeLongStr+")";
            if(!lastMicEText.isEmpty()) idle+="\n"+lastMicEText;   // under the sync line, a line for each part
            stce= new rxSSTVStatusEvent(idle);
          }
          QApplication::postEvent( dispatcherPtr, stce );  // Qt will delete it when done
          advanceBuffers();
          break; // no sync
        }
      stce= new rxSSTVStatusEvent(QString("Receiving ")+getSSTVModeNameLong(syncProcPtr->getMode()));
      lastUsedModeStr=getSSTVModeNameShort(syncProcPtr->getMode());
      lastModeLongStr=getSSTVModeNameLong(syncProcPtr->getMode());
      QApplication::postEvent( dispatcherPtr, stce );  // Qt will delete it when done
      // fallthrough for first processing
      videoTrack=0;                // the track is chosen by updateVideoTrack() from here on
      {
        const unsigned int m=altMaskFor();
        if(altLive && (m&~altMask)) altOff();         // a track that is not running is needed: start over (the rewind fills it in)
        altMask=m;
        altWanted=m!=0;
      }      // the wider filters are started by the rewind to the picture's start (demodRewind)
      switchState(SLANTADJUST); // for logging
      // clear the call received via fskID
      lastMicEText.clear();
      emit (resetCall());

    case SLANTADJUST:
      sampleCounterLatch=syncProcPtr->sampleCounter; //remember where we've got
//      ri=bufferVideoDemod.getReadIndex();
//      addToLog(QString("rxFunctions: sampleCounterLatch= %1,readIndex=%2").arg(sampleCounterLatch).arg(ri),LOGRXFUNC);
      block=(syncPosition)/RXSTRIPE;
      if(block*RXSTRIPE>syncProcPtr->sampleCounter) // a sync position in the future would make the rewind a huge unsigned number (#221)
        {
          addToLog(QString("slant adjust: sync position %1 is beyond the sample counter %2").arg(syncPosition).arg(syncProcPtr->sampleCounter),LOGRXFUNC);
          block=syncProcPtr->sampleCounter/RXSTRIPE;
        }
      demodRewind(syncProcPtr->sampleCounter-block*RXSTRIPE);
//      ri=bufferVideoDemod.getReadIndex();
      //      addToLog(QString("sc_rewind: block=%1,new readIndex= %2").arg(block).arg(ri),LOGRXFUNC);
      syncProcPtr->sampleCounter=block*RXSTRIPE;
      syncProcPtr->currentModePtr->setRxSampleCounter(syncProcPtr->sampleCounter);
      syncProcPtr->currentModePtr->redrawFast(true);
      if(processMode(syncPosition-syncProcPtr->sampleCounter,true,syncProcPtr->sampleCounter)!=modeBase::MBRUNNING)
        {
          endCause="imageend";
          switchState(END);
          break;
        }


      //    scopeViewerData->addData(SCDATA2,bufferVideoDemod.readPointer(),syncProcPtr->sampleCounter,RXSTRIPE);
      //      addToLog(QString("slant scope add demodIdx=%1; syncProcPtr->sampleCounter=%2").arg(bufferVideoDemod.getReadIndex()).arg(syncProcPtr->sampleCounter),LOGRXFUNC);
#ifndef QT_NO_DEBUG
      scopeViewerData->addData(SCDATA3,syncProcPtr->currentModePtr->debugStatePtr,syncProcPtr->sampleCounter,RXSTRIPE);
#endif
      addToLog(QString("rxFunctions: currentMode pos:=%1, syncProcPtr->sampleCounter %2").arg(syncPosition-syncProcPtr->sampleCounter).arg(syncProcPtr->sampleCounter),LOGRXFUNC);
      //      addToLog(QString("after Current mode set: %1,syncProcPtr->sampleCounter: %2").arg(rxHoldingBuffer.getReadIndex()).arg(syncProcPtr->sampleCounter),LOGRXFUNC);
      while(syncProcPtr->sampleCounter<sampleCounterLatch)
        {
          demodSkip(RXSTRIPE);
          syncProcPtr->sampleCounter+=RXSTRIPE;
          //          addToLog(QString("loop readIndex: %1,syncProcPtr->sampleCounter: %2").arg(rxHoldingBuffer.getReadIndex()).arg(syncProcPtr->sampleCounter),LOGRXFUNC);
          processMode(0,false,syncProcPtr->sampleCounter);
          //      scopeViewerData->addData(SCDATA2,bufferVideoDemod.readPointer(),syncProcPtr->sampleCounter,RXSTRIPE);
#ifndef QT_NO_DEBUG
          scopeViewerData->addData(SCDATA3,syncProcPtr->currentModePtr->debugStatePtr,syncProcPtr->sampleCounter,RXSTRIPE);
#endif
        }
      addToLog(QString("end loop readIndex: %1,syncProcPtr->sampleCounter: %2").arg(bufferVideoDemod.getReadIndex()).arg(syncProcPtr->sampleCounter),LOGRXFUNC);
      syncProcPtr->currentModePtr->redrawFast(false);
      syncProcPtr->recalculateMatchArray();
      switchState(PROCESSING);
      advanceBuffers();
      break;
    case PROCESSING:
      if(syncProcPtr->retraceFlag)
        {
          // checked before the sync state: a retrace also puts the processor in RETRACEWAIT, which would end the picture
          // without the rewind, and the new picture would lose the retrace pulse where it starts
          addToLog(QString("retrace detected"),LOGRXFUNC);
          saveImage("retrace");
          rewindBuffers(8*RXSTRIPE);
          syncProcPtr->resetRetraceFlag();
          resetParams(false);
          break;
        }
      else if(syncState!=syncProcessor::INSYNC)
        {
          endCause="notinsync";
          switchState(END);
        }
      else
        {
          if(processMode(0,false,syncProcPtr->sampleCounter)!=modeBase::MBRUNNING)
            {
              endCause="imageend";
              switchState(END);
            }
        }

      if(syncProcPtr->hasNewClock())
        {
          syncProcPtr->currentModePtr->init(syncProcPtr->getNewClock());
          switchState(SLANTADJUST);
        }
#ifndef QT_NO_DEBUG
      scopeViewerData->addData(SCDATA3,syncProcPtr->currentModePtr->debugStatePtr,syncProcPtr->sampleCounter,RXSTRIPE);
#endif
      advanceBuffers();
      // (not in the stripe that got a new clock: the picture has been cleared and is decoded again from its start in SLANTADJUST, which
      // WAITFORSYNC would skip and leave the picture empty; the freeze is taken up when the picture has been decoded again)
      if(syncProcPtr->tempOutOfSync && SSTVState==PROCESSING)
        {
          bufferIdx=bufferVideoDemod.getReadIndex();
          switchState(WAITFORSYNC);
        }
      break;
    case WAITFORSYNC:
      {

        if(syncProcPtr->retraceFlag)
          {
            addToLog(QString("retrace detected"),LOGRXFUNC);
            saveImage("retrace");
            //          addToLog(QString("before rewind readIndex:=%1 sampleCounter:=%2").arg(bufferVideoDemod.getReadIndex()).arg(syncProcPtr->sampleCounter),LOGRXFUNC);
            rewindBuffers(8*RXSTRIPE);
            syncProcPtr->resetRetraceFlag();
            resetParams(false);
            //          addToLog(QString("after resetParms readIndex:=%1 sampleCounter:=%2").arg(bufferVideoDemod.getReadIndex()).arg(syncProcPtr->sampleCounter),LOGRXFUNC);
            break;
          }
        else if(!(syncState==syncProcessor::INSYNC))
          {
            endCause="notinsync";
            switchState(END);
          }

        else
          {
            currentIdx=bufferVideoDemod.getReadIndex();
            if(!syncProcPtr->tempOutOfSync)
              {
                demodSetReadIndex(bufferIdx);
                while(bufferVideoDemod.getReadIndex()!=currentIdx)
                  {
                    if(processMode(0,false,syncProcPtr->sampleCounter)==modeBase::MBENDOFIMAGE)
                      {
                        endCause="imageend";
                        switchState(END);
                      }
                    demodSkip(RXSTRIPE);
                  }
                if(processMode(0,false,syncProcPtr->sampleCounter)==modeBase::MBENDOFIMAGE)
                  {
                    endCause="imageend";
                    switchState(END);
                  }
                else
                  {
                    switchState(PROCESSING);
                  }
              }
          }
        advanceBuffers();
        break;
      }
    case RESTART:
      resetParams(true);
      break;
    case SYNCLOST:
      saveImage("synclost");
      {
        // a VIS code came after the last pulse of the picture: the next picture starts from it, and its audio is still here
        uint visCounter;
        if(syncProcPtr->takeSeenVis(visCounter) && syncProcPtr->sampleCounter>visCounter)
          {
            uint back=((syncProcPtr->sampleCounter-visCounter)/RXSTRIPE+4)*RXSTRIPE;
            addToLog(QString("restart from a VIS code, rewind %1").arg(back),LOGRXFUNC);
            rewindBuffers(back);
            syncProcPtr->resetRetraceFlag();
            resetParams(false);
            break;
          }
      }
      diff=(syncProcPtr->sampleCounter-syncProcPtr->lastValidSyncCounter)/RXSTRIPE;
      addToLog(QString("rewind after synclost %1").arg(diff),LOGRXFUNC);
      rewindBuffers(diff*RXSTRIPE);
      syncProcPtr->resetRetraceFlag();
      resetParams(true);
      break;
    case WAIT:
      break;
    case END:
      saveImage(endCause);
      resetParams(false); // will set state to HUNTING
      advanceBuffers();
      break;
    }
}

/**
 * An analog OFDM picture starts: the VIS code of the mode was heard. The receiver of the mode takes it from here: it is given the audio of the
 * last 3 seconds (the preamble, the leader and the code, which it reads itself), and in run() every stripe after that.
 */
void sstvRx::startOfdm(esstvMode mode)
{
  unsigned int n=3*SAMPLERATE;
  if(n>audioHist) n=audioHist;
  std::vector<float> history(n);
  bufferRawAudio.copyLast(history.data(),n);
  ofdm.start(mode,history.data(),n);
  lastUsedModeStr=getSSTVModeNameShort(mode);
  lastModeLongStr=getSSTVModeNameLong(mode);
  lastMicEText.clear();
  emit (resetCall());
  switchState(OFDMRX);
}

void sstvRx::endOfdm(const char *why)
{
  ofdm.finish(why);
  resetParams(false);                // back to hunting (the line machinery starts again from here)
}

void sstvRx::saveImage(const char *why)
{
  bool done=false;
  addToLog("saveImage",LOGRXFUNC);
  endImageSSTVRXEvent *endce;
  bool incomplete=syncProcPtr->currentModePtr->receivedLines()<(syncProcPtr->currentModePtr->imageLines()*minCompletion)/100;
  if(rxTraceOn())
    {
      rxTrace("SAVE",QString("t=%1\tmode=%2\tresult=%3\tcause=%4\tlines=%5\timage_lines=%6\tpercent=%7\tmin_complete=%8\t%9")
              .arg(((double)syncProcPtr->sampleCounter-rxTraceLatency())/SAMPLERATE,0,'f',2).arg(getSSTVModeNameShort(syncProcPtr->getMode())).arg(incomplete?"discarded":"saved").arg(why)
              .arg(syncProcPtr->currentModePtr->receivedLines()).arg(syncProcPtr->currentModePtr->imageLines())
              .arg(100.*syncProcPtr->currentModePtr->receivedLines()/syncProcPtr->currentModePtr->imageLines(),0,'f',1).arg(minCompletion).arg(syncProcPtr->traceSummary()));
    }
  if(incomplete)
    {
      endce = new endImageSSTVRXEvent(NOTVALID); //indicate there  is no valid image
    }
  else
    {
//      endce = new endImageSSTVRXEvent(getSSTVModeNameShort(syncProcPtr->getMode()));
      endce = new endImageSSTVRXEvent(syncProcPtr->getMode());
    }
  endce->waitFor(&done);
  QApplication::postEvent(dispatcherPtr, endce);
  while(!done) { usleep(100);}
}


void sstvRx::switchState(eSSTVState  newState)
{
  addToLog(QString("%1 to %2").arg(stateStr[SSTVState]).arg(stateStr[newState]),LOGRXFUNC);
  SSTVState=newState;
}

void sstvRx::finishInput()
{
  if(blankerPtr)
    {
      // the noise blanker still holds the last stripe of the input: let it through
      DSPFLOAT z[RXSTRIPE],v[RXSTRIPE];
      memset(z,0,sizeof(z)); memset(v,0,sizeof(v));
      run(z,v);
    }
  if(ofdm.active()) {endOfdm("stop"); return;}
  if(syncProcPtr && isReceivingImage()) saveImage("stop");
}

void sstvRx::eraseImage()
{
  switchState(RESTART);
  while(SSTVState!=HUNTING)
    {
      QApplication::processEvents();
    }
}


#ifndef QT_NO_DEBUG
unsigned int sstvRx::setOffset(unsigned int offset,bool ask)
{
  unsigned int xOffset=0;
  if(ask)
    {
      scopeOffset so;
      so.setOffset(offset);
      if(so.exec()==QDialog::Accepted)
        {
          xOffset=so.getOffset()*1000;
        }
    }
  else
    {
      xOffset=offset*1000;
    }
  syncNarrowProc.clear();
  syncWideProc.clear();
  scopeViewerData->clear();
  syncNarrowProc.setOffset(xOffset);
  syncWideProc.setOffset(xOffset);
  scopeViewerData->setOffset(xOffset);


  return xOffset/1000;
}
#endif

