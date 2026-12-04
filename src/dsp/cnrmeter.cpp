#include "cnrmeter.h"

#include <algorithm>
#include <cmath>

namespace
{
/** windowed-sinc band pass (Hamming), real, unit gain at the centre of the band */
std::vector<double> bandPass(int n,double f1,double f2,double fs)
{
  std::vector<double> h(n);
  const double c=(n-1)/2.0,bw=(f2-f1)/2/fs,fc=(f1+f2)/2/fs;
  for(int i=0;i<n;i++)
    {
      const double x=i-c;
      const double lp=x==0?2*bw:sin(2*M_PI*bw*x)/(M_PI*x);
      h[i]=2*lp*cos(2*M_PI*fc*x)*(0.54-0.46*cos(2*M_PI*i/(n-1)));
    }
  // unit gain at the centre frequency
  double re=0,im=0;
  for(int i=0;i<n;i++) {re+=h[i]*cos(2*M_PI*fc*i); im-=h[i]*sin(2*M_PI*fc*i);}
  const double g=sqrt(re*re+im*im);
  for(double &v:h) v/=g;
  return h;
}
double sumSq(const std::vector<double> &h) {double s=0; for(double v:h) s+=v*v; return s;}
}

cnrMeter::cnrMeter(double rate,const double *videoTaps,int nVideoTaps,double videoGain):fs(rate)
{
  videoDelay=(nVideoTaps-1)/2;
  const int n=((int)(fs*0.005))|1;          // 5 ms band filters
  bandLow=bandPass(n,500,1000,fs);
  bandHigh=bandPass(n,2400,2700,fs);
  // White noise of variance s2 in: a real filter g gives s2*sum(g^2); the picture filter mixes to its centre (|e^jwt| = 1) and low-passes with
  // h/gain, complex, so s2*sum((h/gain)^2). Noise power in the picture band = band power * that ratio.
  double sv=0;
  for(int i=0;i<nVideoTaps;i++) sv+=(videoTaps[i]/videoGain)*(videoTaps[i]/videoGain);
  scaleLow=sv/sumSq(bandLow);
  scaleHigh=sv/sumSq(bandHigh);
  floorPow=sv/12;
  half=std::max(1,(int)(fs*0.005));          // averages over 10 ms
  reset();
}

void cnrMeter::reset()
{
  histAudio.assign(bandLow.size(),0.0);
  const int bandDelay=(int)(bandLow.size()-1)/2;
  noiseDelay.assign(std::max(0,videoDelay-bandDelay),0.0);
  sigHist.assign(half,0.0);
  noiseHist.assign(half,0.0);
}

void cnrMeter::process(const double *audio,const double *sigPower,unsigned short *conf,int n)
{
  const int nb=(int)bandLow.size();
  // noise power per sample: the smaller of the two bands, scaled to the picture band
  std::vector<double> x(histAudio);
  x.insert(x.end(),audio,audio+n);
  std::vector<double> noise(n);
  for(int i=0;i<n;i++)
    {
      double a=0,b=0;
      const double *s=&x[i+1];               // x[i+1 .. i+nb] ends with audio[i]
      for(int k=0;k<nb;k++) {a+=bandLow[k]*s[k]; b+=bandHigh[k]*s[k];}
      noise[i]=std::min(a*a*scaleLow,b*b*scaleHigh);
    }
  histAudio.assign(x.end()-nb,x.end());
  // delay it to the picture filter's output
  std::vector<double> nd(noiseDelay);
  nd.insert(nd.end(),noise.begin(),noise.end());
  const int D=(int)noiseDelay.size();
  noiseDelay.assign(nd.end()-D,nd.end());
  // averages over +-half samples (the last half of the stripe has no samples after it yet: what there is), CNR, confidence
  std::vector<double> sg(sigHist),ns(noiseHist);
  sg.insert(sg.end(),sigPower,sigPower+n);
  ns.insert(ns.end(),nd.begin(),nd.begin()+n);
  // prefix sums
  const int m=(int)sg.size();
  std::vector<double> ps(m+1,0.0),pn(m+1,0.0);
  for(int i=0;i<m;i++) {ps[i+1]=ps[i]+sg[i]; pn[i+1]=pn[i]+ns[i];}
  for(int i=0;i<n;i++)
    {
      const int c=i+half;                        // index of sample i in sg/ns
      const int a=std::max(0,c-half),b=std::min(m,c+half+1);
      const double s=ps[b]-ps[a],q=pn[b]-pn[a]+(b-a)*floorPow;
      double cnr=s/q-1;
      if(cnr<1e-3) cnr=1e-3;
      const double db=10*log10(cnr);
      const double v=std::min(1.0,std::max(0.0,db/20.0));
      conf[i]=(unsigned short)lrint(v*255);
    }
  sigHist.assign(sg.end()-half,sg.end());
  noiseHist.assign(ns.end()-half,ns.end());
}
