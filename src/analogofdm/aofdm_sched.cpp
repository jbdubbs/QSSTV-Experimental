// The configurations and the scheduler of the analog OFDM modes. See aofdm.h.
//
// This file has to give the same numbers on every machine (the transmitter and the receiver both run the scheduler and have to
// agree on which coefficient is in which slot). It uses only + - * / and sqrt on doubles; build it with -ffp-contract=off
// (GCC fuses a*b+c on ARM by default, which changes the last bit).
#include "aofdm.h"
#include "aofdm_profile.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace aofdm
{
  // JB31, for SSB and for the audio of an FM radio alike (an FM radio with 104 carriers instead of 96 gained 0.1 to 0.25 dB at best, and
  // would need a wider receive filter than the program's 2.8 kHz). The VIS code is an extended code (low byte 0x23, as MR, MP and ML);
  // the high byte 0x19: the family nibble 1 is not used by any other mode (MP 2, MR 4, ML 8; checked on 2026-12-22 against the SSTV
  // Handbook's table of modes and this program's own; not against the source of MMSSTV or other programs). JB124 has 0x1A23, same family.
  static Config kJb31={"JB31",96,12,15.0,6.0,0x1923,1.6,320,240,kProfile};
  // The same modem for a picture of 640x496, the size of PD120 (VIS 0x1A23): the carriers, the symbols, the clipping, the pilots and the
  // way the energy is shared out are those of JB31; the picture has 4.13 times as many coefficients, so for as good a picture it takes
  // about four times as long. Its own power profile: the statistics of the coefficients of a picture of that size.
  static Config kJb124={"JB124",96,12,15.0,6.0,0x1A23,1.6,640,496,kProfileHd};

  const Config &jb31Config() {return kJb31;}
  const Config &jb124Config() {return kJb124;}
  const Config *configForVis(uint32_t code)
  {
    if(code==kJb31.visCode) return &kJb31;
    if(code==kJb124.visCode) return &kJb124;
    return nullptr;
  }

  void debugSetDesignSnr(double db) {kJb31.designSnrDb=kJb124.designSnrDb=db;}

  double Config::snrC() const
  {
    const double dps=dataCarriers();
    const double m=(dps+(nc-dps)*pilotAmp*pilotAmp)/nc;      // mean power of a carrier, pilots included
    return std::pow(10.0,designSnrDb/10.0)/(m*std::pow(10.0,clipDb/10.0));
  }
  double Config::unit() const {return std::sqrt(0.5/snrC());}

  Scheduler::Scheduler(const Config &cfg,const float *profile)
  {
    if(!profile) profile=cfg.profile;
    w_=cfg.w; h_=cfg.h;
    const int numCoef=cfg.numCoef();
    slots_=cfg.numSlots();
    es_=cfg.snrC()*slots_;
    done_=0;
    lam_.resize(kNumClasses);
    for(int c=0;c<kNumClasses;c++) lam_[c]=std::max((double)profile[c],1e-3);
    q_.assign(numCoef,0.0);
    m_.resize(numCoef);
    tie_.resize(numCoef);
    order_.resize(numCoef);
    std::iota(order_.begin(),order_.end(),0);
    for(int i=0;i<numCoef;i++)
    {
      const uint32_t hh=((uint32_t)i)*2654435761u;
      tie_[i]=1.0+1e-6*(double)(hh>>8)/16777216.0;       // spreads the choice among equal coefficients over the picture
      m_[i]=lam_[coefClassOf(w_,h_,i)]*tie_[i];
    }
    // order_ is a heap of all the coefficients, the one with the largest gain (the smaller index among equals) on top: a symbol takes the K on
    // top and puts them back when their gain has changed, which costs K log N instead of N (4 ms a symbol saved at 640x496)
    std::make_heap(order_.begin(),order_.end(),[this](int a,int b) {return m_[a]<m_[b] || (m_[a]==m_[b] && a>b);});
  }

  void Scheduler::next(int *idx,double *inc)
  {
    const int K=slots_;
    auto lower=[this](int a,int b) {return m_[a]<m_[b] || (m_[a]==m_[b] && a>b);};     // a has the lower priority (a strict total order)
    const size_t N=order_.size();
    for(int k=0;k<K;k++) std::pop_heap(order_.begin(),order_.begin()+(N-k),lower);      // the K of the largest gain end up at the back
    std::vector<int> sel(order_.end()-K,order_.end());
    std::sort(sel.begin(),sel.end());
    std::vector<double> ls(K),qs(K),w(K);
    double hi=0;
    for(int s=0;s<K;s++)
    {
      ls[s]=lam_[coefClassOf(w_,h_,sel[s])];
      qs[s]=q_[sel[s]];
      hi=std::max(hi,m_[sel[s]]);
    }
    double lo=1e-12;
    for(int it=0;it<60;it++)
    {
      const double mu=std::sqrt(lo*hi);
      double sum=0;
      for(int s=0;s<K;s++) sum+=std::max(0.0,std::sqrt(ls[s]/mu)-1.0-qs[s]);
      if(sum>es_) lo=mu; else hi=mu;
    }
    double total=0;
    for(int s=0;s<K;s++)
    {
      w[s]=std::max(0.0,std::sqrt(ls[s]/hi)-1.0-qs[s]);
      total+=w[s];
    }
    if(total>0)
    {
      const double f=es_/total;
      for(int s=0;s<K;s++) w[s]*=f;
    }
    int n=0;
    for(int s=0;s<K;s++)
    {
      const int i=sel[s];
      if(w[s]>1e-9) {idx[n]=i; inc[n]=w[s]; n++;}
      q_[i]+=w[s];
      const double p=1.0+q_[i];
      m_[i]=ls[s]/(p*p)*tie_[i];
    }
    for(int k=0;k<K;k++) std::push_heap(order_.begin(),order_.begin()+(N-K)+k+1,lower);     // back they go, with their new gain
    for(;n<K;n++) {idx[n]=-1; inc[n]=0;}
    done_++;
  }

  uint32_t scheduleChecksum(const Config &cfg,int symbols)
  {
    Scheduler sch(cfg);
    std::vector<int> idx(sch.numSlots());
    std::vector<double> inc(sch.numSlots());
    uint32_t h=2166136261u;
    auto mix=[&h](uint32_t v) {for(int b=0;b<4;b++) {h^=(v>>(8*b))&0xFF; h*=16777619u;}};
    for(int j=0;j<symbols;j++)
    {
      sch.next(idx.data(),inc.data());
      for(int s=0;s<sch.numSlots();s++) {mix((uint32_t)idx[s]); mix((uint32_t)(int64_t)std::llround(inc[s]*1000.0));}
    }
    return h;
  }
}
