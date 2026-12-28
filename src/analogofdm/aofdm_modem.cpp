// OFDM modulator and demodulator, preamble, leader/VIS detection, training symbol lock, and the progressive receiver of the
// analog OFDM modes. See aofdm.h and README.md.
#include "aofdm_internal.h"
#include <fftw3.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <bitset>
#include <memory>

namespace aofdm
{
  using cd=std::complex<double>;
  static const double kPi=3.14159265358979323846;
  static double gEps=0.01;     // error that grows with the power of a slot (clipping, channel estimate), as a fraction of that power
  static bool gEpsObs=false;
  void debugSetEps(double e) {gEps=e<0?-e:e; gEpsObs=e<0;}

  namespace
  {
    // ------------------------------------------------------------------------------------------------------ FFT
    class Fft
    {
    public:
      Fft(int n,bool forward):n_(n),a_(n),b_(n)
      {
        p_=fftw_plan_dft_1d(n,(fftw_complex*)a_.data(),(fftw_complex*)b_.data(),forward?FFTW_FORWARD:FFTW_BACKWARD,FFTW_ESTIMATE|FFTW_UNALIGNED);
      }
      ~Fft() {fftw_destroy_plan(p_);}
      void run(const cd *in,cd *out) const {fftw_execute_dft(p_,(fftw_complex*)in,(fftw_complex*)out);}
      int size() const {return n_;}
    private:
      int n_;
      std::vector<cd> a_,b_;
      fftw_plan p_;
    };

    int niceSize(int n)       // a size with only small prime factors (FFTW is slow for large primes)
    {
      for(int m=n;;m++)
      {
        int r=m;
        for(int f:{2,3,5,7}) while(r%f==0) r/=f;
        if(r==1) return m;
      }
    }

    // ------------------------------------------------------------------------------------------------------ the fixed sequences
    inline uint32_t hash32(uint32_t a,uint32_t b)
    {
      uint32_t h=a*2654435761u^(b+0x9e3779b9u)*2246822519u;
      h^=h>>15; h*=2654435761u; h^=h>>13;
      return h;
    }
    inline double pilotPhase(int t,int k) {return kPi/4+kPi/2*(double)(hash32((uint32_t)t*131u+7u,(uint32_t)k)>>30);}
    inline double scramble(int t,int s) {return (hash32((uint32_t)t+12345u,(uint32_t)s)>>31)?1.0:-1.0;}
    std::vector<int> permutation(int t,int n)
    {
      std::vector<int> p(n);
      for(int i=0;i<n;i++) p[i]=i;
      uint32_t x=hash32((uint32_t)t,999u)|1u;
      for(int i=n-1;i>0;i--)
      {
        x^=x<<13; x^=x>>17; x^=x<<5;
        const int j=(int)(x%(uint32_t)(i+1));
        std::swap(p[i],p[j]);
      }
      return p;
    }
    inline bool isPilot(const Config &c,int t,int k) {(void)c; return (k%8)==((t&1)*4);}
    std::vector<int> dataCarriers(const Config &c,int t)
    {
      std::vector<int> d;
      for(int k=0;k<c.nc;k++) if(!isPilot(c,t,k)) d.push_back(k);
      return d;
    }

    // ------------------------------------------------------------------------------------------------------ symbols
    /** one OFDM symbol with its prefix (kSymLen samples) from the carrier values, analytic signal */
    void makeSymbol(const Config &cfg,const Fft &bwd,const std::vector<cd> &X,cd *out)
    {
      std::vector<cd> t(kNfft,cd(0,0)),s(kNfft);
      for(int k=0;k<cfg.nc;k++) t[cfg.bin0+k]=X[k];
      bwd.run(t.data(),s.data());
      const double g=1.0/std::sqrt((double)cfg.nc);
      for(int n=0;n<kNfft;n++) s[n]*=g;
      for(int n=0;n<kCp;n++) out[n]=s[kNfft-kCp+n];
      for(int n=0;n<kNfft;n++) out[kCp+n]=s[n];
    }

    std::vector<cd> trainingSymbol(const Config &cfg,const Fft &bwd)
    {
      std::vector<cd> X(cfg.nc),out(kSymLen);
      for(int k=0;k<cfg.nc;k++) X[k]=std::polar(1.0,kPi*(double)k*k/cfg.nc);       // a chirp: low peak power, sharp correlation
      makeSymbol(cfg,bwd,X,out.data());
      return out;
    }

    /** clip the envelope kClip dB above the rms value, keep only the band of the carriers, repeat; end with a hard limit */
    void clipFilter(std::vector<cd> &s,const Config &cfg)
    {
      const int n=(int)s.size();
      const int m=niceSize(n);
      Fft fwd(m,true),bwd(m,false);
      std::vector<cd> a(m),b(m);
      double e=0;
      for(const cd &v:s) e+=std::norm(v);
      const double A=std::sqrt(e/n)*std::pow(10.0,cfg.clipDb/20.0);
      std::vector<double> mask(m,0.0);
      const double f0=cfg.bin0*25.0-12.5,f1=(cfg.bin0+cfg.nc-1)*25.0+12.5;
      for(int k=0;k<=m/2;k++) {const double f=(double)k*kFs/m; if(f>=f0 && f<=f1) mask[k]=1.0;}
      auto limit=[&](std::vector<cd> &v)
      {
        for(cd &x:v) {const double r=std::abs(x); if(r>A) x*=A/r;}
      };
      for(int it=0;it<3;it++)
      {
        limit(s);
        std::fill(a.begin(),a.end(),cd(0,0));
        std::copy(s.begin(),s.end(),a.begin());
        fwd.run(a.data(),b.data());
        for(int k=0;k<m;k++) b[k]*=mask[k]/m;
        bwd.run(b.data(),a.data());
        std::copy(a.begin(),a.begin()+n,s.begin());
      }
      limit(s);
    }

    void appendTone(std::vector<float> &out,double &phase,double seconds,double freq)
    {
      const long n=std::lround(seconds*kFs);
      for(long i=0;i<n;i++)
      {
        out.push_back((float)std::sin(phase));
        phase+=2*kPi*freq/kFs;
        if(phase>2*kPi) phase-=2*kPi;
      }
    }
  }

  // ======================================================================================================== transmit
  std::vector<float> makeVisHeader(const Config &cfg)
  {
    std::vector<float> o;
    double ph=0;
    static const double pre[8]={1900,1500,1900,1500,2300,1500,2300,1500};
    for(double f:pre) appendTone(o,ph,0.1,f);
    appendTone(o,ph,0.3,1900); appendTone(o,ph,0.01,1200); appendTone(o,ph,0.3,1900);
    uint32_t code=cfg.visCode;
    appendTone(o,ph,0.030,1200);                                         // start bit
    for(int i=0;i<16;i++) {appendTone(o,ph,0.030,(code&1)?1100:1300); code>>=1;}
    appendTone(o,ph,0.030,1200);                                         // stop bit
    return o;
  }

  std::vector<float> makeBody(const Config &cfg,const uint8_t *rgb,int nsym)
  {
    std::vector<double> coef;
    detail::analyze(cfg.w,cfg.h,rgb,coef);
    Scheduler sch(cfg);
    Fft bwd(kNfft,false);
    const int nslots=cfg.numSlots(),dps=cfg.dataCarriers();
    const double unit=cfg.unit();
    std::vector<int> idx(nslots);
    std::vector<double> inc(nslots),x(nslots);
    std::vector<cd> s((size_t)nsym*kSymLen);
    for(int j=0;j<nsym;j++)
    {
      sch.next(idx.data(),inc.data());
      for(int q=0;q<nslots;q++)
        x[q]=(idx[q]>=0)?coef[idx[q]]*std::sqrt(inc[q]/sch.lambda(idx[q]))*scramble(j,q):0.0;
      const std::vector<int> perm=permutation(j,dps),dc=dataCarriers(cfg,j);
      std::vector<cd> X(cfg.nc);
      for(int k=0;k<cfg.nc;k++) if(isPilot(cfg,j,k)) X[k]=std::polar(cfg.pilotAmp,pilotPhase(j,k));
      for(int m=0;m<dps;m++) X[dc[perm[m]]]=cd(x[2*m],x[2*m+1])*unit;
      makeSymbol(cfg,bwd,X,s.data()+(size_t)j*kSymLen);
    }
    clipFilter(s,cfg);
    double peak=0;
    for(const cd &v:s) peak=std::max(peak,std::abs(v));
    std::vector<float> out;
    out.reserve((size_t)(kTrainSymbols+nsym)*kSymLen);
    const std::vector<cd> tr=trainingSymbol(cfg,bwd);
    double tpeak=0;
    for(const cd &v:tr) tpeak=std::max(tpeak,std::abs(v));
    for(int r=0;r<kTrainSymbols;r++) for(const cd &v:tr) out.push_back((float)(v.real()/tpeak));
    for(const cd &v:s) out.push_back((float)(v.real()/peak));
    return out;
  }

  std::vector<float> upsample4(const std::vector<float> &x)
  {
    static std::vector<double> h;
    const int taps=97,half=taps/2;
    if(h.empty())
    {
      h.resize(taps);
      const double fc=4600.0/48000.0;                 // passband to 3.3 kHz, images of the 12 kHz stream start at 8.7 kHz
      const double beta=8.0;
      auto i0=[](double v) {double s=1,t=1; for(int k=1;k<30;k++) {t*=(v/(2*k))*(v/(2*k)); s+=t;} return s;};
      for(int n=0;n<taps;n++)
      {
        const double t=n-half;
        const double sinc=(t==0)?2*fc:std::sin(2*kPi*fc*t)/(kPi*t);
        const double r=2.0*n/(taps-1)-1.0;
        h[n]=sinc*i0(beta*std::sqrt(std::max(0.0,1-r*r)))/i0(beta)*4.0;
      }
    }
    const long n=(long)x.size();
    std::vector<float> y((size_t)n*4,0.f);
    for(long i=0;i<n*4;i++)
    {
      double s=0;
      // y[i] = sum_k h[k] * u[i-k+half], u = zero stuffed input (non zero at multiples of 4)
      for(int k=((i+half)%4+4)%4;k<taps;k+=4)
      {
        const long src=i+half-k;
        if(src<0) break;
        const long xi=src/4;
        if(xi>=n) continue;
        s+=h[k]*x[xi];
      }
      y[i]=(float)s;
    }
    return y;
  }

  // ======================================================================================================== receive
  namespace
  {
    /** Hilbert transformer: a linear phase FIR with the odd taps only (Kaiser window). The analytic signal comes out kHilbertDelay
     *  samples after the sample it belongs to; the real part is that sample itself. */
    const int kHilbertDelay=127;
    class Hilbert
    {
    public:
      Hilbert():buf_(256,0.f),h_(kHilbertDelay+1,0.0)
      {
        const double beta=7.0;
        auto i0=[](double v) {double s=1,t=1; for(int k=1;k<40;k++) {t*=(v/(2*k))*(v/(2*k)); s+=t;} return s;};
        for(int m=1;m<=kHilbertDelay;m+=2)
        {
          const double r=(double)m/(kHilbertDelay+1);
          h_[m]=2.0/(kPi*m)*i0(beta*std::sqrt(1-r*r))/i0(beta);
        }
      }
      /** takes the next sample; true when the analytic signal of an earlier one is ready (`out`) */
      bool push(float v,cd &out)
      {
        buf_[n_&255]=v;
        n_++;
        if(n_<=kHilbertDelay) return false;
        const long c=n_-1-kHilbertDelay;
        double im=0;
        for(int m=1;m<=kHilbertDelay;m+=2) im+=h_[m]*((double)buf_[(c-m)&255]-(double)buf_[(c+m)&255]);
        out=cd((double)buf_[c&255],im);
        return true;
      }
    private:
      std::vector<float> buf_;
      std::vector<double> h_;
      long n_=0;
    };

    /** |sum x w e^{-j 2 pi f n / fs}|^2 over a Hann window of 2*half samples centered on `center` */
    double toneEnergy(const std::vector<float> &x,long center,double f,int half)
    {
      cd acc(0,0);
      const cd rot=std::polar(1.0,-2*kPi*f/kFs);
      cd cur=std::polar(1.0,-2*kPi*f*(double)(center-half)/kFs);
      for(int n=-half;n<half;n++)
      {
        const long p=center+n;
        if(p>=0 && p<(long)x.size()) acc+=cur*((double)x[p]*(0.5+0.5*std::cos(kPi*n/half)));
        cur*=rot;
      }
      return std::norm(acc);
    }

    const int kLeaderFrame=2400,kLeaderHop=240,kLeaderFft=8192;
    const double kCarrierLostRatio=3.0;      // pilot power over noise power per carrier, below which a symbol counts as "no signal"
    const int kCarrierLostSymbols=30;        // in a row: 1.35 s
    const double kPilotCoherence=0.6;        // below this the pilots of a symbol are not pilots (random phases give 0.3 and less, a clean signal 0.9 and up)

    // jumps in time (audio dropped or repeated on the way)
    const int kJumpRange=3000;               // samples either way that are searched: 250 ms
    const int kJumpStep=16;                  // of the search; the phase ramp of the pilots gives the rest
    const int kJumpMin=24;                   // smaller moves (2 ms) are left to the window tracking
    const int kMatchWindow=32;               // symbols: what the match of the pilots usually is on this channel
    // the noise of a symbol by its own pilots
    const int kUnrestWindow=64;              // symbols: how unsteady the channel usually is
    const double kUnrestOfNoise=3.0;         // a symbol is weighted down when it is this far above the noise of the training symbols...
    const double kUnrestOfUsual=4.0;         // ...and this far above what is usual (a fading channel is unsteady all the time)

    /** median of the last `window` values; `few` while there are fewer than 8 */
    double medianOfLast(const std::vector<double> &v,size_t window,double few)
    {
      if(v.size()<8) return few;
      std::vector<double> u(v.end()-std::min(v.size(),window),v.end());
      std::nth_element(u.begin(),u.begin()+u.size()/2,u.end());
      return u[u.size()/2];
    }
  }

  struct Receiver::Impl
  {
    const Config *cfg=nullptr;

    // ---- the audio, as it arrives
    std::vector<float> x;                 // 12 kHz samples
    Hilbert hil;
    long rawN=0;                          // samples of the analytic signal so far (index = index of the audio sample)
    std::vector<cd> ra0;                  // analytic signal while the frequency offset is not known
    std::vector<cd> ra;                   // analytic signal, shifted back by the frequency offset (from the acquisition on)
    bool mixing=false;
    cd mixCur=cd(1,0),mixRot=cd(1,0);
    bool ended=false;

    // ---- the search for leader, VIS code and training symbols
    int phase=0;                          // 0 leader, 1 start bit, 2 VIS code, 3 training symbols
    long scanPos=0,runStart=-1;
    int runLen=0;
    std::vector<double> runF;
    double lastF=0,delta=0;
    long edge=-1,visEnd=0;
    uint32_t code=0;
    const char *lastFailure="";
    std::unique_ptr<Fft> ffr;
    std::vector<cd> fin,fout;
    std::vector<double> win,pw,med;

    // ---- what the training symbols give
    long trainStart=0;
    std::vector<double> n0;               // noise power of a carrier value, per carrier (receiver scale)
    std::unique_ptr<Fft> fwd;
    std::unique_ptr<Scheduler> sch;
    // per symbol, as far as computed
    std::vector<std::vector<cd>> Y;       // carrier values, window slips undone
    std::vector<std::vector<cd>> Hp;      // pilot channel values
    std::vector<double> psiNom;           // phase per carrier of the channel at each symbol, in the frame of the nominal window
    int computedY=0;
    int slip=0;                           // samples the window has been moved by
    double psiRef=0;                      // phase per carrier of the channel at the training symbols (mean delay + the early window)
    double tauFilt=0;                     // slow estimate of how far the signal has moved against the window since then (samples)
    int lowCount=0;                       // symbols in a row without a signal
    uint32_t goodHist=0xFFFFFFFFu;        // the last symbols that passed the test of the pilots, newest in bit 0
    double trainPower=0;                  // mean power of a carrier value in the training symbols
    int lastGood=0;                       // symbols up to the last one with its pilots
    std::vector<double> timing;           // per symbol: where the signal is against the nominal window (samples; the slip of the window added back)
    std::vector<char> goodSym;            // per symbol: the pilots are above the noise (a signal is there)
    std::vector<char> erasedSym;          // per symbol: left out (a step in the timing of the sound)
    std::vector<double> spread;           // per symbol: how much the amplitudes of its pilots differ (std/mean); a symbol with a step in it is no longer smooth across the band
    // ---- jumps in time
    std::vector<cd> href;                 // the channel at the pilots of the last symbols that matched it (every 4th carrier): what a jump is found with
    std::vector<char> hrefSet;            // the carrier has had a data symbol (before that it holds what the training symbols had)
    std::vector<double> matches;          // per symbol with a signal: how well its pilots and those before it match `href`
    std::vector<char> cut;                // symbol j is the first after a jump: nothing is averaged across it
    int pendingJump=0;                    // a jump that takes effect with the next symbol
    int jumps=0;                          // jumps found
    int searchAfter=0;                    // no search before this symbol
    // ---- the noise of each symbol
    std::vector<double> unrest;           // per symbol: how far its pilots are from those of its neighbors, over the noise of the training symbols
    // accumulated observations of the coefficients
    std::vector<double> num,prec;

    void pushAnalytic(const cd &v)
    {
      if(!mixing) ra0.push_back(v);
      else
      {
        ra.push_back(v*mixCur);
        mixCur*=mixRot;
        if((ra.size()&1023)==0) mixCur/=std::abs(mixCur);
      }
      rawN++;
    }
    /** shifts the analytic signal so far back by `f` Hz (from ra0) and keeps doing so for what comes */
    void remix(double f)
    {
      mixCur=cd(1,0);
      mixRot=std::polar(1.0,-2*kPi*f/kFs);
      ra.clear();
      ra.reserve(ra0.size()+(size_t)kFs*20);
      mixing=true;
      rawN=0;
      for(const cd &v:ra0) pushAnalytic(v);
    }
    void carriers(long start,std::vector<cd> &Yc) const      // the carriers of the window that starts at sample `start`
    {
      std::vector<cd> in(kNfft,cd(0,0)),out(kNfft);
      for(int n=0;n<kNfft;n++) {const long p=start+n; if(p>=0 && p<(long)ra.size()) in[n]=ra[p];}
      fwd->run(in.data(),out.data());
      const double g=std::sqrt((double)cfg->nc)/kNfft;
      Yc.resize(cfg->nc);
      for(int k=0;k<cfg->nc;k++) Yc[k]=out[cfg->bin0+k]*g;
    }
    long windowStart(int symbol) const {return trainStart+(long)(kTrainSymbols+symbol)*kSymLen+kCp-kBackoff;}
    long firstWindow() const {return windowStart(0);}
    /** symbols whose window lies in what has arrived */
    int symbolsIn() const {return (int)std::max(0L,((long)ra.size()-firstWindow()-kNfft)/kSymLen+1);}

    /** how well the pilots of `n` symbols from j on, in windows moved by `off` samples, match `href` (0..1; a phase that is the same on every
     *  carrier and a phase ramp of up to +-2.5 ms do not count). The comb of pilots moves by 4 carriers every symbol, so that two symbols
     *  together tell a move of 5 ms from none, which one cannot. `base`: the window move `href` belongs to (a window that has followed a
     *  jump sees the channel as it was). `ramp`: the phase ramp that is left, in samples. */
    double pilotMatch(int j,int n,int off,int base,double *ramp=nullptr) const
    {
      std::vector<cd> z((size_t)n*cfg->nc,cd(0,0)),y;
      double pr=0,ph=0;
      cd a(0,0);
      for(int q=0;q<n;q++)
      {
        carriers(windowStart(j+q)+off,y);
        cd *zq=z.data()+(size_t)q*cfg->nc;
        for(int k=0;k<cfg->nc;k++)
          if(isPilot(*cfg,j+q,k))
          {
            const cd r=y[k]*std::polar(1.0,-2*kPi*(double)(cfg->bin0+k)*base/kNfft)/std::polar(cfg->pilotAmp,pilotPhase(j+q,k));
            zq[k]=r*std::conj(href[k]);
            pr+=std::norm(r); ph+=std::norm(href[k]);
          }
        for(int k=0;k+8<cfg->nc;k++) if(isPilot(*cfg,j+q,k)) a+=zq[k+8]*std::conj(zq[k]);
      }
      const double th=std::arg(a);
      cd sum(0,0);
      for(int q=0;q<n;q++)
        for(int k=0;k<cfg->nc;k++) if(isPilot(*cfg,j+q,k)) sum+=z[(size_t)q*cfg->nc+k]*std::polar(1.0,-th*k/8.0);
      if(ramp) *ramp=-th*kNfft/(2*kPi*8);
      return (pr>0 && ph>0) ? std::abs(sum)/std::sqrt(pr*ph) : 0.0;
    }
    /** the pilots of symbol j are above `floor`, and it is not a tone (an FSK ID, a courtesy beep): a symbol of a picture has its power all over
     *  the band */
    bool present(int j,double floor) const
    {
      std::vector<cd> y;
      carriers(windowStart(j)+slip,y);
      std::vector<double> pilots,all(cfg->nc);
      double total=0,top=0;
      for(int k=0;k<cfg->nc;k++)
      {
        all[k]=std::norm(y[k]); total+=all[k];
        if(isPilot(*cfg,j,k)) pilots.push_back(all[k]);
      }
      std::nth_element(pilots.begin(),pilots.begin()+pilots.size()/2,pilots.end());
      if(pilots[pilots.size()/2]<floor) return false;
      std::nth_element(all.begin(),all.begin()+8,all.end(),[](double a,double b) {return a>b;});
      for(int k=0;k<8;k++) top+=all[k];
      return top<0.5*total;
    }
    /** the signal has moved by `d` samples from symbol j on */
    void jump(int j,int d)
    {
      slip+=d; tauFilt=0;
      for(int k=0;k<cfg->nc;k++) href[k]*=std::polar(1.0,-2*kPi*(double)(cfg->bin0+k)*d/kNfft);
      cut.resize(j+1,0); cut[j]=1;
    }
    bool isCut(int j) const {return j>=0 && j<(int)cut.size() && cut[j];}
    /** the audio for the window of `symbol`, moved by up to `extra` samples, is there (or no more will come) */
    bool arrived(int symbol,int extra) const {return ended || (long)ra.size()>=windowStart(symbol)+slip+extra+64+kNfft;}

    /** The pilots from symbol j on no longer match: looks for where the signal has gone with the three symbols after j (j itself may hold the
     *  jump), and then on which side of the jump j is. A second group of three symbols has to agree. `usual`: the match of this channel. */
    void searchJump(int j,double usual,double dip)
    {
      const double stay=pilotMatch(j+1,3,slip,slip);
      if(stay>=usual-dip+0.02) return;
      double best=0; int bestD=0;
      for(int d=-kJumpRange;d<=kJumpRange;d+=kJumpStep)
      {
        if(windowStart(j)+slip+d<0) continue;
        const double m=pilotMatch(j+1,3,slip+d,slip);
        if(m>best) {best=m; bestD=d;}
      }
      double ramp=0;
      pilotMatch(j+1,3,slip+bestD,slip,&ramp);
      const int d=bestD+(int)std::lround(ramp);
      // how good is good, and how much better than staying, follows how steady this channel is
      const double need=std::max(0.6,usual-std::max(0.1,2*(1-usual))),gain=std::max(0.07,3*(1-usual));
      const double got=pilotMatch(j+1,3,slip+d,slip);
      if(std::abs(d)<kJumpMin || got<=need || got<=stay+gain) return;
      const double again=pilotMatch(j+4,3,slip+d,slip);
      if(again<=need || again<=pilotMatch(j+4,3,slip,slip)+gain) return;
      const double mOld=pilotMatch(j-1,2,slip,slip),mNew=pilotMatch(j,2,slip+d,slip);
      // the symbol that holds the jump (j or the one before it) matches on neither side: leave it out
      erasedSym.resize(j+1,0);
      if(std::max(mOld,mNew)<need) erasedSym[j]=1;
      if(std::max(pilotMatch(j-2,2,slip,slip),pilotMatch(j-1,2,slip+d,slip))<need) erasedSym[j-1]=1;
      if(mNew>mOld) jump(j,d); else pendingJump=d;
      searchAfter=j+2;
      jumps++;
    }
    /** Before symbol j is taken: has the signal jumped? false: more audio is needed to tell (the same symbol is asked about again, so nothing
     *  may be remembered before that). `floor`: the pilot power under which there is no signal. */
    bool followJumps(int j,double floor)
    {
      if(pendingJump) {jump(j,pendingJump); pendingJump=0; return true;}
      if(j<3 || !present(j,floor)) return true;
      const double usual=medianOfLast(matches,kMatchWindow,0.9),dip=std::max(0.05,3*(1-usual));
      const double now=pilotMatch(j-1,2,slip,slip);
      if(j>=searchAfter && now<usual-dip)
      {
        if(!arrived(j+2,0)) return false;
        if(pilotMatch(j+1,2,slip,slip)<usual-dip+0.02)       // it lasts: a single odd symbol is not worth the wait for a search
        {
          if(!arrived(j+6,kJumpRange)) return false;
          searchAfter=j+4;
          searchJump(j,usual,dip);
        }
      }
      matches.push_back(now);
      return true;
    }
    /** How much noisier symbol j is than the training symbols say (1 or more), from how far its pilots are from those of the symbols two
     *  before and two after (the same carriers) and from their mean (which takes out a channel that changes steadily): the smallest of the
     *  three, so that a disturbed neighbor does not count against this symbol. */
    double noiseFactor(int j,double n0mean)
    {
      auto usable=[&](int q)
      {
        if(q<0 || q>=computedY) return false;
        if(q<j && q<(int)erasedSym.size() && erasedSym[q]) return false;        // (of a later symbol it is not always known yet)
        for(int c=std::min(q,j)+1;c<=std::max(q,j);c++) if(isCut(c)) return false;
        return true;
      };
      auto pilot=[&](int q,int k) {return Hp[q][k]*std::polar(1.0,-psiNom[q]*k);};
      double e=-1;
      for(int which=0;which<3;which++)        // two before, two after, the mean of the two
      {
        const bool before=which!=1,after=which!=0;
        if((before && !usable(j-2)) || (after && !usable(j+2))) continue;
        double a=0; int n=0;
        for(int k=0;k<cfg->nc;k++) if(isPilot(*cfg,j,k))
        {
          const cd other=(which==0) ? pilot(j-2,k) : ((which==1) ? pilot(j+2,k) : 0.5*(pilot(j-2,k)+pilot(j+2,k)));
          a+=std::norm(pilot(j,k)-other); n++;
        }
        a*=cfg->pilotAmp*cfg->pilotAmp/(((which==2)?1.5:2.0)*n);
        if(e<0 || a<e) e=a;
      }
      if(e<0) return 1.0;
      const double r=e/n0mean,usual=medianOfLast(unrest,kUnrestWindow,0.0);
      unrest.push_back(r);
      return (r>kUnrestOfNoise && r>kUnrestOfUsual*usual) ? r/std::max(1.0,usual) : 1.0;
    }
  };

  Receiver::Receiver():d_(new Impl) {}
  Receiver::~Receiver() {delete d_;}

  void Receiver::reset()
  {
    delete d_;
    d_=new Impl;
    info_=AcqInfo();
    decoded_=0;
    erased_=0;
  }

  Receiver::State Receiver::state() const
  {
    if(info_.ok) return d_->ended ? Finished : Receiving;
    return d_->ended ? Failed : Searching;
  }

  void Receiver::feed(const float *x,int n)
  {
    Impl &I=*d_;
    if(I.ended || n<=0) return;
    for(int i=0;i<n;i++)
    {
      I.x.push_back(x[i]);
      cd a;
      if(I.hil.push(x[i],a)) I.pushAnalytic(a);
    }
    if(!info_.ok) search();
  }

  void Receiver::finish()
  {
    Impl &I=*d_;
    if(I.ended) return;
    // the last samples of the analytic signal come out of the filter with zeros behind the audio
    for(int i=0;i<kHilbertDelay;i++) {cd a; if(I.hil.push(0.f,a)) I.pushAnalytic(a);}
    I.ended=true;
    if(!info_.ok)
    {
      search();
      if(!info_.ok)
      {
        info_=AcqInfo();
        info_.failure=I.lastFailure[0]?I.lastFailure:((long)I.x.size()<kFs*2?"recording too short":"no 1900 Hz leader found");
      }
    }
    info_.symbolsAvailable=info_.ok?I.symbolsIn():0;
  }

  bool Receiver::acquire(const std::vector<float> &audio)
  {
    reset();
    feed(audio.data(),(int)audio.size());
    finish();
    return info_.ok;
  }

  /** Where the search for a transmission stands: runs as far as the audio that has arrived goes. */
  void Receiver::search()
  {
    Impl &I=*d_;
    const long N=(long)I.x.size();
    auto fail=[&](const char *msg)
    {
      I.lastFailure=msg;
      I.phase=0; I.runStart=-1; I.runLen=0; I.runF.clear();
      I.scanPos+=kLeaderHop;                       // go on behind this leader
    };
    for(;;)
    {
      // ---- 1. the 1900 Hz leader: a tone far above the noise, found in 200 ms frames, for at least 80 ms
      if(I.phase==0)
      {
        const int FL=kLeaderFrame,HOP=kLeaderHop,NF=kLeaderFft;
        if(!I.ffr)
        {
          I.ffr.reset(new Fft(NF,true));
          I.fin.resize(NF); I.fout.resize(NF);
          I.win.resize(FL);
          for(int n=0;n<FL;n++) I.win[n]=0.5-0.5*std::cos(2*kPi*(n+0.5)/FL);
          I.pw.resize(NF/2);
        }
        const int kLo=(int)(300.0*NF/kFs),kHi=(int)(3300.0*NF/kFs),tLo=(int)(1750.0*NF/kFs),tHi=(int)(2050.0*NF/kFs);
        bool found=false;
        for(;I.scanPos+FL<=N;I.scanPos+=HOP)
        {
          const long pos=I.scanPos;
          for(int n=0;n<FL;n++) I.fin[n]=I.x[pos+n]*I.win[n];
          for(int n=FL;n<NF;n++) I.fin[n]=0;
          I.ffr->run(I.fin.data(),I.fout.data());
          for(int k=0;k<NF/2;k++) I.pw[k]=std::norm(I.fout[k]);
          int kp=tLo;
          for(int k=tLo;k<=tHi;k++) if(I.pw[k]>I.pw[kp]) kp=k;
          I.med.assign(I.pw.begin()+kLo,I.pw.begin()+kHi);
          std::nth_element(I.med.begin(),I.med.begin()+I.med.size()/2,I.med.end());
          const double ratio=I.pw[kp]/(I.med[I.med.size()/2]+1e-30);
          bool hit=ratio>100.0;
          double f=0;
          if(hit)
          {
            const double a=std::log(I.pw[kp-1]+1e-30),b=std::log(I.pw[kp]+1e-30),c=std::log(I.pw[kp+1]+1e-30);
            const double den=a-2*b+c;
            f=(kp+((den!=0)?0.5*(a-c)/den:0.0))*(double)kFs/NF;
            // the tone has to be there all through the frame (not just the end of a tone that has started or is about to stop)
            double e[3];
            for(int q=0;q<3;q++) e[q]=toneEnergy(I.x,pos+FL/6+q*(FL/3),f,FL/6);
            const double emax=std::max(e[0],std::max(e[1],e[2])),emin=std::min(e[0],std::min(e[1],e[2]));
            if(emin<0.1*emax) hit=false;
          }
          if(hit)
          {
            if(I.runLen>0 && std::fabs(f-I.lastF)>6.0) {I.runLen=0; I.runF.clear(); I.runStart=-1;}
            if(I.runLen==0) I.runStart=pos;
            I.runLen++; I.runF.push_back(f); I.lastF=f;
          }
          else
          {
            if(I.runLen>=4) {found=true; break;}
            I.runLen=0; I.runF.clear(); I.runStart=-1;
          }
        }
        if(!found && I.ended && I.runLen>=4) found=true;        // the recording ends in the leader
        if(!found) return;
        std::vector<double> rf(I.runF);
        std::sort(rf.begin(),rf.end());
        info_=AcqInfo();
        info_.leaderHz=rf[rf.size()/2];
        I.delta=info_.leaderHz-1900.0;
        info_.freqOffsetHz=I.delta;
        I.phase=1;
      }

      // ---- 2. the end of the leader: where the start bit (1200 Hz) takes over from the 1900 Hz tone. Found at 1 ms steps
      //         with 10 ms windows, at the shifted frequencies. A start bit has to last 24 ms (the break between the two leaders is 10).
      if(I.phase==1)
      {
        if(!I.ended && N<I.runStart+(long)(1.10*kFs)) return;
        const double delta=I.delta;
        const int step=12,half=60;
        long edge=-1;
        {
          const long from=I.runStart+(long)(0.20*kFs),to=std::min(I.runStart+(long)(1.00*kFs),N-kFs/10);
          bool inLeader=false;
          long lead=0;
          std::vector<double> dv;
          const long t0=from;
          for(long t=from;t<to;t+=step)
          {
            const double e19=toneEnergy(I.x,t,1900+delta,half),e12=toneEnergy(I.x,t,1200+delta,half);
            dv.push_back((e19-e12)/(e19+e12+1e-30));
          }
          for(size_t i=0;i<dv.size();i++)
          {
            if(dv[i]>0.5) lead++;
            if(!inLeader && lead>=40) inLeader=true;
            if(inLeader && dv[i]<0.0)
            {
              // the 1200 Hz has to last
              size_t j=i; while(j<dv.size() && j<i+24 && dv[j]<0.0) j++;
              if(j>=i+24 || j==dv.size())
              {
                // crossing between i-1 and i: interpolate
                const double a=(i>0)?dv[i-1]:1.0,b=dv[i];
                const double fr=(a-b!=0)?a/(a-b):0.0;
                edge=t0+(long)std::lround(((double)(i-1)+fr)*step);
                break;
              }
              else inLeader=false,lead=0;
            }
          }
        }
        if(edge<0) {fail("no start bit after the leader"); if(I.ended) return; continue;}
        I.edge=edge;
        I.phase=2;
      }

      // ---- 3. the 16 bits of the code and the stop bit
      if(I.phase==2)
      {
        if(!I.ended && N<I.edge+(long)(0.60*kFs)) return;
        const double delta=I.delta;
        const long edge=I.edge;
        uint32_t code=0;
        for(int i=0;i<16;i++)
        {
          const long c=edge+(long)std::lround((0.030*(1+i)+0.015)*kFs);
          const double e11=toneEnergy(I.x,c,1100+delta,120),e13=toneEnergy(I.x,c,1300+delta,120);
          if(e11>e13) code|=1u<<i;
        }
        {
          const long c=edge+(long)std::lround((0.030*17+0.015)*kFs);
          const double e12=toneEnergy(I.x,c,1200+delta,120),e11=toneEnergy(I.x,c,1100+delta,120),e13=toneEnergy(I.x,c,1300+delta,120);
          if(!(e12>e11 && e12>e13)) {fail("no stop bit"); if(I.ended) return; continue;}
        }
        info_.visCode=code;
        I.cfg=configForVis(code);
        info_.cfg=I.cfg;
        if(!I.cfg) {fail("VIS code is not an analog OFDM mode"); if(I.ended) return; continue;}
        I.visEnd=edge+(long)std::lround(0.030*18*kFs);
        info_.visEndSec=(double)I.visEnd/kFs;
        I.phase=3;
      }

      // ---- 4. the training symbols: correlation with the known chirp, around where the VIS code says
      if(I.phase==3)
      {
        const int R=kSymLen*2;                       // +-90 ms
        if(!I.ended && I.rawN<I.visEnd+R+2*kSymLen) return;
        const Config &cfg=*I.cfg;
        const double delta=I.delta;
        const long visEnd=I.visEnd;
        I.remix(delta);                              // the analytic signal, shifted back
        I.fwd.reset(new Fft(kNfft,true));
        Fft bwd(kNfft,false);
        const std::vector<cd> tr=trainingSymbol(cfg,bwd);
        std::vector<double> cm(2*R+1+kSymLen,0.0);
        for(int i=0;i<(int)cm.size();i++)
        {
          const long p=visEnd-R+i;
          cd acc(0,0);
          if(p>=0 && p+kSymLen<=(long)I.ra.size())
            for(int n=0;n<kSymLen;n++) acc+=I.ra[p+n]*std::conj(tr[n]);
          cm[i]=std::abs(acc);
        }
        std::vector<double> M(2*R+1);
        for(int i=0;i<=2*R;i++) M[i]=cm[i]+cm[i+kSymLen];
        int best=0;
        for(int i=1;i<=2*R;i++) if(M[i]>M[best]) best=i;
        {
          std::vector<double> tmp(M);
          std::nth_element(tmp.begin(),tmp.begin()+tmp.size()/2,tmp.end());
          if(M[best]<5.0*tmp[tmp.size()/2])
          {
            I.mixing=false; I.ra.clear(); I.rawN=(long)I.ra0.size(); I.fwd.reset();
            fail("training symbols not found"); if(I.ended) return; continue;
          }
        }
        // an earlier path of nearly the same strength: the window has to start before the first echo
        int pick=best;
        for(int i=std::max(0,best-3*kCp/2);i<best-1;i++)
          if(M[i]>=0.5*M[best] && M[i]>=M[i-(i>0)] && M[i]>=M[i+1]) {pick=i; break;}
        I.trainStart=visEnd-R+pick;
        info_.trainStartSec=(double)I.trainStart/kFs;

        // ---- 5. the two training symbols give the frequency offset left over and the noise of every carrier
        std::vector<cd> a,b;
        I.carriers(I.trainStart+kCp-kBackoff,a);
        I.carriers(I.trainStart+kSymLen+kCp-kBackoff,b);
        cd acc(0,0);
        for(int n=0;n<kNfft;n++)
        {
          const long p1=I.trainStart+kCp+n,p2=p1+kSymLen;
          if(p2<(long)I.ra.size()) acc+=I.ra[p2]*std::conj(I.ra[p1]);
        }
        double fres=std::arg(acc)*kFs/(2*kPi*kSymLen);
        if(std::fabs(fres)>8.0) fres=0;
        if(std::fabs(fres)>0.02)
        {
          I.remix(delta+fres);
          info_.freqOffsetHz+=fres;
          I.carriers(I.trainStart+kCp-kBackoff,a);
          I.carriers(I.trainStart+kSymLen+kCp-kBackoff,b);
        }
        I.ra0.clear(); I.ra0.shrink_to_fit();        // the analytic signal that comes from now on is shifted as it arrives
        {
          cd acc2(0,0);
          std::vector<cd> h0(cfg.nc);
          for(int k=0;k<cfg.nc;k++) h0[k]=(a[k]+b[k])*0.5*std::polar(1.0,-kPi*(double)k*k/cfg.nc);
          for(int k=0;k+1<cfg.nc;k++) acc2+=h0[k+1]*std::conj(h0[k]);
          I.psiRef=std::arg(acc2);
          I.href=h0; I.hrefSet.assign(cfg.nc,0);
        }
        std::vector<double> raw(cfg.nc),sig(cfg.nc);
        for(int k=0;k<cfg.nc;k++) {raw[k]=std::norm(a[k]-b[k])/2.0; sig[k]=std::norm((a[k]+b[k])/2.0);}
        I.n0.assign(cfg.nc,0.0);
        double sn=0,ss=0;
        for(int k=0;k<cfg.nc;k++)
        {
          double s=0; int c=0;
          for(int d=-4;d<=4;d++) {const int q=k+d; if(q>=0 && q<cfg.nc) {s+=raw[q]; c++;}}
          I.n0[k]=std::max(s/c,1e-12);
          sn+=I.n0[k]; ss+=sig[k];
        }
        info_.snrDb=10*std::log10(std::max(ss/cfg.nc-sn/cfg.nc/2,1e-12)/(sn/cfg.nc));
        I.trainPower=ss/cfg.nc;

        // ---- 6. ready to decode
        I.sch.reset(new Scheduler(cfg));
        I.num.assign(cfg.numCoef(),0.0);
        I.prec.assign(cfg.numCoef(),0.0);
        I.Y.clear(); I.Hp.clear(); I.psiNom.clear();
        I.computedY=0; I.slip=0; I.tauFilt=0; I.lowCount=0; I.lastGood=0; I.goodHist=0xFFFFFFFFu;
        I.matches.clear(); I.cut.clear(); I.unrest.clear(); I.pendingJump=0; I.jumps=0; I.searchAfter=0;
        decoded_=0; erased_=0;
        I.timing.clear(); I.goodSym.clear(); I.erasedSym.clear(); I.spread.clear();
        info_.symbolsAvailable=I.symbolsIn();
        info_.ok=true;
        return;
      }
    }
  }

  int Receiver::decode(int limit,int lookahead)
  {
    Impl &I=*d_;
    if(!info_.ok) return decoded_;
    const Config &cfg=*I.cfg;
    const int dps=cfg.dataCarriers(),nslots=cfg.numSlots();
    const double unit=cfg.unit();
    double n0mean=0;
    for(int k=0;k<cfg.nc;k++) n0mean+=I.n0[k];
    n0mean/=cfg.nc;
    bool progress=true;
    while(progress)
    {
      progress=false;
      // carrier values (one symbol ahead: the channel at a symbol uses the pilots of both neighbors)
      while((long)I.computedY<(long)limit+std::max(2,lookahead) && I.computedY<I.symbolsIn() && (I.ended || (long)I.ra.size()>=I.windowStart(I.computedY)+I.slip+kNfft))
      {
        const int j=I.computedY;
        if(!I.followJumps(j,std::max(kCarrierLostRatio*n0mean,0.01*I.trainPower))) break;
        const int used=I.slip;                       // the window of this symbol is moved by this many samples
        std::vector<cd> y;
        I.carriers(I.windowStart(j)+used,y);
        double t1=0;
        {
          // how far the signal has moved against the window since the training symbols: the phase between pilots 8 carriers apart
          // (200 Hz), relative to what the training symbols had. Multipath moves it from symbol to symbol, a drifting sound card clock
          // moves it steadily: a slow filter and a wide threshold move the window only for the second.
          cd acc(0,0);
          std::vector<cd> hr(cfg.nc,cd(0,0));
          for(int k=0;k<cfg.nc;k++) if(isPilot(cfg,j,k)) hr[k]=y[k]/std::polar(cfg.pilotAmp,pilotPhase(j,k));
          for(int k=0;k+8<cfg.nc;k++) if(isPilot(cfg,j,k) && isPilot(cfg,j,k+8)) acc+=hr[k+8]*std::conj(hr[k]);
          const double dtau=-std::arg(acc*std::polar(1.0,-8*I.psiRef))*kFs/(2*kPi*200.0);
          I.timing.push_back(dtau+used);
          I.tauFilt=0.97*I.tauFilt+0.03*dtau;
          t1=I.tauFilt;
          if(std::fabs(I.tauFilt)>=4.0)
          {
            const int sl=(int)std::lround(I.tauFilt);
            I.slip+=sl; I.tauFilt-=sl;
          }
        }
        bool lowPower=false;
        {
          // is anything there? the power of the pilots against the noise of the training symbols
          // (the median over the pilots: a tone, such as the FSK ID that follows a picture, lands on one or two carriers and must not look like a signal)
          std::vector<double> pwr;
          for(int k=0;k<cfg.nc;k++) if(isPilot(cfg,j,k)) pwr.push_back(std::norm(y[k]));
          const int np=(int)pwr.size();
          double pp=0;
          if(np>0) {std::nth_element(pwr.begin(),pwr.begin()+np/2,pwr.end()); pp=pwr[np/2]*np;}      // (pp/np below: the median)
          // (in a recording without noise, such as a file made by the program itself, the noise of the training symbols is next to nothing and
          // whatever follows the signal, a constant or the edge of it, would pass for a signal: the pilots also have to be above 1% of what the
          // training symbols had)
          if(np>0 && pp/np<std::max(kCarrierLostRatio*n0mean,0.01*I.trainPower)) lowPower=true;
        }
        // undo the slip of this symbol's window so that the channel stays continuous from symbol to symbol
        if(used!=0)
          for(int k=0;k<cfg.nc;k++) y[k]*=std::polar(1.0,-2*kPi*(double)(cfg.bin0+k)*used/kNfft);
        std::vector<cd> hp(cfg.nc,cd(0,0));
        const char goodNow=lowPower?0:1;           // (a signal is there: the test of the pilots against two symbols ago fails for two symbols after a step, which is what this is for)
        for(int k=0;k<cfg.nc;k++) if(isPilot(cfg,j,k)) hp[k]=y[k]/std::polar(cfg.pilotAmp,pilotPhase(j,k));
        {
          // A tone, such as the FSK ID that follows a picture, is loud on many carriers, and by power alone it passes for a signal. What the
          // pilots of a signal do is keep their phase: the channel moves slowly, so every pilot has nearly the phase it had two symbols ago
          // (the same comb), the sum of those steps, every pilot counting the same, is long. Pilots that are not pilots add up to about 1/sqrt(n) of it.
          double timeCoherence=1;
          if(j>=2)
            {
              cd sum(0,0); int cnt=0;
              for(int k=0;k<cfg.nc;k++)
                if(isPilot(cfg,j,k) && std::abs(hp[k])>0 && std::abs(I.Hp[j-2][k])>0) {sum+=hp[k]/std::abs(hp[k])*std::conj(I.Hp[j-2][k]/std::abs(I.Hp[j-2][k])); cnt++;}
              timeCoherence=cnt>0 ? std::abs(sum)/cnt : 0;
            }
          // A symbol of noise or of a tone passes the test of the pilots about once in a hundred, by chance, and one such symbol would put off the end
          // of the picture (and, how often it happens depends on how the bits of an FSK ID fall on the symbols, did, for a 20 s and a 25 s picture):
          // it is a signal only when it passes and at least 3 of the last 6 did.
          const bool good=!(lowPower || timeCoherence<kPilotCoherence);
          I.goodHist=(I.goodHist<<1)|(good?1u:0u);
          if(good && std::bitset<6>(I.goodHist&0x3Fu).count()>=3) {I.lowCount=0; I.lastGood=j+1;}
          else I.lowCount++;
        }
        I.psiNom.push_back(I.psiRef-2*kPi*(t1+(double)used)/kNfft);     // the signal has moved by what the window has slipped and the filter still sees
        I.Y.push_back(y);
        I.goodSym.push_back(goodNow);
        {
          double m=0,m2=0; int n=0;
          for(int k=0;k<cfg.nc;k++) if(isPilot(cfg,j,k)) {const double v=std::abs(hp[k]); m+=v; m2+=v*v; n++;}
          if(n>0 && m>0) {m/=n; m2/=n; I.spread.push_back(std::sqrt(std::max(0.0,m2-m*m))/m);}
          else I.spread.push_back(0.0);
        }
        I.Hp.push_back(hp);
        if(goodNow && j>=1 && I.pilotMatch(j-1,2,used,used)>0.8)
          for(int k=0;k<cfg.nc;k++) if(isPilot(cfg,j,k)) {I.href[k]=I.hrefSet[k] ? 0.7*I.href[k]+0.3*hp[k] : hp[k]; I.hrefSet[k]=1;}
        I.computedY++;
        progress=true;
      }
      while(decoded_<limit && decoded_<I.computedY && (decoded_+2<I.computedY || I.ended))      // (two symbols ahead: see the test for a step in the timing below)
      {
        const int j=decoded_;
        // A step in the timing of the sound (a sound card, or the USB layer of a virtual machine, that drops or repeats a millisecond to keep its
        // clock right) ruins the symbol that holds it: the carriers of that symbol are all wrong, the pilots included, and the coefficients in
        // it would be believed. Where the signal is against the window is known from the pilots of every symbol (`timing`): a step is where it
        // is at one place for the two symbols before and at another for the two after, by far more than the usual unrest. The symbol in between
        // and its neighbor (which one holds the step depends on where in the symbol it fell) are left out; the channel estimate of the
        // symbols next to them does not use their pilots. (A fade moves the timing gradually, or for a symbol: it does not pass this test.)
        if((int)I.erasedSym.size()<I.computedY) I.erasedSym.resize(I.computedY,0);
        if(j>=4 && j+2<I.computedY && !I.erasedSym[j])
        {
          const std::vector<double> &a=I.timing;
          bool ok=true;
          for(int q=j-2;q<=j+2;q++) if(!I.goodSym[q]) ok=false;
          if(ok)
          {
            std::vector<double> dd;
            for(int q=std::max(1,j-34);q<=j-2;q++) dd.push_back(std::fabs(a[q]-a[q-1]));
            double usual=0;
            if(dd.size()>=8) {std::nth_element(dd.begin(),dd.begin()+dd.size()/2,dd.end()); usual=dd[dd.size()/2];}
            const double thr=std::max(5.0,6.0*usual);
            const double before=0.5*(a[j-2]+a[j-1]),after=0.5*(a[j+1]+a[j+2]);
            if(std::fabs(a[j-1]-a[j-2])<0.5*thr && std::fabs(a[j+2]-a[j+1])<0.5*thr && std::fabs(after-before)>thr)
            {
              // A USB sound card keeps its clock right by dropping or repeating whole frames of 1 ms: a step of 12 samples (or two frames), with
              // the timing flat on both sides to a fraction of a sample. Nothing else in a channel does that (a path that takes over in a fade
              // moves the timing by any amount and not so cleanly), so this alone is enough, whatever the pilots look like: the pilot amplitudes
              // of the symbol with the step are not always far from those around it, and the data of it is wrong all the same.
              {
                const double size=std::fabs(after-before);
                if((std::fabs(size-12.0)<0.9 || std::fabs(size-24.0)<1.5) && std::fabs(a[j-1]-a[j-2])<0.6 && std::fabs(a[j+2]-a[j+1])<0.6) I.erasedSym[j]=1;
              }
              // (the timing alone is not enough: in a fading channel the strongest path changes and the timing moves from one level to another
              // without anything being wrong with the symbols. What a step does to a symbol is make its pilots disagree across the band.)
              std::vector<double> around;
              for(int q=std::max(0,j-6);q<=j-2;q++) around.push_back(I.spread[q]);
              around.push_back(I.spread[j+2]);
              std::nth_element(around.begin(),around.begin()+around.size()/2,around.end());
              const double usualSpread=around[around.size()/2];
              const double worst=std::max(I.spread[j-1],std::max(I.spread[j],I.spread[j+1]));
              if(worst>std::max(0.15,3.0*usualSpread)) I.erasedSym[j]=1;
            }
          }
        }
        // channel at symbol j
        std::vector<cd> Hc(cfg.nc,cd(0,0));
        std::vector<int> pk;
        for(int k=0;k<cfg.nc;k+=4)
        {
          const int par=(k%8==4)?1:0;
          cd h;
          if((j&1)==par) h=I.Hp[j][k];
          else
          {
            const bool hasPrev=j>0 && !I.erasedSym[j-1] && !I.isCut(j),hasNext=j+1<I.computedY && !I.isCut(j+1) && !(j+1<(int)I.erasedSym.size() && I.erasedSym[j+1]);
            if(hasPrev && hasNext) h=(I.Hp[j-1][k]+I.Hp[j+1][k])*0.5;
            else if(hasPrev) h=I.Hp[j-1][k];
            else h=I.Hp[j+1][k];
          }
          Hc[k]=h; pk.push_back(k);
        }
        // The channel has a steep phase ramp across the carriers (the mean delay of the paths and the early window): take it out,
        // interpolate what is left, put it back.
        const double psi=I.psiNom[j];                             // radians per carrier
        for(int k:pk) Hc[k]*=std::polar(1.0,-psi*k);
        std::vector<cd> H(cfg.nc);
        for(int k=0;k<cfg.nc;k++)
        {
          if(k<=pk.front()) H[k]=Hc[pk.front()];
          else if(k>=pk.back()) H[k]=Hc[pk.back()];
          else
          {
            const int a=(k/4)*4,b=a+4;
            const double w=(double)(k-a)/4.0;
            H[k]=Hc[a]*(1-w)+Hc[b]*w;
          }
          H[k]*=std::polar(1.0,psi*k);
        }
        double hm=0;
        for(int k=0;k<cfg.nc;k++) hm+=std::abs(H[k]);
        hm/=cfg.nc;
        std::vector<int> idx(nslots);
        std::vector<double> inc(nslots);
        I.sch->next(idx.data(),inc.data());
        if(I.erasedSym[j]) {erased_++; decoded_++; progress=true; continue;}
        const double nf=I.noiseFactor(j,n0mean);
        const std::vector<int> perm=permutation(j,dps),dc=dataCarriers(cfg,j);
        for(int m=0;m<dps;m++)
        {
          const int k=dc[perm[m]];
          // (a channel of exactly zero, digital silence after a transmission that was recorded without noise, carries nothing: weight 0, no 0/0)
          const double ah=std::max(std::max(std::abs(H[k]),1e-3*hm),1e-12);
          const cd xh=std::abs(H[k])>1e-12 ? I.Y[j][k]/H[k]*(std::abs(H[k])/ah) : cd(0,0);
          const double sn=nf*I.n0[k]/(2*ah*ah)/(unit*unit);       // noise variance of one real value, in noise units of the schedule
          const double zv[2]={xh.real()/unit,xh.imag()/unit};
          for(int h=0;h<2;h++)
          {
            const int s=2*m+h;
            if(idx[s]<0) continue;
            const double z=zv[h]*scramble(j,s);
            const double g=std::sqrt(inc[s]/I.sch->lambda(idx[s]));
            const double zr=zv[h]*zv[h];                       // what was actually received in this slot (it is large for the strong DC of a picture with big flat areas)
            const double se=sn+gEps*(gEpsObs?std::max(inc[s],zr):inc[s]);       // the noise of the carrier plus an error in proportion to the power sent
            const double w=g/se;
            I.num[idx[s]]+=w*z;
            I.prec[idx[s]]+=g*w;
          }
        }
        decoded_++;
        progress=true;
      }
    }
    info_.symbolsAvailable=I.symbolsIn();
    return decoded_;
  }

  void Receiver::decodeSymbols(int n) {decode(n);}
  int Receiver::symbolsArrived() const {return info_.ok ? d_->symbolsIn() : 0;}
  int Receiver::windowSlip() const {return d_->slip;}
  int Receiver::jumpsFound() const {return d_->jumps;}
  bool Receiver::carrierLost() const {return info_.ok && d_->lowCount>=kCarrierLostSymbols;}
  int Receiver::signalSymbols() const {return info_.ok ? d_->lastGood : 0;}

  // ---------------------------------------------------------------------------------------------------- the picture
  Snapshot Receiver::snapshot() const
  {
    Snapshot s;
    if(!info_.ok) return s;
    s.ok=true;
    s.w=d_->cfg->w; s.h=d_->cfg->h;
    s.num=d_->num; s.prec=d_->prec;
    s.lam.resize(kNumClasses);
    for(int c=0;c<kNumClasses;c++) s.lam[c]=d_->sch->classLambda(c);
    s.symbols=decoded_;
    return s;
  }

  void estimates(const Snapshot &S,std::vector<double> &chm,std::vector<double> &vm,std::vector<double> &lamr,std::vector<double> &chat)
  {
    const int numCoef=(int)S.num.size();
    chm.assign(numCoef,0.0); vm.assign(numCoef,-1.0); lamr.assign(numCoef,0.0); chat.assign(numCoef,0.0);
    if(!S.ok) return;
    const std::vector<int> &tileKey=detail::tileKeys(S.w,S.h);
    const int nk=detail::numTileKeys(S.w,S.h);
    std::vector<double> ee(nk,0.0),nn(nk,0.0);
    for(int i=0;i<numCoef;i++)
      if(S.prec[i]>0)
      {
        chm[i]=S.num[i]/S.prec[i]; vm[i]=1.0/S.prec[i];
        const int key=tileKey[i];
        ee[key]+=chm[i]*chm[i]-vm[i]; nn[key]+=1;
      }
    const double n0=8.0;
    for(int i=0;i<numCoef;i++)
      if(S.prec[i]>0)
      {
        const int key=tileKey[i];
        const double l0=S.lam[coefClassOf(S.w,S.h,i)];
        // measured from what has been received, but never more than 4 times the profile: one wild value (noise, a bad channel estimate)
        // would otherwise raise the variance of its own tile, lose its shrinkage and drag its neighbors with it
        lamr[i]=std::min(std::max((ee[key]+n0*l0)/(nn[key]+n0),1e-3),4.0*l0);
        chat[i]=chm[i]*lamr[i]/(lamr[i]+vm[i]);
      }
  }

  static double gKappa=1.5;
  static int gTvIters=120;
  void debugSetSmooth(double kappa,int iters) {gKappa=kappa; gTvIters=iters;}

  void renderImage(const Snapshot &S,uint8_t *rgb,bool smooth,int tvIters)
  {
    if(!S.ok) return;
    if(tvIters<0) tvIters=gTvIters;
    std::vector<double> chm,vm,lamr,chat;
    estimates(S,chm,vm,lamr,chat);
    if(!smooth || tvIters<=0) {detail::synthesize(S.w,S.h,chat,rgb); return;}
    // After the Wiener step every coefficient has a value and an uncertainty (what has not been received: its prior). The picture
    // is the smoothest one that agrees with all of them: noise that is independent from block to block (flat areas show it as
    // squares) is what a smoothness measure removes, what was measured well cannot move.
    const int numCoef=(int)S.num.size();
    std::vector<double> sd(numCoef);
    for(int i=0;i<numCoef;i++)
    {
      if(vm[i]>0) sd[i]=std::sqrt(1.0/(1.0/std::max(vm[i],1e-9)+1.0/std::max(lamr[i],1e-9)));
      else sd[i]=std::sqrt(S.lam[coefClassOf(S.w,S.h,i)]);
    }
    detail::smoothDecode(S.w,S.h,chat,sd,gKappa,tvIters,rgb);
  }

  void Receiver::estimates(std::vector<double> &chm,std::vector<double> &vm,std::vector<double> &lamr,std::vector<double> &chat) const
  {
    aofdm::estimates(snapshot(),chm,vm,lamr,chat);
  }

  void Receiver::image(uint8_t *rgb,bool smooth) const
  {
    renderImage(snapshot(),rgb,smooth,-1);
  }
}
