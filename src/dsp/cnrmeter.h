#ifndef CNRMETER_H
#define CNRMETER_H

/**
  \file cnrmeter.h
  \brief how much each demodulated sample of an SSTV signal can be trusted (issue #218): the local carrier-to-noise ratio

  The picture filter of the receiver passes the SSTV tone and the noise in its band (+-600 Hz round 1900 Hz); its output power is signal plus
  noise. The noise alone is measured at the same time outside the SSTV band, 500-1000 Hz and 2400-2700 Hz (the smaller of the two, in case one
  picks up some of the signal), scaled to the picture filter's bandwidth. Both are averaged over about 10 ms; CNR = signal / noise - 1.
  Confidence 0..255 = CNR from 0 to 20 dB. A fade lowers the signal, a burst of static raises the noise, a weak signal is low throughout.
  FM gets noisy below about 10 dB CNR and falls apart near 0 dB.

  Pure C++ (no Qt). One call per stripe, aligned with the demodulator: conf[i] belongs to demodulated sample i.
*/

#include <vector>

class cnrMeter
{
public:
  /**
    \param rate sample rate (Hz)
    \param videoTaps the picture filter's coefficients (real low pass, applied after mixing to its centre) and their number
    \param videoGain what the picture filter's sum is divided by
  */
  cnrMeter(double rate,const double *videoTaps,int nVideoTaps,double videoGain);
  void reset();
  /**
    \param audio the audio that went into the picture filter this stripe
    \param sigPower the picture filter's output power |z|^2 for the same stripe (sample i of it belongs to audio sample i - delay of that filter)
    \param conf out: 0..255 per sample of the stripe
  */
  void process(const double *audio,const double *sigPower,unsigned short *conf,int n);
private:
  double fs;
  int videoDelay;
  std::vector<double> bandLow,bandHigh;     // real band pass filters for the noise
  double scaleLow,scaleHigh;                // noise power out of each band -> noise power in the picture filter's band
  double floorPow;                          // the least noise there is: 16-bit quantization (1/12 LSB^2) in the picture band, so silence is 0, not 255
  std::vector<double> histAudio;            // the last samples of audio, for the band filters
  std::vector<double> noiseDelay;           // the noise power, delayed to line up with the picture filter's output
  std::vector<double> sigHist,noiseHist;    // the last half window of both, for the averages
  int half;                                 // half of the averaging window (samples)
};

#endif
