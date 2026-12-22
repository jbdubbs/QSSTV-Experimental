#ifndef OFDMRX_H
#define OFDMRX_H

#include <memory>
#include "sstvparam.h"

namespace aofdm {class Receiver;}

/**
 * The reception of one analog OFDM picture (JB31, src/analogofdm) for sstvRx.
 *
 * A picture of these modes is not received line by line, so none of the line machinery (sync pulses, slant, the video filters and the
 * modes drawing line by line) takes part. sstvRx hears the VIS code, hands over the audio it has kept of the last seconds (the receiver of the
 * mode finds the leader, the code and the training symbols in it) and from then on every stripe of audio. This class feeds the receiver, shows
 * the picture in the receive canvas the way a line mode does (the same events), and ends it: a transmission is over when the pilots have been
 * in the noise for 1.35 s. It is called from the receiver thread only.
 *
 * The picture shown while it arrives is the plain Wiener estimate (a few milliseconds); the one that is kept has been through the smooth
 * decoder (a few tenths of a second).
 */
class ofdmRx
{
public:
  ofdmRx();
  ~ofdmRx();
  bool active() const {return rcv_!=nullptr;}
  /** a picture starts: `history` are the last n samples of audio (12 kHz) up to now, with the leader and the VIS code in them */
  void start(esstvMode mode,const float *history,unsigned int n);
  /** the next stripe of audio; false: the transmission is over (or the receiver never locked on: nothing was shown) and finish() is next */
  bool feed(const float *audio,unsigned int n);
  /** the end: the rest is decoded, the picture is made and kept when it is long enough, and the receiver is gone */
  void finish(const char *why);
  /** away with it, nothing is kept or shown (the receiver is reset, the user stopped) */
  void abort();
  /** a picture is shown (the receiver has locked on) */
  bool receiving() const {return canvas_;}

private:
  bool lockedOn();
  void openCanvas();
  void drawPicture(bool final);
  void status();
  void clear();

  std::unique_ptr<aofdm::Receiver> rcv_;
  esstvMode mode_=NOTVALID;
  bool canvas_=false;
  unsigned long samples_=0;       //!< fed since start()
  int drawnAt_=0;                 //!< symbols decoded when the picture was last shown
  int statusAt_=0;
};

#endif // OFDMRX_H
