#ifndef SSTVRX_H
#define SSTVRX_H

#include <QObject>
#include <vector>
#include "appdefs.h"
#include "buffermanag.h"
#include "syncprocessor.h"
#include "ofdmrx.h"



extern int minCompletion;

#define ALTMARGIN (12*RXSTRIPE)   // samples (1 s) before the start of a picture that its wider tracks are filled in from (issue #224)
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
  enum eSSTVState {HUNTING,PROCESSING,WAITFORSYNC,SLANTADJUST,RESTART,SYNCLOST,WAIT,OFDMRX,END};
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
  bool isReceivingImage() const { return SSTVState==PROCESSING || SSTVState==WAITFORSYNC || SSTVState==SLANTADJUST || (SSTVState==OFDMRX && ofdm.receiving()); }
#ifndef QT_NO_DEBUG
  unsigned int setOffset(unsigned int offset,bool ask);
#endif

signals:
  void resetCall();
  void micECallReceived(QString call);   //!< a Mic-E burst was heard: the call sign without the SSID
private slots:
  void slotMicE(QString call,QString text,QByteArray record,QByteArray frame);
private:
  //  void getData();
  void process();
  void switchState(eSSTVState  newState);
  void resetParams(bool bufferReset);
  void saveImage(const char *why);
  void startOfdm(esstvMode mode);   //!< an analog OFDM picture (JB31) starts: the receiver gets the audio of the last seconds, then every stripe
  void endOfdm(const char *why);
  void advanceBuffers();
  void rewindBuffers(uint rlen);
  quint16 *modeDemodPtr();
  void updateVideoTrack();
  modeBase::eModeBase processMode(unsigned int syncPos,bool goToSync,unsigned int rxPos);
  static int pictureFilterTrack();
  unsigned int altMaskFor() const;
  int activeTrack() const;
  void demodSkip(unsigned int n);
  void demodRewind(unsigned int n);
  void demodSetReadIndex(unsigned int idx);
  void ensureAlt(unsigned int needBack);
  void altOff();


  //  DSPFLOAT rxHoldingBuffer[RXSTRIPE];
  buffer<quint16,22> bufferVideoDemod;  // 2^22= 4194304, divided by samplingrate 12000 gives 349 seconds buffering
  // The same narrow filter's output with the phase steps averaged over avgWindow samples (filter::avgWindow, issue #218): 1 to 1.3 dB cleaner on
  // noisy pictures. Pictures read through the standard filter (Picture filter setting Standard) are read from it; sync detection always uses the
  // first track. It shares the read and write indices of bufferVideoDemod. avgWindow 1 (QSSTV_AVGPHASE=1): not used.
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
  buffer<float,17> bufferRawAudio;     // the audio before the noise blanker (11 s), for an analog OFDM picture: the blanker takes a fade for a burst of static (1.3 dB)
//  buffer<unsigned int,22> bufferInputVol;  // 2^22= 4194304, divided by samplingrate 12000 gives 349 seconds buffering
  //  buffer<quint16,22> bufferInputVolume;

  syncFilter *syncFilterPtr;
  videoFilter *videoFilterPtr;
  // The picture filter of the first track (bufferVideoDemod) is narrow, for noise; the same demodulator with wider filters (VIDEOTRACKS-1 more
  // tracks) has sharper edges and more noise. A picture is read from the track the Picture filter setting names (updateVideoTrack), for every mode.
  // Sync detection always uses the first track.
  videoFilter *videoFilterAltPtr[VIDEOTRACKS-1];
  buffer<quint16,22> *bufferVideoDemodAlt[VIDEOTRACKS-1];
  // The wider tracks cost as much as the first, so only the one the Picture filter setting names (altMask) runs, and only while a picture is received with the setting on Sharp or Sharpest (#235) (altWanted, set when
  // the mode is known): their buffers are then filled from the audio history (bufferInputAudio), back to where the picture may be read from
  // again (altValidBack samples before the write index are valid), and from there on live (altLive). Otherwise only their write index follows
  // the first track's, so that all the tracks share their read and write indices (issue #224).
  bool altWanted;
  unsigned int altMask;       //!< the wider tracks that run (bit k: track k+1), see altMaskFor()
  bool altLive;
  unsigned int altValidBack;
  unsigned int audioHist;            // the samples of audio in the buffers since they were last reset
  videoFilter *videoFilterBackfill[VIDEOTRACKS-1];   // for filling a track backwards while its live filter goes on
  int videoTrack;                    // the track the picture is read from now
  int forcedTrack;                   // >=0: always this track (tests), -1: the Picture filter setting, -2: the first track only (no wider filters are run)
  eSSTVState SSTVState;
  ofdmRx ofdm;                       //!< the analog OFDM picture that is being received (SSTVState OFDMRX)
  unsigned int bufferCounter;
  QString lastUsedModeStr;
  QString lastModeLongStr;
  QString lastMicEText;     //!< the Mic-E burst heard since the last picture started (#84), shown with the status while no picture is received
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
