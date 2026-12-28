// Analog OFDM picture modes (prototype).
//
// A picture is sent as the values of the coefficients of a lapped transform (MLT: overlapping blocks, so noise leaves no block edges), not as bits: each value is the amplitude of one half (I or Q) of an
// OFDM carrier, so the received picture gets better or worse smoothly with the signal-to-noise ratio of the channel. There is no
// digital header: the mode is named by a VIS code (an ordinary SSTV leader and VIS, extended 16 bit form), and everything the
// receiver has to know (which coefficient is in which slot and how strong it is) follows from the mode and a fixed power profile.
//
// The transmission is progressive. The energy of every OFDM symbol is spent where it lowers the error of the picture most, so
// the first seconds carry the coarse picture, and the important coefficients are sent again later (the receiver adds the
// copies). Any prefix of a transmission is as good as a transmission made for that length.
//
// Layout in time:  preamble (tones) | VIS (leader + extended code) | 2 training symbols | data symbols ...
//
// Everything here is plain C++17 (no Qt) and needs FFTW3 (double). See README.md.
#pragma once
#include <complex>
#include <cstdint>
#include <vector>

namespace aofdm
{
  constexpr int kFs=12000;                 //!< sample rate of the modem (the rate of the application's receive path)
  constexpr int kNfft=480;                 //!< useful part of a symbol: 40 ms, carrier spacing 25 Hz
  constexpr int kCp=60;                    //!< cyclic prefix, 5 ms
  constexpr int kSymLen=kNfft+kCp;         //!< 45 ms
  constexpr int kNumClasses=192;                 //!< 3 planes x 64 frequencies: what the power profile is made of
  constexpr int kTrainSymbols=2;
  constexpr int kBackoff=12;                     //!< the FFT window starts this many samples before the useful part (inside the prefix)

  /** The class (plane*64 + 8x8 frequency) of coefficient i of a picture of w x h (4:2:0, the coefficients plane by plane, block by block;
   *  the coefficients of a block are 64 consecutive numbers). */
  inline int coefClassOf(int w,int h,int i)
  {
    const int yc=w*h,cc=(w/2)*(h/2);
    const int plane=(i<yc)?0:((i<yc+cc)?1:2);
    return plane*64+(i&63);
  }

  struct Config
  {
    const char *name;
    int nc;               //!< carriers (a multiple of 8); the first one is at bin0*25 Hz
    int bin0;
    double designSnrDb;   //!< channel the power allocation is made for (dB, peak power over noise in 2.4 kHz)
    double clipDb;        //!< envelope clip of the transmit signal over its RMS value
    uint32_t visCode;     //!< extended VIS code, low byte 0x23 (see sstvTx::sendVIS)
    double pilotAmp;      //!< amplitude of the pilots relative to the data carriers (rms 1)
    int w;                //!< the picture: w x h pixels (multiples of 16), 4:2:0, transformed in blocks of 8x8
    int h;
    const float *profile; //!< the power profile of the pictures of this size: what the allocation is made from (aofdm_profile.h)
    int numCoef() const {return w*h+2*(w/2)*(h/2);}  //!< coefficients of a picture, plane by plane
    int coefClass(int i) const {return coefClassOf(w,h,i);}
    int dataCarriers() const {return nc-nc/8;}      //!< a pilot on every 8th carrier, the comb moves by 4 every symbol
    int numSlots() const {return 2*dataCarriers();}    //!< real values per symbol (I and Q of every data carrier)
    double snrC() const;                            //!< SNR per carrier the allocation is made for
    double unit() const;                            //!< amplitude of one unit of noise deviation in the carrier scale
  };
  const Config &jb31Config();     //!< 320x240, 300-2675 Hz: for SSB radios and for the audio of FM radios
  const Config &jb124Config();    //!< 640x496 (the picture of PD120), the same carriers: a transmission four times as long for as good a picture
  const Config *configForVis(uint32_t code);
  /** For experiments only: changes the design SNR of both modes in this process (transmitter and receiver must agree). */
  void debugSetDesignSnr(double db);
  void debugSetEps(double e);
  void debugSetSmooth(double kappa,int iters);   //!< experiments: the smooth decoder (iters 0: plain Wiener)

  /**
   * Which coefficient goes into which slot of which symbol, and how much power it gets.
   *
   * Every symbol has the same energy and `numSlots()` places. A coefficient that has the power p so far has the error
   * lambda/(1+p) (lambda: its variance in the profile); the energy of a symbol is given to the coefficients where it lowers the
   * error most (water filling over the 'numSlots()' coefficients with the largest gain per unit of energy). Both ends compute this
   * from the profile alone, so the result has to be identical on every machine: only + - * / and sqrt are used on doubles
   * (compile this file with -ffp-contract=off) and ties are broken by index. tests/analogofdm checks a checksum.
   */
  class Scheduler
  {
  public:
    explicit Scheduler(const Config &cfg,const float *profile=nullptr);    //!< (the profile of the mode, unless another one is given)
    /** The next symbol: idx[s] is a coefficient (increasing order) or -1, inc[s] its extra power in noise variances. */
    void next(int *idx,double *inc);
    int numSlots() const {return slots_;}
    double lambda(int coef) const {return lam_[coefClassOf(w_,h_,coef)];}
    double classLambda(int c) const {return lam_[c];}
    int symbolsDone() const {return done_;}
  private:
    int slots_;
    int w_,h_;
    double es_;
    int done_;
    std::vector<double> lam_;      // 192 class variances
    std::vector<double> q_;        // power each coefficient has so far (noise variances)
    std::vector<double> m_;        // gain of the next unit of energy
    std::vector<double> tie_;
    std::vector<int> order_;
  };

  // ------------------------------------------------------------------------------------------------ transmit
  /** Preamble tones and the VIS code, 12 kHz, peak 1 (what sstvTx::sendPreamble() and sendVIS() send). */
  std::vector<float> makeVisHeader(const Config &cfg);
  /** Training symbols and `nsym` data symbols of the picture (cfg.w x cfg.h RGB, 3 bytes per pixel), 12 kHz, peak 1. */
  std::vector<float> makeBody(const Config &cfg,const uint8_t *rgb,int nsym);
  /** 12 kHz -> 48 kHz (the rate of the sound card) */
  std::vector<float> upsample4(const std::vector<float> &x);

  // ------------------------------------------------------------------------------------------------ preview
  /**
   * What a receiver would make of a transmission of this picture: the real transmitter and the real receiver, at 12 kHz, with white noise
   * between them (no sound card, no radio: the picture of the Transmit tab shows it before anything is sent). Takes about 0.2 s for every
   * second of picture and 0.3 s for the final picture, and agrees with the whole audio chain of the program to about 0.3 dB (tests/analogofdm).
   *
   * `snrDb` is the signal to noise ratio in 2.7 kHz, against a full scale tone (as tests/jb60_loopback counts it). `rgb` and `out` are cfg.w x cfg.h.
   * The noise is the same for the same arguments, so a preview does not flicker. `psnr` (all three colors, against `rgb`) may be null.
   * `cancel` is looked at between pieces of the work; true is returned when the picture is made.
   */
  bool simulateReception(const Config &cfg,const uint8_t *rgb,int nsym,double snrDb,uint8_t *out,double *psnr=nullptr,const volatile bool *cancel=nullptr,bool smooth=true);

  // ------------------------------------------------------------------------------------------------ receive
  struct AcqInfo
  {
    bool ok=false;
    const char *failure="";
    uint32_t visCode=0;
    const Config *cfg=nullptr;
    double leaderHz=0;          //!< measured frequency of the 1900 Hz leader
    double freqOffsetHz=0;      //!< what the whole signal is shifted by (leader, then refined with the training symbols)
    double visEndSec=0;         //!< end of the stop bit, as found
    double trainStartSec=0;     //!< start of the first training symbol, as found
    double snrDb=0;             //!< carrier power over noise power per carrier, from the two training symbols
    int symbolsAvailable=0;
  };

  /** What the receiver knows of the coefficients so far; a copy, so that the picture can be made on another thread while the
   *  receiver goes on. */
  struct Snapshot
  {
    bool ok=false;
    int w=0,h=0;                    //!< the picture
    std::vector<double> num,prec;   //!< combined observation (numerator) and its precision (0: nothing received)
    std::vector<double> lam;        //!< the 192 class variances of the profile
    int symbols=0;                  //!< data symbols behind it
  };
  /** The combined observation (chm) and its variance (vm, -1: none received) of every coefficient, the prior variance used (lamr) and the
   *  Wiener estimate (chat). */
  void estimates(const Snapshot &s,std::vector<double> &chm,std::vector<double> &vm,std::vector<double> &lamr,std::vector<double> &chat);
  /** The picture (w x h RGB) as far as it is received. `smooth`: the smoothest picture that agrees with every coefficient within its
   *  uncertainty (no squares in flat areas; takes about a second on a desktop, `tvIters` iterations: -1 the default of 120, fewer for a
   *  quick look); false: the plain Wiener estimate (a few ms). Thread safe: it only reads the snapshot. */
  void renderImage(const Snapshot &s,uint8_t *rgb,bool smooth=true,int tvIters=-1);       //!< (s.w x s.h RGB)

  /**
   * The receiver, for audio that arrives in pieces (or all at once).
   *
   *   feed() 12 kHz audio, as many samples as there are       (the audio has to start before the leader: a program that sees the
   *   decode()                                                 VIS code first feeds what it has kept of the last seconds)
   *   ... snapshot() and renderImage() whenever a picture is wanted
   *   finish() when the audio is over (decodes the last symbols)
   *
   * It finds the leader, the VIS code and the training symbols itself (and goes on looking behind a code that is not one of the analog
   * OFDM modes); once locked it follows the carrier frequency, the window and the channel. The result does not depend on how the audio
   * is cut into pieces. During the search it keeps everything it is given, so a program that listens all day feeds it only when it
   * has heard a VIS code. One receiver per transmission: reset() for the next one.
   */
  class Receiver
  {
  public:
    enum State {Searching,Receiving,Finished,Failed};
    Receiver();
    ~Receiver();
    void reset();
    void feed(const float *x,int n);
    void finish();
    State state() const;
    /** Decodes data symbols (up to `limit`, at most as many as the audio that has arrived allows; a symbol is decoded when the next one
     *  has arrived, the channel estimate needs both neighbors). Returns the number decoded so far. The carrier values (and with them
     *  carrierLost()) are followed `lookahead` symbols beyond `limit`: a program that holds the newest symbols back (they are the noise
     *  after a signal that has gone) still sees at once that the signal has gone. */
    int decode(int limit=0x7fffffff,int lookahead=1);
    int symbolsDecoded() const {return decoded_;}
    /** symbols left out because the timing of the sound made a step there (a sound card that drops or repeats a millisecond): the symbol that holds the step
     *  is wrong on every carrier. Every coefficient is sent more than once, and a wrong value is worse than none. */
    int symbolsErased() const {return erased_;}
    /** jumps in time that were found and followed: audio dropped or repeated on the way (2 ms to 250 ms) */
    int jumpsFound() const;
    /** data symbols that have arrived so far (decoded or not) */
    int symbolsArrived() const;
    const AcqInfo &info() const {return info_;}
    /** no signal for the last 1.35 s (the pilots are down in the noise, or 20 dB under what the training symbols had): the transmission is over,
     *  or it is lost */
    bool carrierLost() const;
    /** the number of data symbols up to the last one that had its pilots (among those whose carrier values have been followed: see
     *  decode()'s lookahead); what comes after is noise, or digital silence */
    int signalSymbols() const;
    Snapshot snapshot() const;
    /** samples the receive window has been moved by to follow the sound card clock difference */
    int windowSlip() const;

    // for a whole recording and for experiments
    /** reset(), feed() and finish() of a whole recording of 12 kHz audio. */
    bool acquire(const std::vector<float> &audio);
    void decodeSymbols(int n);
    void estimates(std::vector<double> &chm,std::vector<double> &vm,std::vector<double> &lamr,std::vector<double> &chat) const;
    void image(uint8_t *rgb,bool smooth=true) const;
  private:
    void search();
    struct Impl;
    Impl *d_;
    AcqInfo info_;
    int decoded_=0;
    int erased_=0;
  };

  /** Checksum of the first `symbols` symbols of the schedule of a mode: the same on every platform. */
  uint32_t scheduleChecksum(const Config &cfg,int symbols);
}
