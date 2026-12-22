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
  constexpr int kW=320,kH=240;             //!< the picture
  constexpr int kCW=kW/2,kCH=kH/2;         //!< chroma planes (4:2:0)
  constexpr int kYCoefs=kW*kH;
  constexpr int kCCoefs=kCW*kCH;
  constexpr int kNumCoef=kYCoefs+2*kCCoefs;      //!< 115200 DCT coefficients, 8x8 blocks, plane by plane
  constexpr int kNumClasses=192;                 //!< 3 planes x 64 frequencies: what the power profile is made of
  constexpr int kTrainSymbols=2;
  constexpr int kBackoff=12;                     //!< the FFT window starts this many samples before the useful part (inside the prefix)

  /** The class (plane*64 + 8x8 frequency) of coefficient i. The coefficients of a block are 64 consecutive numbers. */
  inline int coefClass(int i)
  {
    const int plane=(i<kYCoefs)?0:((i<kYCoefs+kCCoefs)?1:2);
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
    int dataCarriers() const {return nc-nc/8;}      //!< a pilot on every 8th carrier, the comb moves by 4 every symbol
    int slots() const {return 2*dataCarriers();}    //!< real values per symbol (I and Q of every data carrier)
    double snrC() const;                            //!< SNR per carrier the allocation is made for
    double unit() const;                            //!< amplitude of one unit of noise deviation in the carrier scale
  };
  const Config &ssbConfig();      //!< 300-2675 Hz, for SSB radios
  const Config &fmConfig();       //!< 300-2875 Hz, for the audio of an FM radio
  const Config *configForVis(uint32_t code);
  /** For experiments only: changes the design SNR of both modes in this process (transmitter and receiver must agree). */
  void debugSetDesignSnr(double db);
  void debugSetEps(double e);
  void debugSetSmooth(double kappa,int iters);   //!< experiments: the smooth decoder (iters 0: plain Wiener)

  /**
   * Which coefficient goes into which slot of which symbol, and how much power it gets.
   *
   * Every symbol has the same energy and `slots()` places. A coefficient that has the power p so far has the error
   * lambda/(1+p) (lambda: its variance in the profile); the energy of a symbol is given to the coefficients where it lowers the
   * error most (water filling over the 'slots()' coefficients with the largest gain per unit of energy). Both ends compute this
   * from the profile alone, so the result has to be identical on every machine: only + - * / and sqrt are used on doubles
   * (compile this file with -ffp-contract=off) and ties are broken by index. tests/analogofdm checks a checksum.
   */
  class Scheduler
  {
  public:
    explicit Scheduler(const Config &cfg,const float *profile=nullptr);
    /** The next symbol: idx[s] is a coefficient (increasing order) or -1, inc[s] its extra power in noise variances. */
    void next(int *idx,double *inc);
    int slots() const {return slots_;}
    double lambda(int coef) const {return lam_[coefClass(coef)];}
    int symbolsDone() const {return done_;}
  private:
    int slots_;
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
  /** Training symbols and `nsym` data symbols of the picture (320x240 RGB, 3 bytes per pixel), 12 kHz, peak 1. */
  std::vector<float> makeBody(const Config &cfg,const uint8_t *rgb,int nsym);
  /** 12 kHz -> 48 kHz (the rate of the sound card) */
  std::vector<float> upsample4(const std::vector<float> &x);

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

  class Receiver
  {
  public:
    Receiver();
    ~Receiver();
    /** Finds the leader, reads the VIS code, locks to the training symbols. `audio` is 12 kHz. */
    bool acquire(const std::vector<float> &audio);
    const AcqInfo &info() const {return info_;}
    /** Decodes data symbols up to (not including) n; can be called again with a larger n. */
    void decodeSymbols(int n);
    int symbolsDecoded() const {return decoded_;}
    /** What the receiver knows of every coefficient: the combined observation (chm) and its variance (vm, -1: none received), the
     *  prior variance used (lamr) and the Wiener estimate (chat). For experiments with other decoders. */
    void estimates(std::vector<double> &chm,std::vector<double> &vm,std::vector<double> &lamr,std::vector<double> &chat) const;
    /** The picture as far as it is received (320x240 RGB). `smooth`: the smoothest picture that agrees with every coefficient within its
     *  uncertainty (no squares in flat areas); false: the plain Wiener estimate. */
    void image(uint8_t *rgb,bool smooth=true) const;
    /** samples the receive window has been moved by to follow the sound card clock difference */
    int windowSlip() const;
  private:
    struct Impl;
    Impl *d_;
    AcqInfo info_;
    int decoded_=0;
  };

  /** Checksum of the first `symbols` symbols of the schedule of a mode: the same on every platform. */
  uint32_t scheduleChecksum(const Config &cfg,int symbols);
}
