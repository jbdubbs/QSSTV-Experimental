#ifndef SSTVRX_H
#define SSTVRX_H

#include <QObject>
#include <vector>
#include "appdefs.h"
#include "buffermanag.h"
#include "syncprocessor.h"



extern int minCompletion;

#define ALTMARGIN (12*RXSTRIPE)   // samples (1 s) before the start of an adaptive picture that its wider tracks are filled in from (issue #224)
#define VIDEOTRACKS 4      // video filters of different width (1, 1.3, 1.7 and 2.2 times the picture filter), see sstvRx



#include "modes/modebase.h"

class syncFilter;
class videoFilter;
class rectConvolution;
class integrator;

class sstvRx : public QObject
{

  Q_OBJECT
public:
  enum eSSTVState {HUNTING,PROCESSING,WAITFORSYNC,SLANTADJUST,RESTART,SYNCLOST,WAIT,END};
  explicit sstvRx(QObject *parent = 0);
  ~sstvRx();
  void init();
  void setFilters();
  //! end of a decoded file: save the picture that is still being received (if it is complete enough)
  void finishInput();
  void run(DSPFLOAT *dataPtr, DSPFLOAT *volumePtr);
  void eraseImage();
  syncProcessor syncNarrowProc;
  syncProcessor   syncWideProc;
  bool isBusy()
  {
    return((SSTVState!=HUNTING) && (SSTVState!=END));
  }
  // True while a picture is being received (its mode's canvas exists and it is painting it).
  bool isReceivingImage() const { return SSTVState==PROCESSING || SSTVState==WAITFORSYNC || SSTVState==SLANTADJUST; }
#ifndef QT_NO_DEBUG
  unsigned int setOffset(unsigned int offset,bool ask);
#endif

signals:
  void resetCall();
private:
  //  void getData();
  void process();
  void switchState(eSSTVState  newState);
  void resetParams(bool bufferReset);
  void saveImage(const char *why);
  void advanceBuffers();
  void rewindBuffers(uint rlen);
  quint16 *modeDemodPtr();
  void updateVideoTrack();
  modeBase::eModeBase processMode(unsigned int syncPos,bool goToSync,unsigned int rxPos);
  static bool adaptiveFilterMode(esstvMode m);
  static int pictureFilterTrack();
  bool wideTracksWanted(esstvMode m) const;
  void demodSkip(unsigned int n);
  void demodRewind(unsigned int n);
  void demodSetReadIndex(unsigned int idx);
  void ensureAlt(unsigned int needBack);
  void altOff();


  //  DSPFLOAT rxHoldingBuffer[RXSTRIPE];
  buffer<quint16,22> bufferVideoDemod;  // 2^22= 4194304, divided by samplingrate 12000 gives 349 seconds buffering
  // The same narrow filter's output with the phase steps averaged over avgWindow samples (filter::avgWindow, issue #218): 1 to 1.3 dB cleaner on
  // noisy pictures. Pictures of the modes that are not adaptiveFilterMode() are read from it; sync detection, the noise measurement and the
  // adaptive modes keep the first track. It shares the read and write indices of bufferVideoDemod. avgWindow 1 (QSSTV_AVGPHASE=1): not used.
  buffer<quint16,22> bufferVideoDemodAvg;
  int avgWindow;
  // The confidence of every demodulated sample, 0..255 (videoFilter::demodConfPtr; 0 where the noise blanker made the audio up), same indices
  // as bufferVideoDemod; the mode keeps it per pixel for the confidence map of the picture (issue #218)
  buffer<quint16,22> bufferConfidence;
  std::vector<char> bridgedTail;     // the noise blanker's marks of the last stripe that the video filter's delay has not reached yet
  class cnrMeter *cnrPtr=nullptr;    // the carrier-to-noise ratio of each demodulated sample (dsp/cnrmeter.h)
  //  buffer<quint16,22> bufferSyncDemod;  // 2^22= 4194304, divided by samplingrate 12000 gives 349 seconds buffering
  buffer<DSPFLOAT,22> bufferSync1200Vol;  // 2^22= 4194304, divided by samplingrate 12000 gives 349 seconds buffering
  buffer<DSPFLOAT,22> bufferSync1900Vol;  // 2^22= 4194304, divided by samplingrate 12000 gives 349 seconds buffering
  buffer<DSPFLOAT,22> bufferInputVol;  // 2^22= 4194304, divided by samplingrate 12000 gives 349 seconds buffering
  buffer<float,22> bufferInputAudio;   // the audio as received, for the VIS tone detector
//  buffer<unsigned int,22> bufferInputVol;  // 2^22= 4194304, divided by samplingrate 12000 gives 349 seconds buffering
  //  buffer<quint16,22> bufferInputVolume;

  syncFilter *syncFilterPtr;
  videoFilter *videoFilterPtr;
  // The picture filter of the first track (bufferVideoDemod) is narrow, for noise; the same demodulator with wider filters (VIDEOTRACKS-1 more
  // tracks) has sharper edges and more noise. A picture of a mode that adaptiveFilterMode() says is limited by the filter is read from the
  // track that fits the noise measured on its sync pulses (updateVideoTrack). Sync detection always uses the first track.
  videoFilter *videoFilterAltPtr[VIDEOTRACKS-1];
  buffer<quint16,22> *bufferVideoDemodAlt[VIDEOTRACKS-1];
  // The wider tracks cost as much as the first, so they run only while a picture of an adaptive mode (or any mode, with the Picture filter setting on Sharp or Sharpest, #235) is being received (altWanted, set when
  // the mode is known): their buffers are then filled from the audio history (bufferInputAudio), back to where the picture may be read from
  // again (altValidBack samples before the write index are valid), and from there on live (altLive). Otherwise only their write index follows
  // the first track's, so that all the tracks share their read and write indices (issue #224).
  bool altWanted;
  bool altLive;
  unsigned int altValidBack;
  unsigned int audioHist;            // the samples of audio in the buffers since they were last reset
  videoFilter *videoFilterBackfill[VIDEOTRACKS-1];   // for filling a track backwards while its live filter goes on
  int videoTrack;                    // the track the picture is read from now
  int forcedTrack;                   // >=0: always this track (tests), -1: adaptive, -2: the first track only (no wider filters are run)
  unsigned int noiseLinesSeen;
  std::vector<double> noiseVariances;  // the variances (Hz squared) of the last sync pulses, the median of them is the noise
  eSSTVState SSTVState;
  unsigned int bufferCounter;
  QString lastUsedModeStr;
  QString lastModeLongStr;
  unsigned int bufferIdx;
  unsigned int currentIdx;
  bool usingWide;
  syncProcessor *syncProcPtr;
  DSPFLOAT agcVolume;
  //! the noise blanker in front of everything (dsp/noiseblanker.h); null when QSSTV_NOISE_BLANKER=0. It delays the audio by one stripe,
  //! so the input volume of a stripe is held back by one stripe too (volHeld)
  class noiseBlanker *blankerPtr=nullptr;
  DSPFLOAT volHeld[RXSTRIPE];
  const char *endCause;   // why the picture ended, for the receiver trace (rxtrace.h)
};

#endif // SSTVRX_H
