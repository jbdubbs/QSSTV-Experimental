// Test of the noise blanker (src/dsp/noiseblanker.cpp, issue #218), pure C++ (no Qt).
//  1. a clean tone (an FM tone like SSTV picture data) comes out unchanged, one block later
//  2. strong bursts of band noise on that tone are found, and what comes out is much closer to the clean tone than what went in
//  3. a burst next to a 1200 Hz tone (sync, VIS) is left as it is
//  4. noise alone (no tone, a noise-dominated envelope) is hardly ever taken for a burst
//  5. the output is the input delayed by exactly one block
//  6. a recording that is too loud (noise at full scale all the time, clipped) is not blanked wholesale
//  7. a burst that is a tone (1200 Hz, like another station's sync pulse) is not blanked: that is interference, not static
//  8. switched off (the Receive tab's check box) the audio comes out unchanged, still one block late
//  9. timing: the cost per second of audio, printed
#include "noiseblanker.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

static int fails=0;
static void check(const char *n,bool ok,const char *x=""){printf("  %s %s %s\n",ok?"ok  ":"FAIL",n,x);if(!ok)fails++;}
const int B=1024; const double FS=12000;

static std::vector<double> run(noiseBlanker &nb,const std::vector<double> &x)
{
  std::vector<double> y(x.size()+B,0.0),in(B),out(B);
  for(size_t p=0;p+B<=x.size()+B;p+=B)
    {
      for(int i=0;i<B;i++) in[i]=p+i<x.size()?x[p+i]:0.0;
      nb.process(in.data(),out.data());
      for(int i=0;i<B;i++) if(p+i>=(size_t)B) y[p+i-B]=out[i];
    }
  y.resize(x.size());
  return y;
}
static std::vector<double> tone(int n,double amp,unsigned seed,bool withSync=false)
{
  std::mt19937 r(seed); std::uniform_real_distribution<double> u(1500,2300);
  std::vector<double> x(n); double ph=0,f=1900,target=1900;
  for(int i=0;i<n;i++)
    {
      if(i%24==0) target=u(r);                    // a new "pixel" every 2 ms
      f+=(target-f)*0.08;                          // smooth, as the transmitter's filter makes it
      if(withSync && (i%2400)<60) f=1200;          // a 5 ms sync pulse every 200 ms
      ph+=2*M_PI*f/FS; x[i]=amp*cos(ph);
    }
  return x;
}
static std::vector<double> bandNoise(int n,double rms,unsigned seed)
{
  std::mt19937 r(seed); std::normal_distribution<double> g(0,1);
  std::vector<double> w(n),y(n);
  for(auto &v:w) v=g(r);
  // a crude 300-2700 Hz band: difference of two moving averages
  double a=0,b=0; double s2=0;
  for(int i=0;i<n;i++){a+=(w[i]-a)*0.75; b+=(w[i]-b)*0.12; y[i]=a-b; s2+=y[i]*y[i];}
  const double k=rms/std::sqrt(s2/n); for(auto &v:y) v*=k;
  return y;
}
int main()
{
  noiseBlanker nb(B,FS);
  char m[160];
  const int N=B*60;
  // 1 and 5
  auto x=tone(N,8000,1);
  auto y=run(nb,x);
  double mx=0; for(int i=0;i<N;i++) mx=std::max(mx,std::fabs(y[i]-x[i]));
  snprintf(m,sizeof m,"max difference %.3g, blanked %lld of %lld samples",mx,nb.blanked,nb.total);
  check("a clean tone comes out unchanged, one block later",mx==0 && nb.blanked==0,m);
  // 2
  nb.reset();
  auto q=x; std::mt19937 r(7); std::uniform_int_distribution<int> pos(B,N-2*B);
  std::vector<char> hit(N,0);
  for(int k=0;k<60;k++)
    {
      const int p=pos(r),L=12+r()%96;                 // 1 to 9 ms bursts, 5 times the tone's amplitude
      auto b=bandNoise(L,40000/1.4,k+11);
      for(int i=0;i<L;i++) {q[p+i]+=b[i]*std::sin(M_PI*i/(L-1)); hit[p+i]=1;}
    }
  y=run(nb,q);
  double eIn=0,eOut=0;
  for(int i=0;i<N;i++) if(hit[i]) {eIn+=(q[i]-x[i])*(q[i]-x[i]); eOut+=(y[i]-x[i])*(y[i]-x[i]);}
  snprintf(m,sizeof m,"error power in the bursts: %.1f dB below the input, blanked %.2f %%",10*std::log10(eIn/std::max(eOut,1e-9)),100.0*nb.blanked/nb.total);
  check("bursts on a tone are cut out and bridged (error at least 6 dB lower)",eOut*4<eIn,m);
  // 3
  nb.reset();
  auto xs=tone(N,8000,2,true); auto qs=xs;
  long long nearSync=0,changedNearSync=0;
  for(int p=2400*3+40;p<N-2*B;p+=2400)                 // a 2 ms burst just after the end of every sync pulse
    {
      auto b=bandNoise(24,40000/1.4,p);
      for(int i=0;i<24;i++) qs[p+i]+=b[i];
    }
  y=run(nb,qs);
  for(int p=2400*3+40;p<N-2*B;p+=2400) for(int i=-30;i<54;i++) {nearSync++; changedNearSync+=y[p+i]!=qs[p+i];}
  snprintf(m,sizeof m,"%lld of %lld samples round the sync pulses changed",changedNearSync,nearSync);
  check("a burst next to a 1200 Hz tone is left as it is",changedNearSync==0,m);
  // 4
  nb.reset();
  auto ns=bandNoise(N,3000,99);
  y=run(nb,ns);
  snprintf(m,sizeof m,"blanked %.3f %% of the samples",100.0*nb.blanked/nb.total);
  check("noise alone is hardly ever taken for a burst (under 0.5 %)",nb.blanked*200<nb.total,m);
  // 6
  nb.reset();
  auto loud=tone(N,20000,3); auto ln=bandNoise(N,14000,5);
  for(int i=0;i<N;i++) loud[i]=std::max(-32767.0,std::min(32767.0,loud[i]+ln[i]));
  y=run(nb,loud);
  snprintf(m,sizeof m,"blanked %.2f %% of the samples",100.0*nb.blanked/nb.total);
  check("a recording that is too loud is not blanked wholesale (under 2 %)",nb.blanked*50<nb.total,m);
  // 7
  nb.reset();
  auto tb=x;
  for(int p=3*B;p<N-3*B;p+=4000)
    for(int i=0;i<180;i++) tb[p+i]+=20000*cos(2*M_PI*1200*(p+i)/FS);      // 15 ms of 1200 Hz, 2.5 times the picture tone
  y=run(nb,tb);
  snprintf(m,sizeof m,"blanked %lld samples",nb.blanked);
  check("a burst that is a tone (1200 Hz) is not blanked",nb.blanked==0,m);
  // 8
  nb.reset(); nb.setEnabled(false);
  y=run(nb,q);
  mx=0; for(int i=0;i<N;i++) mx=std::max(mx,std::fabs(y[i]-q[i]));
  snprintf(m,sizeof m,"max difference %.3g, blanked %lld",mx,nb.blanked);
  check("switched off, bursts and all come out unchanged, one block later",mx==0 && nb.blanked==0,m);
  nb.setEnabled(true);
  // 9
  nb.reset();
  auto t0=std::chrono::steady_clock::now();
  y=run(nb,q);
  const double sec=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
  printf("  time: %.2f ms of processing per second of audio (with bursts)\n",1000*sec/(N/FS));
  printf(fails?"FAILED %d\n":"all passed\n",fails);
  return fails?1:0;
}
