// The same measurement as response.cpp for the real MMSSTV demodulator (sstv.cpp/fir.cpp from MMSSTV, LGPL), set up as the maintainer runs
// it: Hilbert demodulator (DemType 2), wide input band-pass, AFC off here (it only moves the centre). The harness around it (shim/, src/) is
// the one in ~/projects/qsstv-captures/2026-10-28-mmsstv-sensitivity/mmdemod; see build_mmsstv.sh. Not part of the test suite (MMSSTV is
// not in the repository).
#include "sstv.h"
#include <vector>
#include <cmath>

double SampFreq = 48000;
double SampBase = 48000;
int SampType = 0;
SYSSET sys;
extern int g_ablate;

static std::vector<double> run(const std::vector<double> &sig,int type)
{
  const double fs=48000.;
  SampFreq=SampBase=fs;
  sys.m_SampFreq=fs; sys.m_UseRxBuff=1; sys.m_TestDem=0; sys.m_Repeater=0;
  SSTVSET.m_SampFreq=fs; SSTVSET.m_TxSampFreq=fs;
  SSTVSET.InitIntervalPara(); SSTVSET.SetSampFreq(); SSTVSET.SetMode(smSCT1);
  CSSTVDEM *d=new CSSTVDEM;
  d->m_SenseLvl=1; d->SetSenseLvl();
  d->m_MSync=0; d->m_SyncRestart=0; d->m_afc=0; d->m_Type=type; d->m_fskdecode=0;
  d->SetBPF(1); d->CalcBPF();
  d->m_wBgn=0; d->m_SyncMode=0;
  d->m_Sync=1;
  std::vector<double> out(sig.size(),0.);
  long fix=(long)(fs*0.05);
  for(size_t i=0;i<sig.size();i++)
    {
      int idx=d->m_wBase+d->m_wCnt;
      d->Do(sig[i]);
      if((long)i%fix==0) d->m_lvl.Fix();
      out[i]=d->m_Buf[idx];
    }
  delete d;
  return out;
}

static void step(int type)
{
  const double fs=48000.;
  std::vector<double> sig;
  double phase=0;
  for(int k=0;k<40;k++)
    for(int i=0;i<(int)(fs*0.05);i++)
      {
        phase+=2*M_PI*((k&1)?2300.:1500.)/fs;
        sig.push_back(8000*sin(phase));
      }
  std::vector<double> out=run(sig,type);
  const int per=2400;               // 50 ms at 48 kHz
  double lo=0,hi=0;
  for(int k=10;k<38;k+=2)
    {
      for(int i=per-600;i<per-200;i++) lo+=out[(size_t)k*per+i];
      for(int i=per-600;i<per-200;i++) hi+=out[(size_t)(k+1)*per+i];
    }
  lo/=14*400; hi/=14*400;
  std::vector<double> y(per*2,0.);
  for(int k=10;k<38;k+=2) for(int i=0;i<2*per;i++) y[i]+=(out[(size_t)k*per+i]-lo)/(hi-lo)/14;
  double t10=-1,t90=-1,peak=0,t50=-1;
  for(int i=per;i<2*per;i++)
    {
      if(t10<0 && y[i]>=0.1) t10=i;
      if(t50<0 && y[i]>=0.5) t50=i;
      if(t90<0 && y[i]>=0.9) t90=i;
      if(y[i]>peak) peak=y[i];
    }
  printf("rise10-90 %.3f ms  overshoot %.1f %%  delay(50%%) %.3f ms\n",(t90-t10)/48.,(peak-1)*100,(t50-per)/48.);
}

static double amplitudeAt(double fm,int type)
{
  const double fs=48000.,dev=300.,carrier=1900.;
  const size_t n=(size_t)(fs*2);
  SampFreq=SampBase=fs;
  sys.m_SampFreq=fs; sys.m_UseRxBuff=1; sys.m_TestDem=0; sys.m_Repeater=0;
  SSTVSET.m_SampFreq=fs; SSTVSET.m_TxSampFreq=fs;
  SSTVSET.InitIntervalPara(); SSTVSET.SetSampFreq(); SSTVSET.SetMode(smSCT1);
  CSSTVDEM *d=new CSSTVDEM;
  d->m_SenseLvl=1; d->SetSenseLvl();
  d->m_MSync=0; d->m_SyncRestart=0; d->m_afc=0; d->m_Type=type; d->m_fskdecode=0;
  d->SetBPF(1); d->CalcBPF();
  d->m_wBgn=0; d->m_SyncMode=0;
  d->m_Sync=1;                       // as if a picture were being received: every sample lands in m_Buf
  std::vector<double> out(n,0.);
  double phase=0;
  long fix=(long)(fs*0.05);
  for(size_t i=0;i<n;i++)
    {
      double f=carrier+dev*sin(2*M_PI*fm*i/fs);
      phase+=2*M_PI*f/fs;
      int idx=d->m_wBase+d->m_wCnt;
      d->Do(8000*sin(phase));
      if((long)i%fix==0) d->m_lvl.Fix();
      out[i]=d->m_Buf[idx];
    }
  delete d;
  size_t a=n/2;
  double sc=0,ss=0,mean=0;
  for(size_t i=a;i<n;i++) mean+=out[i];
  mean/=(n-a);
  for(size_t i=a;i<n;i++)
    {
      double t=i/fs;
      sc+=(out[i]-mean)*cos(2*M_PI*fm*t);
      ss+=(out[i]-mean)*sin(2*M_PI*fm*t);
    }
  return 2*sqrt(sc*sc+ss*ss)/(n-a);
}

int main(int argc,char **argv)
{
  int type=argc>1?atoi(argv[1]):2;        // 0 PLL, 1 zero crossing, 2 Hilbert
  if(argc>2) {step(type);return 0;}
  double ref=amplitudeAt(50,type);
  static const double fms[]={100,200,300,400,500,600,700,800,900,1000,1200,1400,1600,1800,2000};
  for(double fm:fms) printf("%.0f\t%.2f\n",fm,20*log10(amplitudeAt(fm,type)/ref));
  return 0;
}
