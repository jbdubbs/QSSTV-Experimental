// TX -> channel -> RX loopback for the analog OFDM modes, in the style of tests/jb60_loopback.
//
// Same conventions as that harness: audio at 48 kHz with the peak of a full-level tone (24578), noise white over 0-24 kHz set so
// that it is `--snr` dB below the power of that tone in 2.7 kHz, the real receive downsampler (dsp/downsamplefilter), the
// metrics of metrics.h. New here: the radio channels an OFDM mode has to live in (see README.md of this folder):
//   SSB radio  : 300-2700 Hz band limit (--ssb, on by default for the SSB mode), carrier offset (--foff), HF fading (--fade)
//   FM radio   : pre-emphasis, deviation limiter, f^2 noise, de-emphasis, 300-3000 Hz (--fmchain, on by default for the FM mode)
//   both       : sound card clock error (--clock-err), late start (--tshift ms)
#include "aofdm.h"
#include "metrics.h"
#include "downsamplefilter.h"
#include <QGuiApplication>
#include <QImage>
#include <fftw3.h>
#include <algorithm>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <random>
#include <string>
#include <vector>

#ifndef IMAGE_DIR
#define IMAGE_DIR "images"
#endif

void selfTransform(int w,int h,const std::vector<uint8_t> &rgb,double *db,double *parseval);     // transform_test.cpp

namespace
{
  using cd=std::complex<double>;
  const double kAudioAmp=24578.;     // what synthesizer::nextSample produces (TXSINEPEAK)
  const double kPi=3.14159265358979323846;
  int gW=320,gH=240;                 // the picture of the format under test (--hd: 640x496)
  bool gHd=false;

  struct Options
  {
    std::string mode="ssb";          // ssb | fm
    std::string image="card";
    bool hasSnr=false; double snr=0;
    int ssb=-1;                      // -1: default for the mode
    int fmchain=-1;
    double fmLimit=1.0;              // deviation limiter level, fraction of the clean peak (after pre-emphasis)
    std::string fade;                // good | moderate | poor | flutter
    double foff=0,clockErr=0,tshiftMs=0;
    std::string steps;               // --steps T1,T2,..: steps in the timing of the sound at these seconds (stepSamples samples dropped, or with --step-repeat repeated: what a USB sound card does to keep its clock right)
    int stepSamples=47;
    bool stepRepeat=false;           // --step-repeat: the samples are repeated, not dropped
    int nsym=686;
    std::string taus="0.05,0.1,0.2,0.4,1.0";
    std::string out,wav,shots,dump;
    bool smooth=true;
    bool selftest=false;
    unsigned seed=1;
  };

  // ------------------------------------------------------------------------------------------------ images
  QImage loadImage(const std::string &name)
  {
    QString path=(name=="card") ? QString(IMAGE_DIR)+"/card.png" : QString::fromStdString(name);
    QImage im(path);
    if(im.isNull()) {fprintf(stderr,"cannot load image %s\n",path.toLatin1().data()); exit(2);}
    im=im.convertToFormat(QImage::Format_RGB32);
    if(im.width()!=gW||im.height()!=gH) im=im.scaled(gW,gH,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
    return im;
  }
  void toRgb(const QImage &im,std::vector<uint8_t> &rgb)
  {
    rgb.resize(gW*gH*3);
    for(int y=0;y<gH;y++) for(int x=0;x<gW;x++)
    {
      const QRgb p=im.pixel(x,y); const size_t i=((size_t)y*gW+x)*3;
      rgb[i]=qRed(p); rgb[i+1]=qGreen(p); rgb[i+2]=qBlue(p);
    }
  }
  QImage fromRgb(const std::vector<uint8_t> &rgb)
  {
    QImage im(gW,gH,QImage::Format_RGB32);
    for(int y=0;y<gH;y++) for(int x=0;x<gW;x++) {const size_t i=((size_t)y*gW+x)*3; im.setPixel(x,y,qRgb(rgb[i],rgb[i+1],rgb[i+2]));}
    return im;
  }

  // ------------------------------------------------------------------------------------------------ channel parts (48 kHz)
  struct Biquad { double b0,b1,b2,a1,a2; };
  Biquad rbj(bool highpass,double f,double q)
  {
    double w0=2*kPi*f/48000.,c=cos(w0),al=sin(w0)/(2*q),a0=1+al;
    Biquad s;
    if(highpass) { s.b0=(1+c)/2/a0; s.b1=-(1+c)/a0; s.b2=(1+c)/2/a0; }
    else         { s.b0=(1-c)/2/a0; s.b1=(1-c)/a0;  s.b2=(1-c)/2/a0; }
    s.a1=-2*c/a0; s.a2=(1-al)/a0;
    return s;
  }
  void runBiquad(const Biquad &s,std::vector<double> &x)
  {
    double x1=0,x2=0,y1=0,y2=0;
    for(double &v:x) { double y=s.b0*v+s.b1*x1+s.b2*x2-s.a1*y1-s.a2*y2; x2=x1; x1=v; y2=y1; y1=y; v=y; }
  }
  // 6th order Butterworth band pass (high pass fLo, low pass fHi), forward and backward (zero phase): as the harness's bandLimit()
  void bandLimit(std::vector<double> &x,double fLo,double fHi)
  {
    static const double q[3]={0.5176380902,0.7071067812,1.9318516526};
    for(int pass=0;pass<2;pass++)
    {
      for(int i=0;i<3;i++) { runBiquad(rbj(true,fLo,q[i]),x); runBiquad(rbj(false,fHi,q[i]),x); }
      std::reverse(x.begin(),x.end());
    }
  }
  // first order section with a zero at 1/tz and a pole at 1/tp (bilinear): tz>0,tp>0
  void firstOrder(std::vector<double> &x,double tz,double tp)
  {
    const double k=2*48000.;
    const double b0=1+k*tz,b1=1-k*tz,a0=1+k*tp,a1=1-k*tp;
    double x1=0,y1=0;
    for(double &v:x) {double y=(b0*v+b1*x1-a1*y1)/a0; x1=v; y1=y; v=y;}
  }
  double power(const std::vector<double> &x) {double s=0; for(double v:x) s+=v*v; return s/std::max<size_t>(1,x.size());}

  // white noise: `snrDb` below the power of a full level tone, in 2.7 kHz
  void addWhiteNoise(std::vector<double> &x,double snrDb,unsigned seed)
  {
    std::mt19937 rng(seed); std::normal_distribution<double> nd(0,1);
    const double ps=kAudioAmp*kAudioAmp/2,pn=ps/pow(10,snrDb/10);
    const double sigma=sqrt(pn*(24000./2700.));
    for(double &v:x) v+=sigma*nd(rng);
  }

  std::vector<cd> analytic(const std::vector<double> &x)
  {
    int n=(int)x.size(),m=n;
    for(;;m++) {int r=m; for(int f:{2,3,5,7}) while(r%f==0) r/=f; if(r==1) break;}
    std::vector<cd> a(m,cd(0,0)),b(m);
    fftw_plan pf=fftw_plan_dft_1d(m,(fftw_complex*)a.data(),(fftw_complex*)b.data(),FFTW_FORWARD,FFTW_ESTIMATE|FFTW_UNALIGNED);
    for(int i=0;i<n;i++) a[i]=x[i];
    fftw_execute(pf); fftw_destroy_plan(pf);
    for(int k=1;k<(m+1)/2;k++) b[k]*=2.0;
    for(int k=(m+2)/2;k<m;k++) b[k]=0;
    for(int k=0;k<m;k++) b[k]/=m;
    fftw_plan pb=fftw_plan_dft_1d(m,(fftw_complex*)b.data(),(fftw_complex*)a.data(),FFTW_BACKWARD,FFTW_ESTIMATE|FFTW_UNALIGNED);
    fftw_execute(pb); fftw_destroy_plan(pb);
    a.resize(n);
    return a;
  }

  // two equal power Rayleigh paths with Gaussian Doppler spectra (the simple ITU-R F.1487 / Watterson profiles); `delay` seconds, `dopp` Hz (spectrum sigma)
  struct FadeProfile {double delay,dopp;};
  bool fadeProfile(const std::string &n,FadeProfile &p)
  {
    if(n=="good") p={0.5e-3,0.1}; else if(n=="moderate") p={1e-3,0.5}; else if(n=="poor") p={2e-3,1.0}; else if(n=="flutter") p={0.5e-3,10.0};
    else return false;
    return true;
  }
  std::vector<cd> fadingGain(size_t n,double dopp,std::mt19937 &rng)
  {
    const double fl=std::max(8*dopp,2.0);
    const size_t m=(size_t)(n/48000.*fl)+8;
    std::normal_distribution<double> nd(0,1/sqrt(2.));
    std::vector<cd> w(m);
    for(cd &v:w) v=cd(nd(rng),nd(rng));
    // gaussian spectrum by frequency domain filtering
    std::vector<cd> W(m);
    fftw_plan pf=fftw_plan_dft_1d((int)m,(fftw_complex*)w.data(),(fftw_complex*)W.data(),FFTW_FORWARD,FFTW_ESTIMATE|FFTW_UNALIGNED);
    fftw_execute(pf); fftw_destroy_plan(pf);
    for(size_t k=0;k<m;k++) {double f=((k<=m/2)?(double)k:(double)k-(double)m)*fl/m; W[k]*=exp(-0.5*(f/dopp)*(f/dopp))/m;}
    fftw_plan pb=fftw_plan_dft_1d((int)m,(fftw_complex*)W.data(),(fftw_complex*)w.data(),FFTW_BACKWARD,FFTW_ESTIMATE|FFTW_UNALIGNED);
    fftw_execute(pb); fftw_destroy_plan(pb);
    double e=0; for(cd &v:w) e+=std::norm(v); e=sqrt(e/m);
    std::vector<cd> g(n);
    for(size_t i=0;i<n;i++)
    {
      const double x=i/48000.*fl; size_t i0=(size_t)x; if(i0>=m-1) i0=m-2; const double a=x-i0;
      g[i]=(w[i0]*(1-a)+w[i0+1]*a)/e;
    }
    return g;
  }

  // frequency offset and fading on the analytic signal, back to real
  void radioPath(std::vector<double> &x,const Options &o)
  {
    FadeProfile fp{0,0};
    const bool fade=!o.fade.empty() && fadeProfile(o.fade,fp);
    if(!fade && o.foff==0) return;
    std::vector<cd> a=analytic(x),y(a.size(),cd(0,0));
    std::mt19937 rng(o.seed+77);
    if(fade)
    {
      const int paths=2; const int d[2]={0,(int)lround(fp.delay*48000)};
      for(int p=0;p<paths;p++)
      {
        std::vector<cd> g=fadingGain(a.size(),fp.dopp,rng);
        for(size_t i=d[p];i<a.size();i++) y[i]+=g[i]*a[i-d[p]]/sqrt((double)paths);
      }
    }
    else y=a;
    for(size_t i=0;i<y.size();i++)
    {
      if(o.foff!=0) y[i]*=std::polar(1.0,2*kPi*o.foff*i/48000.);
      x[i]=y[i].real();
    }
  }

  void resample(std::vector<double> &x,double err)     // the receiver's sound card runs fast by `err`
  {
    if(err==0) return;
    std::vector<double> y(x.size());
    for(size_t i=0;i<x.size();i++)
    {
      const double t=i*(1+err); const size_t i0=(size_t)t;
      y[i]=(i0+1<x.size())?x[i0]*(1-(t-i0))+x[i0+1]*(t-i0):0.0;
    }
    x=y;
  }

  // The audio chain of an FM radio: mic audio -> pre-emphasis -> deviation limiter (hard clip) -> FM channel (noise after the
  // discriminator has a power density proportional to f^2) -> de-emphasis -> audio filter. The noise level is set so that it has the
  // power of white noise `snr` dB below a full tone in 2.7 kHz, measured after de-emphasis and the 300-3000 Hz filter.
  void fmChain(std::vector<double> &x,const Options &o)
  {
    const double t=1/(2*kPi*2122.);       // 75 us
    firstOrder(x,t,t/10);                                        // pre-emphasis (bounded at 21 kHz)
    const double lim=o.fmLimit*kAudioAmp;
    for(double &v:x) v=std::max(-lim,std::min(lim,v));           // deviation limiter
    if(o.hasSnr)
    {
      std::mt19937 rng(o.seed); std::normal_distribution<double> nd(0,1);
      std::vector<double> nz(x.size()),probe;
      double prev=0;
      for(size_t i=0;i<nz.size();i++) {const double w=nd(rng); nz[i]=w-prev; prev=w;}   // f^2 power density
      probe=nz; firstOrder(probe,1e-12,t); bandLimit(probe,300,3000);
      const double ps=kAudioAmp*kAudioAmp/2,pn=ps/pow(10,o.snr/10)*(3000.-300.)/2700.;
      const double g=sqrt(pn/power(probe));
      for(size_t i=0;i<x.size();i++) x[i]+=g*nz[i];
    }
    firstOrder(x,1e-12,t);                                       // de-emphasis (1/(1+s t)); the pre-emphasis pole is at 21 kHz: flat to 3 kHz
    bandLimit(x,300,3000);
  }

  void writeWav(const std::string &path,const std::vector<double> &x)
  {
    FILE *f=fopen(path.c_str(),"wb"); if(!f) return;
    unsigned n=x.size(),rate=48000,bytes=n*2,brate=rate*2,riff=36+bytes;
    unsigned short fmt=1,ch=1,align=2,bits=16; unsigned fmtLen=16;
    fwrite("RIFF",1,4,f); fwrite(&riff,4,1,f); fwrite("WAVEfmt ",1,8,f); fwrite(&fmtLen,4,1,f);
    fwrite(&fmt,2,1,f); fwrite(&ch,2,1,f); fwrite(&rate,4,1,f); fwrite(&brate,4,1,f); fwrite(&align,2,1,f); fwrite(&bits,2,1,f);
    fwrite("data",1,4,f); fwrite(&bytes,4,1,f);
    for(double v:x) { short s=(short)std::max(-32768.,std::min(32767.,std::round(v))); fwrite(&s,2,1,f); }
    fclose(f);
  }

  // 48 kHz audio -> the application's receive downsampler -> 12 kHz (for FM the wider DRM variant: the SSTV one stops at 2.8 kHz)
  std::vector<float> downsample(const std::vector<double> &audio,bool wide)
  {
    const unsigned block=DOWNSAMPLESIZE;
    downsampleFilter ds(block,true);
    if(wide) ds.useDrmFilter(true);
    std::vector<float> out; std::vector<short> buf(block);
    for(size_t pos=0;pos<audio.size();pos+=block)
    {
      for(unsigned i=0;i<block;i++) {double v=(pos+i<audio.size())?audio[pos+i]:0.; buf[i]=(short)std::max(-32768.,std::min(32767.,std::round(v)));}
      ds.downSample4(buf.data());
      for(unsigned i=0;i<block/4;i++) out.push_back((float)ds.filteredDataPtr()[i]);
    }
    return out;
  }

  std::vector<double> parseList(const std::string &s)
  {
    std::vector<double> v; size_t p=0;
    while(p<s.size()) {size_t q=s.find(',',p); if(q==std::string::npos) q=s.size(); v.push_back(atof(s.substr(p,q-p).c_str())); p=q+1;}
    return v;
  }


  // What PSNR does not see (see deblock/pmetrics.py): the error of a flat area that is made of squares.
  struct Extra {double flat=0,blockL=0,blockC=0;};
  Extra extras(const QImage &a,const QImage &b)
  {
    const int W=gW,H=gH;
    std::vector<double> ya(W*H),yb(W*H),ca(2*W*H),cb(2*W*H);
    for(int y=0;y<H;y++) for(int x=0;x<W;x++)
    {
      const QRgb p=a.pixel(x,y),q=b.pixel(x,y); const int i=y*W+x;
      ya[i]=0.299*qRed(p)+0.587*qGreen(p)+0.114*qBlue(p); yb[i]=0.299*qRed(q)+0.587*qGreen(q)+0.114*qBlue(q);
      ca[2*i]=qBlue(p)-ya[i]; ca[2*i+1]=qRed(p)-ya[i]; cb[2*i]=qBlue(q)-yb[i]; cb[2*i+1]=qRed(q)-yb[i];
    }
    std::vector<char> flat(W*H,0); double mse=0; int nf=0;
    for(int y=0;y<H;y++) for(int x=0;x<W;x++)
    {
      double s=0,s2=0; int n=0;
      for(int dy=-2;dy<=2;dy++) for(int dx=-2;dx<=2;dx++) {int yy=std::min(H-1,std::max(0,y+dy)),xx=std::min(W-1,std::max(0,x+dx)); double v=ya[yy*W+xx]; s+=v; s2+=v*v; n++;}
      const double m=s/n,var=std::max(0.0,s2/n-m*m);
      if(std::sqrt(var)<3.0)
      {
        flat[y*W+x]=1; nf++;
        const QRgb p=a.pixel(x,y),q=b.pixel(x,y);
        mse+=(std::pow(qRed(p)-qRed(q),2)+std::pow(qGreen(p)-qGreen(q),2)+std::pow(qBlue(p)-qBlue(q),2))/3.0;
      }
    }
    Extra e; e.flat=(nf>100)?10*log10(255.*255./(mse/nf)):0;
    // block structure of the error: step across the grid lines over the step inside the blocks
    auto ratio=[&](const std::vector<double> &err,int stride,int ch,int grid,const std::vector<char> *mask)->double
    {
      double sum=0; int cnt=0;
      for(int ax=0;ax<2;ax++)
      {
        double on=0,off=0; long non=0,noff=0;
        for(int y=0;y<H-(ax==0);y++) for(int x=0;x<W-(ax==1);x++)
        {
          if(mask && !(*mask)[y*W+x]) continue;
          const int i=y*W+x,j=(ax==0)?i+W:i+1;
          const double d=std::fabs(err[j*stride+ch]-err[i*stride+ch]);
          const int idx=(ax==0)?y:x;
          if(idx%grid==grid-1) {on+=d; non++;} else {off+=d; noff++;}
        }
        if(non<50) continue;
        sum+=(on/non)/std::max(off/noff,1e-9); cnt++;
      }
      return cnt?sum/cnt:0.0;
    };
    std::vector<double> el(W*H),ec(2*W*H);
    for(int i=0;i<W*H;i++) {el[i]=yb[i]-ya[i]; ec[2*i]=cb[2*i]-ca[2*i]; ec[2*i+1]=cb[2*i+1]-ca[2*i+1];}
    e.blockL=ratio(el,1,0,8,&flat);
    e.blockC=(ratio(ec,2,0,16,nullptr)+ratio(ec,2,1,16,nullptr))/2;
    return e;
  }

  // ------------------------------------------------------------------------------------------------ one pass
  bool isFm(const std::string &m) {return m.rfind("fm",0)==0;}
  // both scenarios send JB31; "fm" is the FM radio chain (the receiver has the same 2.8 kHz filter as in the program)
  const aofdm::Config &cfgFor(const std::string &) {return gHd ? aofdm::jb124Config() : aofdm::jb31Config();}

  struct Run
  {
    aofdm::AcqInfo info;
    std::vector<double> t,psnrLuma,psnrAll,ssim,flat,blockL,blockC;
    std::vector<QImage> shots;
    double txSeconds=0;
    int slip=0;
    int erased=0;                    // symbols the receiver left out (steps in the timing of the sound)
    int jumps=0;                     // jumps in time it found and followed
  };

  std::vector<double> transmit(const Options &o,const aofdm::Config &cfg,const std::vector<uint8_t> &rgb,double *bodySec)
  {
    std::vector<float> hdr=aofdm::makeVisHeader(cfg),body=aofdm::makeBody(cfg,rgb.data(),o.nsym);
    std::vector<float> t12;
    t12.insert(t12.end(),(size_t)(0.5*aofdm::kFs)+(size_t)lround(std::max(0.0,o.tshiftMs)*12),0.f);
    t12.insert(t12.end(),hdr.begin(),hdr.end());
    t12.insert(t12.end(),body.begin(),body.end());
    t12.insert(t12.end(),(size_t)(0.5*aofdm::kFs),0.f);
    *bodySec=body.size()/(double)aofdm::kFs;
    std::vector<float> t48=aofdm::upsample4(t12);
    std::vector<double> a(t48.size());
    for(size_t i=0;i<a.size();i++) a[i]=t48[i]*kAudioAmp;
    return a;
  }

  /** steps in the timing of the sound at 48 kHz: repeat or drop `o.stepSamples` samples at the given seconds (later ones first, so that every time is where it says) */
  void applySteps(std::vector<double> &a,const Options &o)
  {
    const std::vector<double> ts=parseList(o.steps);
    for(int i=(int)ts.size()-1;i>=0;i--)
    {
      const size_t p=(size_t)(ts[i]*48000.0);
      if(p+o.stepSamples>=a.size()) continue;
      if(o.stepRepeat) a.insert(a.begin()+p,a.begin()+p,a.begin()+p+o.stepSamples);                // repeated
      else a.erase(a.begin()+p,a.begin()+p+o.stepSamples);                                         // dropped (what the recording of the packet server showed)
    }
  }

  std::vector<double> channel(std::vector<double> a,const Options &o,bool fmMode)
  {
    const bool useFm=(o.fmchain>=0)?o.fmchain:fmMode;
    const bool useSsb=(o.ssb>=0)?o.ssb:!fmMode;
    radioPath(a,o);
    if(useFm) fmChain(a,o);
    else
    {
      if(o.hasSnr) addWhiteNoise(a,o.snr,o.seed);
      if(useSsb) bandLimit(a,300,2700);
    }
    resample(a,o.clockErr);
    return a;
  }

  Run runOnce(const Options &o,const QImage &src,std::vector<double> *keepAudio=nullptr)
  {
    const aofdm::Config &cfg=cfgFor(o.mode);
    std::vector<uint8_t> rgb; toRgb(src,rgb);
    Run r;
    std::vector<double> tx=transmit(o,cfg,rgb,&r.txSeconds);
    std::vector<double> rx=channel(tx,o,isFm(o.mode));
    applySteps(rx,o);
    if(keepAudio) *keepAudio=rx;
    std::vector<float> r12=downsample(rx,false);
    if(getenv("AOFDM_DUMP12")) {FILE *f=fopen(getenv("AOFDM_DUMP12"),"wb"); if(f) {fwrite(r12.data(),4,r12.size(),f); fclose(f);}}
    aofdm::Receiver rcv;
    if(!rcv.acquire(r12)) {r.info=rcv.info(); return r;}
    r.info=rcv.info();
    for(double tau:parseList(o.taus))
    {
      const int n=std::min((int)lround(tau*o.nsym),rcv.info().symbolsAvailable);
      rcv.decodeSymbols(n);
      std::vector<uint8_t> out(gW*gH*3);
      rcv.image(out.data(),o.smooth);
      QImage im=fromRgb(out);
      r.t.push_back(n*aofdm::kSymLen/(double)aofdm::kFs);
      r.psnrLuma.push_back(metrics::psnr(src,im,3));
      r.psnrAll.push_back(metrics::psnr(src,im,4));
      r.ssim.push_back(metrics::ssim(src,im,{0,0,gW,gH}));
      {Extra e=extras(src,im); r.flat.push_back(e.flat); r.blockL.push_back(e.blockL); r.blockC.push_back(e.blockC);}
      r.shots.push_back(im);
      if(!o.dump.empty())
      {
        std::vector<double> a,b,c,d; rcv.estimates(a,b,c,d);
        FILE *f=fopen((o.dump+QString("_%1.f32").arg((int)r.shots.size()-1).toStdString()).c_str(),"wb");
        if(f) {for(const std::vector<double> *v:{&a,&b,&c,&d}) for(double x:*v) {float y=(float)x; fwrite(&y,4,1,f);} fclose(f);}
      }
    }
    r.slip=rcv.windowSlip();
    r.erased=rcv.symbolsErased();
    r.jumps=rcv.jumpsFound();
    return r;
  }

  void report(const Options &o,const Run &r)
  {
    printf("mode %s  image %s  nsym %d (%.1f s)",o.mode.c_str(),o.image.c_str(),o.nsym,o.nsym*aofdm::kSymLen/(double)aofdm::kFs);
    if(o.hasSnr) printf("  snr %.1f dB",o.snr);
    if(!o.fade.empty()) printf("  fade %s",o.fade.c_str());
    if(o.foff!=0) printf("  foff %.1f Hz",o.foff);
    if(o.clockErr!=0) printf("  clock %+.0f ppm",o.clockErr*1e6);
    if(o.tshiftMs!=0) printf("  late %.0f ms",o.tshiftMs);
    printf("\n");
    const aofdm::AcqInfo &a=r.info;
    if(!a.ok) {printf("  NOT ACQUIRED: %s\n",a.failure); return;}
    printf("  vis 0x%04X (%s)  leader %.2f Hz  offset %.2f Hz  vis end %.3f s  training at %.3f s  carrier snr (training) %.1f dB\n",
           a.visCode,a.cfg->name,a.leaderHz,a.freqOffsetHz,a.visEndSec,a.trainStartSec,a.snrDb);
    printf("  window slip %d samples\n",r.slip);
    printf("  symbols erased %d\n",r.erased);
    printf("  jumps found %d\n",r.jumps);
    for(size_t i=0;i<r.t.size();i++)
      printf("  %5.1f s  PSNR luma %5.2f  all %5.2f dB  SSIM %.3f  flat %.1f dB  block %.2f/%.2f\n",r.t[i],r.psnrLuma[i],r.psnrAll[i],r.ssim[i],r.flat[i],r.blockL[i],r.blockC[i]);
  }
}

namespace
{
  /** the receiver on a wav file made by the program (--encode): 16 bit PCM, mono or stereo (the left channel), 48 kHz; the header is read
   *  by position because the program writes a RIFF size that is not the file size. Writes the picture to --out PREFIX_rx.png. */
  int decodeWavFile(const std::string &path,const Options &o)
  {
    FILE *f=fopen(path.c_str(),"rb");
    if(!f) {fprintf(stderr,"cannot open %s\n",path.c_str()); return 2;}
    unsigned char h[44];
    if(fread(h,1,44,f)!=44) {fclose(f); return 2;}
    const int channels=h[22]|(h[23]<<8);
    std::vector<short> raw;
    short buf[4096];
    size_t n;
    while((n=fread(buf,sizeof(short),4096,f))>0) raw.insert(raw.end(),buf,buf+n);
    fclose(f);
    std::vector<double> audio;
    for(size_t i=0;i<raw.size();i+=channels) audio.push_back(raw[i]);
    std::vector<float> r12=downsample(audio,false);
    aofdm::Receiver rcv;
    if(!rcv.acquire(r12)) {printf("NOT ACQUIRED: %s\n",rcv.info().failure); return 3;}
    rcv.decode(0,0x3fffffff);
    rcv.decode(rcv.signalSymbols());       // as the program ends a picture: up to the last symbol that had its pilots
    const aofdm::AcqInfo &a=rcv.info();
    printf("vis 0x%04X (%s)  offset %.2f Hz  carrier snr (training) %.1f dB  %d symbols  window slip %d samples  %d left out  %d jumps  training at %.3f s\n",a.visCode,a.cfg->name,a.freqOffsetHz,a.snrDb,rcv.symbolsDecoded(),rcv.windowSlip(),rcv.symbolsErased(),rcv.jumpsFound(),a.trainStartSec);
    std::vector<uint8_t> out(gW*gH*3);
    rcv.image(out.data(),o.smooth);
    if(!o.out.empty()) fromRgb(out).save(QString::fromStdString(o.out)+"_rx.png");
    return 0;
  }
}

#include "selftest.h"

int main(int argc,char **argv)
{
  std::string decodeWav;
  Options o;
  double kappaOpt=1.5; int itersOpt=120;
  for(int i=1;i<argc;i++)
  {
    std::string a=argv[i];
    auto val=[&]()->const char*{ if(i+1>=argc) {fprintf(stderr,"%s needs a value\n",a.c_str()); exit(1);} return argv[++i]; };
    if(a=="ssb"||a=="fm") o.mode=a;
    else if(a=="--image") o.image=val();
    else if(a=="--snr") {o.hasSnr=true; o.snr=atof(val());}
    else if(a=="--ssb") o.ssb=1; else if(a=="--no-ssb") o.ssb=0;
    else if(a=="--fmchain") o.fmchain=1; else if(a=="--no-fmchain") o.fmchain=0;
    else if(a=="--fm-limit") o.fmLimit=atof(val());
    else if(a=="--fade") o.fade=val();
    else if(a=="--foff") o.foff=atof(val());
    else if(a=="--clock-err") o.clockErr=atof(val());
    else if(a=="--tshift") o.tshiftMs=atof(val());
    else if(a=="--steps") o.steps=val();
    else if(a=="--step-samples") o.stepSamples=atoi(val());
    else if(a=="--step-repeat") o.stepRepeat=true;
    else if(a=="--nsym") o.nsym=atoi(val());
    else if(a=="--taus") o.taus=val();
    else if(a=="--out") o.out=val();
    else if(a=="--shots") o.shots=val();
    else if(a=="--dump") o.dump=val();
    else if(a=="--decoder") o.smooth=(std::string(val())!="wiener");
    else if(a=="--kappa") kappaOpt=atof(val());
    else if(a=="--iters") itersOpt=atoi(val());
    else if(a=="--hd") {gHd=true; gW=640; gH=496;}
    else if(a=="--wav") o.wav=val();
    else if(a=="--decode-wav") decodeWav=val();
    else if(a=="--seed") o.seed=atoi(val());
    else if(a=="--design") aofdm::debugSetDesignSnr(atof(val()));
    else if(a=="--eps") aofdm::debugSetEps(atof(val()));
    else if(a=="--selftest") o.selftest=true;
    else if(a=="--checksum") {int n=atoi(val()); printf("jb31 0x%08X  jb124 0x%08X\n",aofdm::scheduleChecksum(aofdm::jb31Config(),n),aofdm::scheduleChecksum(aofdm::jb124Config(),n)); return 0;}
    else if(a=="--compare" && i+2<argc)
    {
      QGuiApplication capp(argc,argv);
      QImage x=QImage(argv[i+1]).convertToFormat(QImage::Format_RGB32),y=QImage(argv[i+2]).convertToFormat(QImage::Format_RGB32);
      if(x.isNull()||y.isNull()||x.size()!=y.size()) {fprintf(stderr,"cannot compare\n"); return 2;}
      printf("PSNR luma %.2f dB  all %.2f dB  SSIM %.3f\n",metrics::psnr(x,y,3),metrics::psnr(x,y,4),metrics::ssim(x,y,{0,0,x.width(),x.height()}));
      return 0;
    }
    else {fprintf(stderr,"unknown option %s\n",a.c_str()); return 1;}
  }
  aofdm::debugSetSmooth(kappaOpt,itersOpt);
  QGuiApplication app(argc,argv);
  if(o.selftest) return selfTest();
  if(!decodeWav.empty()) return decodeWavFile(decodeWav,o);
  QImage src=loadImage(o.image);
  std::vector<double> audio;
  Run r=runOnce(o,src,o.wav.empty()?nullptr:&audio);
  report(o,r);
  if(!o.wav.empty()) writeWav(o.wav,audio);
  if(!o.shots.empty()) for(size_t i=0;i<r.shots.size();i++) r.shots[i].save(QString::fromStdString(o.shots)+QString("_%1.png").arg((int)i,2,10,QChar('0')));
  if(!o.out.empty() && !r.shots.empty()) {src.save(QString::fromStdString(o.out)+"_src.png"); r.shots.back().save(QString::fromStdString(o.out)+"_rx.png");}
  return r.info.ok?0:3;
}
