// OFDM modulator and demodulator, preamble, leader/VIS detection, training symbol lock, and the progressive receiver of the
// analog OFDM modes. See aofdm.h and README.md.
#include "aofdm_internal.h"
#include <fftw3.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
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

    std::vector<cd> analytic(const std::vector<float> &x)
    {
      const int n=(int)x.size();
      const int m=niceSize(n);
      Fft fwd(m,true),bwd(m,false);
      std::vector<cd> a(m,cd(0,0)),b(m);
      for(int i=0;i<n;i++) a[i]=x[i];
      fwd.run(a.data(),b.data());
      for(int k=1;k<(m+1)/2;k++) b[k]*=2.0;
      if(m%2==0) {/* Nyquist stays */}
      for(int k=(m+2)/2;k<m;k++) b[k]=0;
      for(int k=0;k<m;k++) b[k]/=m;
      bwd.run(b.data(),a.data());
      a.resize(n);
      return a;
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
    detail::analyze(rgb,coef);
    Scheduler sch(cfg);
    Fft bwd(kNfft,false);
    const int slots=cfg.slots(),dps=cfg.dataCarriers();
    const double unit=cfg.unit();
    std::vector<int> idx(slots);
    std::vector<double> inc(slots),x(slots);
    std::vector<cd> s((size_t)nsym*kSymLen);
    for(int j=0;j<nsym;j++)
    {
      sch.next(idx.data(),inc.data());
      for(int q=0;q<slots;q++)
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
  struct Receiver::Impl
  {
    const Config *cfg=nullptr;
    std::vector<cd> ra;                   // analytic signal, shifted back by the frequency offset
    long trainStart=0;
    int nsymAvail=0;
    std::vector<double> n0;               // noise power of a carrier value, per carrier (receiver scale)
    std::unique_ptr<Fft> fwd;
    std::unique_ptr<Scheduler> sch;
    std::vector<std::vector<int>> slotIdx;
    std::vector<std::vector<double>> slotInc;
    // per symbol, as far as computed
    std::vector<std::vector<cd>> Y;       // carrier values, window slips undone
    std::vector<std::vector<cd>> Hp;      // pilot channel values
    std::vector<double> psiNom;           // phase per carrier of the channel at each symbol, in the frame of the nominal window
    int computedY=0;
    int slip=0;                           // samples the window has been moved by
    double psiRef=0;                      // phase per carrier of the channel at the training symbols (mean delay + the early window)
    double tauFilt=0;                     // slow estimate of how far the signal has moved against the window since then (samples)
    // accumulated observations of the coefficients
    std::vector<double> num,prec;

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
  };

  Receiver::Receiver():d_(new Impl) {}
  Receiver::~Receiver() {delete d_;}

  namespace
  {
    /** |sum x w e^{-j 2 pi f n / fs}|^2 over a Hann window of 2*half samples centerd on `center` */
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
  }

  bool Receiver::acquire(const std::vector<float> &audio)
  {
    Impl &I=*d_;
    info_=AcqInfo();
    decoded_=0;
    const long N=(long)audio.size();
    if(N<kFs*2) {info_.failure="recording too short"; return false;}

    // ---- 1. the 1900 Hz leader: a tone far above the noise, found in 200 ms frames, for at least 80 ms
    const int FL=2400,HOP=240,NF=8192;
    Fft ffr(NF,true);
    std::vector<cd> fin(NF),fout(NF);
    std::vector<double> win(FL);
    for(int n=0;n<FL;n++) win[n]=0.5-0.5*std::cos(2*kPi*(n+0.5)/FL);
    const int kLo=(int)(300.0*NF/kFs),kHi=(int)(3300.0*NF/kFs),tLo=(int)(1750.0*NF/kFs),tHi=(int)(2050.0*NF/kFs);
    std::vector<double> pw(NF/2),med;
    long runStart=-1;
    int runLen=0;
    std::vector<double> runF;
    double lastF=0;
    for(long pos=0;pos+FL<=N;pos+=HOP)
    {
      for(int n=0;n<FL;n++) fin[n]=audio[pos+n]*win[n];
      for(int n=FL;n<NF;n++) fin[n]=0;
      ffr.run(fin.data(),fout.data());
      for(int k=0;k<NF/2;k++) pw[k]=std::norm(fout[k]);
      int kp=tLo;
      for(int k=tLo;k<=tHi;k++) if(pw[k]>pw[kp]) kp=k;
      med.assign(pw.begin()+kLo,pw.begin()+kHi);
      std::nth_element(med.begin(),med.begin()+med.size()/2,med.end());
      const double ratio=pw[kp]/(med[med.size()/2]+1e-30);
      bool hit=ratio>100.0;
      double f=0;
      if(hit)
      {
        const double a=std::log(pw[kp-1]+1e-30),b=std::log(pw[kp]+1e-30),c=std::log(pw[kp+1]+1e-30);
        const double den=a-2*b+c;
        f=(kp+((den!=0)?0.5*(a-c)/den:0.0))*(double)kFs/NF;
        // the tone has to be there all through the frame (not just the end of a tone that has started or is about to stop)
        double e[3];
        for(int q=0;q<3;q++) e[q]=toneEnergy(audio,pos+FL/6+q*(FL/3),f,FL/6);
        const double emax=std::max(e[0],std::max(e[1],e[2])),emin=std::min(e[0],std::min(e[1],e[2]));
        if(emin<0.1*emax) hit=false;
      }
      if(hit)
      {
        if(runLen>0 && std::fabs(f-lastF)>6.0) {runLen=0; runF.clear(); runStart=-1;}
      }
      if(hit)
      {
        if(runLen==0) runStart=pos;
        runLen++; runF.push_back(f); lastF=f;
      }
      else
      {
        if(runLen>=4) break;
        runLen=0; runF.clear(); runStart=-1;
      }
    }
    if(runLen<4) {info_.failure="no 1900 Hz leader found"; return false;}
    std::sort(runF.begin(),runF.end());
    info_.leaderHz=runF[runF.size()/2];
    const double delta=info_.leaderHz-1900.0;
    info_.freqOffsetHz=delta;

    // ---- 2. the end of the leader: where the start bit (1200 Hz) takes over from the 1900 Hz tone. Found at 1 ms steps
    //         with 10 ms windows, at the shifted frequencies. A start bit has to last 24 ms (the break between the two leaders is 10).
    const int step=12,half=60;
    long edge=-1;
    {
      const long from=runStart+(long)(0.20*kFs),to=std::min(runStart+(long)(1.00*kFs),N-kFs/10);
      bool inLeader=false;
      long lead=0;
      std::vector<double> dv;
      long t0=from;
      for(long t=from;t<to;t+=step)
      {
        const double e19=toneEnergy(audio,t,1900+delta,half),e12=toneEnergy(audio,t,1200+delta,half);
        dv.push_back((e19-e12)/(e19+e12+1e-30));
      }
      for(size_t i=0;i<dv.size();i++)
      {
        if(dv[i]>0.5) lead++; else if(dv[i]<0.0) lead=lead; else {}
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
    if(edge<0) {info_.failure="no start bit after the leader"; return false;}

    // ---- 3. the 16 bits of the code and the stop bit
    uint32_t code=0;
    for(int i=0;i<16;i++)
    {
      const long c=edge+(long)std::lround((0.030*(1+i)+0.015)*kFs);
      const double e11=toneEnergy(audio,c,1100+delta,120),e13=toneEnergy(audio,c,1300+delta,120);
      if(e11>e13) code|=1u<<i;
    }
    {
      const long c=edge+(long)std::lround((0.030*17+0.015)*kFs);
      const double e12=toneEnergy(audio,c,1200+delta,120),e11=toneEnergy(audio,c,1100+delta,120),e13=toneEnergy(audio,c,1300+delta,120);
      if(!(e12>e11 && e12>e13)) {info_.failure="no stop bit"; return false;}
    }
    info_.visCode=code;
    I.cfg=configForVis(code);
    info_.cfg=I.cfg;
    if(!I.cfg) {info_.failure="VIS code is not an analog OFDM mode"; return false;}
    const Config &cfg=*I.cfg;
    const long visEnd=edge+(long)std::lround(0.030*18*kFs);
    info_.visEndSec=(double)visEnd/kFs;

    // ---- 4. analytic signal, shifted back
    I.ra=analytic(audio);
    {
      const cd rot=std::polar(1.0,-2*kPi*delta/kFs);
      cd cur(1,0);
      for(long n=0;n<N;n++) {I.ra[n]*=cur; cur*=rot; if((n&1023)==1023) cur/=std::abs(cur);}
    }

    // ---- 5. the training symbols: correlation with the known chirp, around where the VIS code says
    I.fwd.reset(new Fft(kNfft,true));
    Fft bwd(kNfft,false);
    const std::vector<cd> tr=trainingSymbol(cfg,bwd);
    const int R=kSymLen*2;                       // +-90 ms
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
      if(M[best]<5.0*tmp[tmp.size()/2]) {info_.failure="training symbols not found"; return false;}
    }
    // an earlier path of nearly the same strength: the window has to start before the first echo
    int pick=best;
    for(int i=std::max(0,best-3*kCp/2);i<best-1;i++)
      if(M[i]>=0.5*M[best] && M[i]>=M[i-(i>0)] && M[i]>=M[i+1]) {pick=i; break;}
    I.trainStart=visEnd-R+pick;
    info_.trainStartSec=(double)I.trainStart/kFs;

    // ---- 6. the two training symbols give the frequency offset left over and the noise of every carrier
    {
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
        const cd rot=std::polar(1.0,-2*kPi*fres/kFs);
        cd cur(1,0);
        for(size_t n=0;n<I.ra.size();n++) {I.ra[n]*=cur; cur*=rot; if((n&1023)==1023) cur/=std::abs(cur);}
        info_.freqOffsetHz+=fres;
        I.carriers(I.trainStart+kCp-kBackoff,a);
        I.carriers(I.trainStart+kSymLen+kCp-kBackoff,b);
      }
      {
        cd acc(0,0);
        std::vector<cd> h0(cfg.nc);
        for(int k=0;k<cfg.nc;k++) h0[k]=(a[k]+b[k])*0.5*std::polar(1.0,-kPi*(double)k*k/cfg.nc);
        for(int k=0;k+1<cfg.nc;k++) acc+=h0[k+1]*std::conj(h0[k]);
        I.psiRef=std::arg(acc);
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
    }

    // ---- 7. what is there to decode
    const long first=I.windowStart(0);
    I.nsymAvail=(int)std::max(0L,((long)I.ra.size()-first-kNfft)/kSymLen+1);
    info_.symbolsAvailable=I.nsymAvail;
    I.sch.reset(new Scheduler(cfg));
    I.num.assign(kNumCoef,0.0);
    I.prec.assign(kNumCoef,0.0);
    I.Y.clear(); I.Hp.clear(); I.psiNom.clear(); I.slotIdx.clear(); I.slotInc.clear();
    I.computedY=0; I.slip=0; I.tauFilt=0;
    info_.ok=true;
    return true;
  }

  void Receiver::decodeSymbols(int n)
  {
    Impl &I=*d_;
    if(!info_.ok) return;
    const Config &cfg=*I.cfg;
    n=std::min(n,I.nsymAvail);
    const int dps=cfg.dataCarriers(),slots=cfg.slots();
    const double unit=cfg.unit();
    // carrier values (one symbol ahead: the channel at a symbol uses the pilots of both neighbours)
    const int need=std::min(n+1,I.nsymAvail);
    while(I.computedY<need)
    {
      const int j=I.computedY;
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
        I.tauFilt=0.97*I.tauFilt+0.03*dtau;
        t1=I.tauFilt;
        if(std::fabs(I.tauFilt)>=4.0)
        {
          const int sl=(int)std::lround(I.tauFilt);
          I.slip+=sl; I.tauFilt-=sl;
        }
      }
      // undo the slip of this symbol's window so that the channel stays continuous from symbol to symbol
      if(used!=0)
        for(int k=0;k<cfg.nc;k++) y[k]*=std::polar(1.0,-2*kPi*(double)(cfg.bin0+k)*used/kNfft);
      std::vector<cd> hp(cfg.nc,cd(0,0));
      for(int k=0;k<cfg.nc;k++) if(isPilot(cfg,j,k)) hp[k]=y[k]/std::polar(cfg.pilotAmp,pilotPhase(j,k));
      I.psiNom.push_back(I.psiRef-2*kPi*(t1+(double)used)/kNfft);     // the signal has moved by what the window has slipped and the filter still sees
      I.Y.push_back(y);
      I.Hp.push_back(hp);
      I.computedY++;
    }
    (void)dps;
    while(decoded_<n)
    {
      const int j=decoded_;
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
          const bool hasPrev=j>0,hasNext=j+1<I.computedY;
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
      std::vector<int> idx(slots);
      std::vector<double> inc(slots);
      I.sch->next(idx.data(),inc.data());
      const std::vector<int> perm=permutation(j,dps),dc=dataCarriers(cfg,j);
      for(int m=0;m<dps;m++)
      {
        const int k=dc[perm[m]];
        const double ah=std::max(std::abs(H[k]),1e-3*hm);
        const cd xh=I.Y[j][k]/H[k]*(std::abs(H[k])/ah);
        const double sn=I.n0[k]/(2*ah*ah)/(unit*unit);       // noise variance of one real value, in noise units of the schedule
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
    }
  }

  int Receiver::windowSlip() const {return d_->slip;}

  void Receiver::estimates(std::vector<double> &chm,std::vector<double> &vm,std::vector<double> &lamr,std::vector<double> &chat) const
  {
    const Impl &I=*d_;
    chm.assign(kNumCoef,0.0); vm.assign(kNumCoef,-1.0); lamr.assign(kNumCoef,0.0); chat.assign(kNumCoef,0.0);
    if(!info_.ok) return;
    const int nk=detail::numTileKeys();
    std::vector<double> ee(nk,0.0),nn(nk,0.0);
    for(int i=0;i<kNumCoef;i++)
      if(I.prec[i]>0)
      {
        chm[i]=I.num[i]/I.prec[i]; vm[i]=1.0/I.prec[i];
        const int key=detail::tileKey(i);
        ee[key]+=chm[i]*chm[i]-vm[i]; nn[key]+=1;
      }
    const double n0=8.0;
    for(int i=0;i<kNumCoef;i++)
      if(I.prec[i]>0)
      {
        const int key=detail::tileKey(i);
        const double l0=I.sch->lambda(i);
        // measured from what has been received, but never more than 4 times the profile: one wild value (noise, a bad channel estimate)
        // would otherwise raise the variance of its own tile, lose its shrinkage and drag its neighbours with it
        lamr[i]=std::min(std::max((ee[key]+n0*l0)/(nn[key]+n0),1e-3),4.0*l0);
        chat[i]=chm[i]*lamr[i]/(lamr[i]+vm[i]);
      }
  }

  static double gKappa=1.5;
  static int gTvIters=120;
  void debugSetSmooth(double kappa,int iters) {gKappa=kappa; gTvIters=iters;}

  void Receiver::image(uint8_t *rgb,bool smooth) const
  {
    std::vector<double> chm,vm,lamr,chat;
    if(!info_.ok) {std::fill(rgb,rgb+kW*kH*3,128); return;}
    estimates(chm,vm,lamr,chat);
    if(!smooth || gTvIters<=0) {detail::synthesize(chat,rgb); return;}
    // After the Wiener step every coefficient has a value and an uncertainty (what has not been received: its prior). The picture
    // is the smoothest one that agrees with all of them: noise that is independent from block to block (flat areas show it as
    // squares) is what a smoothness measure removes, what was measured well cannot move.
    std::vector<double> sd(kNumCoef);
    for(int i=0;i<kNumCoef;i++)
    {
      if(vm[i]>0) sd[i]=std::sqrt(1.0/(1.0/std::max(vm[i],1e-9)+1.0/std::max(lamr[i],1e-9)));
      else sd[i]=std::sqrt(d_->sch->lambda(i));
    }
    detail::smoothDecode(chat,sd,gKappa,gTvIters,rgb);
  }
}
