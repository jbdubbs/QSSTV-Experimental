// Transfer function of the receive video path (issue #235): a 1900 Hz carrier frequency-modulated with a sine of frequency fm and
// +-300 Hz deviation goes through the real receive front end (dsp/downsamplefilter, dsp/filters videoFilter with the width scale
// given), and the amplitude of the demodulated tone at fm is printed relative to a 50 Hz modulation, in dB.
//
//   ./response 1.0        # the picture filter as it is (-6 dB at 600 Hz)
//   ./response 2.2        # the widest of the four tracks
//
// build.sh compiles it against the real dsp sources (no GUI, no sound card).
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "filters.h"
#include "downsamplefilter.h"

static int g_avg=1;
static bool g_step=false;

// returns the demodulated track (12 kHz) for the given audio
static std::vector<double> run(const std::vector<short> &audio,double scale)
{
  const unsigned block=DOWNSAMPLESIZE;
  downsampleFilter ds(block,true);
  videoFilter vf(RXSTRIPE,scale,g_avg);
  std::vector<double> out;
  std::vector<short> buf(block);
  for(size_t pos=0;pos+block<=audio.size();pos+=block)
    {
      for(unsigned i=0;i<block;i++) buf[i]=audio[pos+i];
      ds.downSample4(buf.data());
      vf.process(ds.filteredDataPtr());
      for(unsigned i=0;i<RXSTRIPE;i++) out.push_back(g_avg>1?vf.demodAvgPtr[i]:vf.demodPtr[i]);
    }
  return out;
}

static double amplitudeAt(double fm,double scale)
{
  const double fs=48000.,dev=300.,carrier=1900.;
  const int seconds=2;
  const size_t n=(size_t)(fs*seconds);
  std::vector<short> audio(n);
  double phase=0;
  for(size_t i=0;i<n;i++)
    {
      double f=carrier+dev*sin(2*M_PI*fm*i/fs);
      phase+=2*M_PI*f/fs;
      audio[i]=(short)lround(8000*sin(phase));
    }
  std::vector<double> out=run(audio,scale);
  // correlate with sin/cos at fm over the second half (the filters have settled), 12 kHz samples
  double sc=0,ss=0,mean=0;
  size_t a=out.size()/2;
  for(size_t i=a;i<out.size();i++) mean+=out[i];
  mean/=(out.size()-a);
  for(size_t i=a;i<out.size();i++)
    {
      double t=(double)i/12000.;
      sc+=(out[i]-mean)*cos(2*M_PI*fm*t);
      ss+=(out[i]-mean)*sin(2*M_PI*fm*t);
    }
  return 2*sqrt(sc*sc+ss*ss)/(out.size()-a);
}

// the 10-90 % rise time (ms) and overshoot (% of the step) of the demodulated tone for steps between 1500 and 2300 Hz every 50 ms
static void step(double scale)
{
  const double fs=48000.;
  std::vector<short> audio;
  double phase=0;
  for(int k=0;k<40;k++)
    for(int i=0;i<(int)(fs*0.05);i++)
      {
        phase+=2*M_PI*((k&1)?2300.:1500.)/fs;
        audio.push_back((short)lround(8000*sin(phase)));
      }
  std::vector<double> out=run(audio,scale);
  const int per=600;                 // 50 ms at 12 kHz
  // levels: mean of the last 100 samples of the low (before) and high (after) intervals
  double lo=0,hi=0;
  for(int k=10;k<38;k+=2)
    {
      for(int i=per-150;i<per-50;i++) lo+=out[(size_t)k*per+i]+0;
      for(int i=per-150;i<per-50;i++) hi+=out[(size_t)(k+1)*per+i];
    }
  lo/=28*0.5*100; hi/=28*0.5*100;
  std::vector<double> y(per*2,0.);
  for(int k=10;k<38;k+=2) for(int i=0;i<2*per;i++) y[i]+=(out[(size_t)k*per+i]-lo)/(hi-lo)/14;
  double t10=-1,t90=-1,peak=0;
  for(int i=per;i<2*per;i++)
    {
      if(t10<0 && y[i]>=0.1) t10=i;
      if(t90<0 && y[i]>=0.9) t90=i;
      if(y[i]>peak) peak=y[i];
    }
  printf("rise10-90 %.3f ms  overshoot %.1f %%  delay(50%%) ",(t90-t10)/12.,(peak-1)*100);
  for(int i=per;i<2*per;i++) if(y[i]>=0.5) {printf("%.3f ms\n",(i-per)/12.);break;}
}

int main(int argc,char **argv)
{
  double scale=argc>1?atof(argv[1]):1.0;
  if(argc>2 && atoi(argv[2])>1) g_avg=atoi(argv[2])|1;    // the averaged (Av. Phase) track
  if(argc>3) {step(scale);return 0;}
  double ref=amplitudeAt(50,scale);
  static const double fms[]={100,200,300,400,500,600,700,800,900,1000,1200,1400,1600,1800,2000};
  for(double fm:fms)
    printf("%.0f\t%.2f\n",fm,20*log10(amplitudeAt(fm,scale)/ref));
  return 0;
}
