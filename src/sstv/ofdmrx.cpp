#include "ofdmrx.h"
#include "aofdm.h"
#include "appglobal.h"
#include "applog.h"
#include "dispatcher.h"
#include "dispatchevents.h"
#include "imageviewer.h"
#include "rxwidget.h"
#include "logging.h"
#include <QApplication>
#include <QThread>
#include <algorithm>
#include <vector>

#define OFDMLOCKSECONDS   5          // audio after the hand-over in which the receiver has to find the training symbols
#define OFDMMINSYMBOLS    67         // 3 s of picture: less is not kept (a transmission that was lost at once, or noise that looked like a leader)
#define OFDMMAXSYMBOLS    6667       // 5 minutes: more is not a picture, and the receiver keeps every symbol
#define OFDMDRAWEVERY     20         // symbols (0.9 s) between pictures shown while it arrives
#define OFDMTAIL          36         // symbols (1.6 s): what carrierLost() takes to say that the signal is gone (30, and the window of the test of the pilots): they are noise, not decoded

ofdmRx::ofdmRx() {}
ofdmRx::~ofdmRx() {}

void ofdmRx::clear()
{
  rcv_.reset();
  mode_=NOTVALID;
  canvas_=false;
  samples_=0;
  drawnAt_=statusAt_=0;
}

void ofdmRx::start(esstvMode mode,const float *history,unsigned int n)
{
  clear();
  mode_=mode;
  rcv_.reset(new aofdm::Receiver);
  rcv_->feed(history,(int)n);
  addToLog(QString("analog OFDM: %1, %2 samples of history").arg(getSSTVModeNameShort(mode)).arg(n),LOGRXFUNC);
  QApplication::postEvent(dispatcherPtr,new rxSSTVStatusEvent(QString("Receiving ")+getSSTVModeNameLong(mode)));
}

void ofdmRx::openCanvas()
{
  initializeSSTVParametersIndex(mode_,false);
  bool done=false;
  const aofdm::Config &cfg=*rcv_->info().cfg;
  startImageRXEvent *ce=new startImageRXEvent(QSize(cfg.w,cfg.h));
  ce->waitFor(&done);
  QApplication::postEvent(dispatcherPtr,ce);
  while(!done) QThread::usleep(100);
  canvas_=true;
  const aofdm::AcqInfo &a=rcv_->info();
  addToLog(QString("analog OFDM: locked on, leader %1 Hz, offset %2 Hz, carrier SNR %3 dB").arg(a.leaderHz,0,'f',1).arg(a.freqOffsetHz,0,'f',1).arg(a.snrDb,0,'f',1),LOGRXFUNC);
}

bool ofdmRx::feed(const float *audio,unsigned int n)
{
  if(!rcv_) return false;
  rcv_->feed(audio,(int)n);
  samples_+=n;
  if(!canvas_)
    {
      if(rcv_->state()==aofdm::Receiver::Receiving) openCanvas();
      else return samples_<(unsigned long)OFDMLOCKSECONDS*SAMPLERATE;    // not locked on yet; gives up after a while
    }
  // the newest symbols are held back: when the signal ends they are the noise that follows it, and carrierLost() only says so 1.35 s later
  rcv_->decode(rcv_->symbolsArrived()-OFDMTAIL,OFDMTAIL+1);
  const int sym=rcv_->symbolsDecoded();
  if(sym-drawnAt_>=OFDMDRAWEVERY)
    {
      drawPicture(false);
      drawnAt_=sym;
    }
  if(sym-statusAt_>=OFDMDRAWEVERY) status();
  return !rcv_->carrierLost() && rcv_->symbolsArrived()<OFDMMAXSYMBOLS;
}

void ofdmRx::status()
{
  statusAt_=rcv_->symbolsDecoded();
  const double sec=rcv_->symbolsDecoded()*aofdm::kSymLen/(double)aofdm::kFs;
  QApplication::postEvent(dispatcherPtr,new rxSSTVStatusEvent(QString("Receiving %1  %2 s  %3 dB").arg(getSSTVModeNameLong(mode_)).arg(sec,0,'f',1).arg(rcv_->info().snrDb,0,'f',0)));
}

/** the picture of what has been decoded so far into the receive canvas, the way a line mode writes its lines */
void ofdmRx::drawPicture(bool final)
{
  imageViewer *iv=rxWidgetPtr->getImageViewerPtr();
  QImage *im=iv->getDisplayedImage();
  const aofdm::Config &cfg=*rcv_->info().cfg;
  if(im==NULL || im->isNull() || im->width()<cfg.w || im->height()<cfg.h) return;
  std::vector<uint8_t> rgb((size_t)cfg.w*cfg.h*3);
  aofdm::renderImage(rcv_->snapshot(),rgb.data(),final && rxOfdmSmooth,-1);       // (the smooth decoder only for the finished picture, if it is wanted)
  for(int y=0;y<cfg.h;y++)
    {
      QRgb *row=iv->getScanLineAddress(y);
      uchar *conf=iv->confidenceRow(y);
      if(!row) continue;
      const uint8_t *p=&rgb[(size_t)y*cfg.w*3];
      for(int x=0;x<cfg.w;x++) row[x]=qRgb(p[3*x],p[3*x+1],p[3*x+2]);
      if(conf) for(int x=0;x<cfg.w;x++) conf[x]=255;
    }
  // (the progress is read as a line number: how much of the default length of the mode has arrived)
  const double share=rcv_->symbolsDecoded()*aofdm::kSymLen/(double)aofdm::kFs/SSTVTable[mode_].imageTime;
  const uint lines=(uint)std::min(cfg.h,std::max(1,(int)(share*cfg.h)));
  QApplication::postEvent(dispatcherPtr,new lineDisplayEvent(lines));
}

void ofdmRx::finish(const char *why)
{
  if(!rcv_) return;
  // the audio is over: what is left is decoded, except the noise after a signal that has gone
  rcv_->finish();
  rcv_->decode(0,0x3fffffff);                        // follow the carriers of everything that arrived (nothing is decoded)...
  rcv_->decode(rcv_->signalSymbols());               // ...and decode up to the last symbol that had its pilots: not the noise, not the silence after it
  const bool keep=canvas_ && rcv_->symbolsDecoded()>=OFDMMINSYMBOLS;
  addToLog(QString("analog OFDM: end (%1), %2 symbols, %3 jumps in time, %4").arg(why).arg(rcv_->symbolsDecoded()).arg(rcv_->jumpsFound()).arg(keep?"kept":"not kept"),LOGRXFUNC);
  if(canvas_)
    {
      if(keep) drawPicture(true);            // the smooth decoder, once
      bool done=false;
      endImageSSTVRXEvent *ce=new endImageSSTVRXEvent(keep?mode_:NOTVALID);
      ce->waitFor(&done);
      QApplication::postEvent(dispatcherPtr,ce);
      while(!done) QThread::usleep(100);
    }
  clear();
}

void ofdmRx::abort()
{
  if(rcv_) addToLog("analog OFDM: aborted",LOGRXFUNC);
  clear();
}
