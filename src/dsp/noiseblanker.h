#ifndef NOISEBLANKER_H
#define NOISEBLANKER_H

/**
  \file noiseblanker.h
  \brief noise blanker for the SSTV receiver (issue #218): bursts of static (QRN) are cut out of the audio before the receiver's filters

  The receiver's picture filter is 15 ms long, so a 1 ms crash of static disturbs 15 ms of a line (65 pixels of Martin 2) and becomes a streak;
  the blanker removes the burst before that, as the noise blanker of a radio sits before its narrow filter. An SSTV signal is one tone of
  constant strength, so a burst is where the envelope of the 900-2700 Hz band rises well above its usual level: 2.2 times the median where the
  tone dominates, up to 4 times where noise dominates (a noisy envelope has peaks of its own: the threshold follows how steady the envelope is,
  q75/q50, 1.05 for a tone and 1.41 for noise), or where the audio reaches full scale (a clipped burst; not in a recording that is too loud
  all the time). A block with more than a quarter to blank is left alone: that is not static. The burst and 0.5 ms either side are
  replaced by a tone that joins the frequency and phase of the signal before and after it. Next to a low tone (the VIS code and the sync
  pulses, 1100-1300 Hz) nothing is changed, so the timing the receiver takes from them is never moved, and a burst that is a single tone
  (another station's sync pulse, a carrier: interference, not static; static is broadband) is left alone as well.

  Tested in tools/nr (audio prototype, tests/noiseblanker): crackle at 15 bursts a second +2.9 dB of picture PSNR, 8 a second +0.4 dB,
  plain noise and fading unchanged. One stripe of delay: process() returns the stripe given one call earlier.
  Pure C++ (no Qt), so it can be tested alone.
*/

#include <complex>
#include <vector>

class noiseBlanker
{
public:
  /** \param block samples per call (RXSTRIPE) \param rate sample rate (Hz) \param fullScale the largest value a sample can have */
  noiseBlanker(int block,double rate,double fullScale=32767.0);
  void reset();
  /** in: the newest block; out: the block given one call earlier, cleaned (zeros on the first call after reset()). in and out may be the same */
  void process(const double *in,double *out);
  /** off: the audio goes through unchanged, still one block late, so that switching it on or off never moves the picture in time */
  void setEnabled(bool on) {enabled=on;}
  bool isEnabled() const {return enabled;}
  /** of the block process() gave out last: 1 where the sample was made up by a bridge (the static there was cut out), else 0 */
  const char *bridged() const {return outBridged.data();}
  /** samples blanked since reset() and processed since reset() */
  long long blanked=0,total=0;
private:
  int B;
  double fs,fullScale;
  std::vector<double> win;        // three blocks: the past (cleaned), the one to give out (partly cleaned), the newest (raw)
  std::vector<char> done;         // per sample of win: a burst there was already handled (blanked or left alone on purpose)
  std::vector<char> made;         // per sample of win: made up by a bridge
  std::vector<char> outBridged;   // made, for the block given out
  int calls=0;
  bool enabled=true;
  std::vector<double> lpEnv,lpNarrow,lpWide;
  std::vector<double> envRaw;      // the envelope of win before smoothing, kept from call to call: only the new block (and the end of the one before,
                                   // which was waiting for samples after it) is computed each time
  // the mixer as a table: e^-j2pi fc n/fs repeats after a whole number of samples (20 at 1800 Hz, 120 at 1900 Hz, at 12 kHz)
  struct Mixer {double fc=0; std::vector<std::complex<double>> t;};
  Mixer mixEnv,mixFC;
  void makeMixer(Mixer &m,double fc);
  std::complex<double> base(const std::vector<double> &y,const std::vector<double> &h,const Mixer &m,int i) const;
  double freqAround(const std::vector<double> &y,const std::vector<double> &h,int a,int b) const;
};

#endif
