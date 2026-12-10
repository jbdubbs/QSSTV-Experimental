#ifndef AFSKRX_H
#define AFSKRX_H

#include <QByteArray>
#include <functional>
#include <vector>

/*!
  The two AFSK modes of an APRS packet: 1200 baud (Bell 202, 1200 Hz mark / 2200 Hz space, VHF and UHF FM) and 300 baud (1600 Hz
  mark / 1800 Hz space, HF single sideband).
*/
struct afskMode
{
  int baud;
  double markHz;
  double spaceHz;
};
//! \a baud is 1200 or 300; anything else is 1200
afskMode afskModeFor(int baud);
//! Flags before the packet for about 300 ms of transmitter delay at the baud rate
int afskPreambleFlags(int baud);

/*!
  A receiver for an AFSK packet burst such as the one that can follow an SSTV picture. It was measured against Dire Wolf (tests/mice/compare)
  and is built to be as sensitive and as tolerant as that, with these parts:

  - Tone detectors: the audio is mixed with the mark and with the space tone, and the two results are low-passed by a root raised cosine
    filter 2.8 bits long (a plain one-bit window, the first try, let 9 % of the energy of one tone into the detector of the other and was
    2 to 3 dB less sensitive). The energy of each is the output. The 300 baud mode has only 200 Hz between its tones and an SSB link is
    tuned only to some tens of Hz, so it runs three banks of detectors, 80 Hz apart.
  - Levels: a weak tone is lost between the leakage of the strong one and the noise, as after the de-emphasis of an FM radio, so the
    energy of each tone is measured where it is known (at the middle of the bits the receiver is sure of) and used as the threshold.
  - Decisions: mark or space by the ratio of the two energies against several thresholds (even, as the measured levels say, and 6 and
    12 dB either way), and by one detector alone against a fraction of its level (when the other tone is hardly there).
  - Bit clocks: a phase that wraps once per bit and is pulled towards the transitions of the tones, stiffer once transitions arrive where
    they are expected. Some take the transitions from the measured levels, some from the threshold they decide with.
  - HDLC (flags, bit stuffing, abort) and the CRC-16 behind every decision threshold on every clock; a frame that several of them
    find is passed on once.
  Every frame with a good checksum is passed on, without flags and without the checksum.
*/
class afskRx
{
public:
  explicit afskRx(double sampleRate=12000.0,int baud=1200);
  void reset();
  //! audio in any scale; the frames found are given to the callback while this runs
  void process(const float *audio,int count);
  void setFrameCallback(const std::function<void(const QByteArray &)> &cb) {onFrame=cb;}
  unsigned long long framesBad() const {return badFrames;}
  int baud() const {return mode.baud;}
  //! how many frames each decision found (a frame several of them find counts for each): for judging which of them earn their keep
  std::vector<unsigned long long> slicerHits() const {std::vector<unsigned long long> h; for(const slicer &s:slicers) h.push_back(s.hits); return h;}

private:
  //! the energy of the tones as the detectors see it, and what is known about the levels they have
  struct bank
  {
    double rotMarkI,rotMarkQ,rotSpaceI,rotSpaceQ;   //!< the local oscillators turn by this much every sample
    double markI,markQ,spaceI,spaceQ;               //!< and are here
    std::vector<double> mI,mQ,sI,sQ;   //!< the last products of the audio and the local oscillators, every one twice (so that the filter reads them in one piece)
    double rm,rs;               //!< energy of the mark and of the space detector (after the low-pass)
    double levelMark,levelSpace;//!< what a whole bit of each tone gives, learned (0: not yet)
    void init(double fs,int taps,double mark,double space);
    void clear();
  };
  //! How a slicer or a clock decides mark or space
  struct decision
  {
    enum kind {RATIO,        //!< mark energy at least \a value times the space energy
               TILT,         //!< the same, with the ratio of the learned levels
               MARKONLY,     //!< mark energy at least \a value times the learned mark level
               SPACEONLY};   //!< space energy below \a value times the learned space level
    kind type;
    double value;
    bool mark(const bank &b) const;
  };
  /*!
    A bit clock: a signed 32 bit phase that wraps once per bit; the bits are sampled when it wraps. A transition of the tones is the
    edge of a bit (seen half a bit late, because the detectors integrate over a bit): the phase is pulled towards the middle of its
    range, so that the wrap, and the sample, fall half a bit after the transition. How far depends on whether the clock is locked:
    transitions that arrive where they are expected make it stiffer.
  */
  struct clock
  {
    int bank;
    bool adaptive;              //!< stiffer while locked (otherwise always the loose inertia)
    decision timing;            //!< what the transitions are taken from
    bool learns;                //!< the levels of the tones are measured at the sample instants of this clock
    std::vector<int> slicers;   //!< the decisions that are sampled on this clock
    int pll;
    bool lastSign;
    int score;                  //!< up for a transition where it was expected, down for one that was not
  };
  //! One decision threshold on a clock, with the HDLC decoder behind it
  struct slicer
  {
    decision how;
    bool lastTone;              //!< tone of the previous bit, for NRZI
    unsigned int shift;         //!< last 8 line bits (after NRZI), newest in the top
    int ones;                   //!< consecutive 1 bits
    bool inFrame;
    QByteArray frame;
    int curByte,curBits;
    unsigned long long hits=0;
  };
  void addClock(int bank,bool adaptive,decision timing,bool learns,const std::vector<decision> &slicerDecisions);
  void rawBit(slicer &s,bool value);
  void frameEnd(slicer &s);
  void deliver(const QByteArray &body);

  std::function<void(const QByteArray &)> onFrame;
  afskMode mode;
  double fs;
  int win;                    //!< samples of one bit
  double levelAlpha;          //!< how fast the learned levels follow (per bit)
  unsigned int pllStep;       //!< per detector output
  int pos;
  int decimate;               //!< the detectors and the clocks run on every this many samples (10 or more samples per bit are enough)
  int decCount;
  int renorm;
  std::vector<double> lowpass;   //!< root raised cosine, taps of the detector low-pass
  std::vector<bank> banks;
  std::vector<clock> clocks;
  std::vector<slicer> slicers;
  QByteArray lastFrame;       //!< the last frame passed on, and when (in samples), so that a second slicer finding it is not heard twice
  unsigned long long lastFrameAt;
  unsigned long long samples;
  unsigned long long badFrames;
};

#endif // AFSKRX_H
