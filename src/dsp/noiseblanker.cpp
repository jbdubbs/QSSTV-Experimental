#include "noiseblanker.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
const double FC=1900;           // the centre of the SSTV tones

/** windowed-sinc low pass (Hamming), as scipy.signal.firwin(n, cutoff) */
std::vector<double> lowPass(int n,double cutoff,double fs)
{
  std::vector<double> h(n);
  const double c=(n-1)/2.0,f=cutoff/fs;
  double sum=0;
  for(int i=0;i<n;i++)
    {
      const double x=i-c;
      const double s=x==0?2*f:sin(2*M_PI*f*x)/(M_PI*x);
      h[i]=s*(0.54-0.46*cos(2*M_PI*i/(n-1)));
      sum+=h[i];
    }
  for(double &v:h) v/=sum;
  return h;
}

double percentile(std::vector<double> v,double q)
{
  if(v.empty()) return 0;
  size_t k=(size_t)(q*(v.size()-1));
  std::nth_element(v.begin(),v.begin()+k,v.end());
  return v[k];
}
}

noiseBlanker::noiseBlanker(int block,double rate,double fs_):B(block),fs(rate),fullScale(fs_)
{
  const int n=((int)(fs*0.002))|1;          // 2 ms
  lpEnv=lowPass(n,900,fs);                   // 900-2700 Hz around 1800
  lpNarrow=lowPass(n,700,fs);                // the picture tones, for the bridges
  lpWide=lowPass(n,1000,fs);                 // down to 900 Hz, to recognize the VIS and sync tones
  makeMixer(mixEnv,1800);
  makeMixer(mixFC,FC);
  reset();
}

void noiseBlanker::makeMixer(Mixer &m,double fc)
{
  m.fc=fc;
  m.t.clear();
  for(int L=1;L<=4000;L++)
    {
      const double cycles=fc*L/fs;
      if(fabs(cycles-std::round(cycles))<1e-9)
        {
          for(int j=0;j<L;j++) {const double ph=-2*M_PI*fc*j/fs; m.t.emplace_back(cos(ph),sin(ph));}
          return;
        }
    }
  // no short period (an odd sample rate): base() computes the mixer itself
}

void noiseBlanker::reset()
{
  win.assign(3*B,0.0);
  done.assign(3*B,0);
  made.assign(3*B,0);
  outBridged.assign(B,0);
  envRaw.assign(3*B,0.0);
  calls=0;
  blanked=total=0;
}

/** complex baseband around the mixer's frequency at sample i of y, zero phase (the filter is centred on i); outside the window the signal is 0 */
std::complex<double> noiseBlanker::base(const std::vector<double> &y,const std::vector<double> &h,const Mixer &m,int i) const
{
  const int n=(int)h.size(),c=n/2,N=(int)y.size();
  const int L=(int)m.t.size();
  std::complex<double> acc(0,0);
  const int k0=std::max(0,c-i),k1=std::min(n,N-i+c);
  if(L>0)
    {
      int idx=(i+k0-c)%L;
      for(int k=k0;k<k1;k++)
        {
          acc+=(h[k]*y[i+k-c])*m.t[idx];
          if(++idx==L) idx=0;
        }
    }
  else
    for(int k=k0;k<k1;k++)
      {
        const int j=i+k-c;
        const double ph=-2*M_PI*m.fc*j/fs;
        acc+=h[k]*y[j]*std::complex<double>(cos(ph),sin(ph));
      }
  return acc;
}

/** frequency (Hz) of y over samples a..b: the angle of the summed products of neighbouring baseband samples */
double noiseBlanker::freqAround(const std::vector<double> &y,const std::vector<double> &h,int a,int b) const
{
  a=std::max(a,1); b=std::min(b,(int)y.size()-1);
  if(b-a<2) return 0;
  std::complex<double> acc(0,0),prev=base(y,h,mixFC,a);
  for(int i=a+1;i<=b;i++)
    {
      const std::complex<double> z=base(y,h,mixFC,i);
      acc+=z*std::conj(prev);
      prev=z;
    }
  return FC+std::arg(acc)*fs/(2*M_PI);
}

void noiseBlanker::process(const double *in,double *out)
{
  // shift the window by one block, the new block at the end
  memmove(win.data(),win.data()+B,2*B*sizeof(double));
  memmove(done.data(),done.data()+B,2*B);
  memmove(made.data(),made.data()+B,2*B);
  memset(made.data()+2*B,0,B);
  memmove(envRaw.data(),envRaw.data()+B,2*B*sizeof(double));
  memcpy(win.data()+2*B,in,B*sizeof(double));
  memset(done.data()+2*B,0,B);
  calls++;
  if(calls<2 || !enabled)
    {
      if(calls<2) for(int i=0;i<B;i++) out[i]=0;
      else memcpy(out,win.data()+B,B*sizeof(double));
      memcpy(outBridged.data(),made.data()+B,B);
      if(calls>=2) total+=B;
      // the envelope of the newest block is still kept up to date, so that switching on works at once
      const int N=3*B,c=(int)lpEnv.size()/2;
      for(int i=std::max(0,2*B-c);i<N;i++) envRaw[i]=2*std::abs(base(win,lpEnv,mixEnv,i));
      return;
    }
  const int N=3*B;
  // envelope of 900-2700 Hz (x2: a real tone A cos() is A/2 in baseband; env = A as the analytic signal gives): only the new block and the
  // end of the previous one (its last samples had no samples after them yet), the rest is kept from the calls before
  {
    const int c=(int)lpEnv.size()/2;
    for(int i=std::max(0,2*B-c);i<N;i++) envRaw[i]=2*std::abs(base(win,lpEnv,mixEnv,i));
  }
  // smoothed over 0.25 ms
  std::vector<double> env(envRaw);
  {
    const int m=std::max(1,(int)(fs*0.00025));
    std::vector<double> s(N);
    double acc=0;
    for(int i=0;i<N;i++)
      {
        acc+=env[i];
        if(i>=m) acc-=env[i-m];
        s[i]=acc/std::min(i+1,m);
      }
    env=s;
  }
  // its usual level and how steady it is, over the window (256 ms at 12 kHz), from a 2 kHz grid
  std::vector<double> grid;
  const int d=std::max(1,(int)(fs/2000));
  for(int i=0;i<N;i+=d) grid.push_back(env[i]);
  const double q50=percentile(grid,0.5),q75=percentile(grid,0.75);
  const double ratio=q75/std::max(q50,1e-9);
  const double k=std::min(4.5,std::max(2.2,2.2+(ratio-1.08)/(1.41-1.08)*(4.0-2.2)));
  // bursts: above the threshold, or at full scale; at least 0.15 ms, widened by 0.5 ms either side
  std::vector<char> bad(N,0);
  const int mn=std::max(1,(int)(fs*0.00015)),g=std::max(1,(int)(fs*0.0005)),clipW=std::max(1,(int)(fs*0.0003));
  for(int i=0;i<N;)
    {
      if(env[i]>k*q50)
        {
          int e=i;
          while(e<N && env[e]>k*q50) e++;
          if(e-i>=mn) for(int j=std::max(0,i-g);j<std::min(N,e+g);j++) bad[j]=1;
          i=e;
        }
      else i++;
    }
  // a burst clipped at full scale; only where clipping is rare: in a recording that is simply too loud, the noise reaches full scale all
  // the time and that is not a burst
  int nClip=0;
  for(int i=0;i<N;i++) nClip+=fabs(win[i])>=0.97*fullScale;
  if(nClip*100<N)
    for(int i=0;i<N;i++)
      if(fabs(win[i])>=0.97*fullScale)
        for(int j=std::max(0,i-clipW-g);j<std::min(N,i+clipW+g+1);j++) bad[j]=1;
  // more than a quarter of the block to blank is not static: leave the block alone
  int nBad=0;
  for(int i=B;i<2*B;i++) nBad+=bad[i];
  if(nBad*4>B) for(int i=B;i<2*B;i++) {if(bad[i]) done[i]=1;}
  // the bursts that start in the middle block and end inside the window, not handled before
  std::vector<double> yz=win;                 // the window with every burst silenced: the signal the bridges are measured on
  for(int i=0;i<N;i++) if(bad[i]) yz[i]=0;
  const int G=std::max(2,(int)(fs*0.0012));
  for(int s=B;s<2*B;)
    {
      if(!bad[s] || done[s] || (s>0 && bad[s-1])) {s++; continue;}
      int e=s;
      while(e<N && bad[e]) e++;
      if(e+G>=N || s-G<1) {s=e; continue;}                       // runs past what we can see yet: left as it is
      for(int j=s;j<e;j++) done[j]=1;
      // next to a low tone (VIS, sync) leave the audio alone
      if(freqAround(yz,lpWide,s-G,s-1)<1400 || freqAround(yz,lpWide,e+1,e+G)<1400) {s=e; continue;}
      // a burst that is one tone (another station's sync pulse, a carrier switched on: interference, not static) is left alone too: static is
      // broadband, so over 0.5 ms its phase has moved on at random (a 2 kHz wide band forgets its phase in about that time); a tone's phase
      // moves the same way each 0.5 ms (coherence near 1)
      if(freqAround(win,lpWide,s,e-1)<1400) {s=e; continue;}       // the burst itself is at the sync / VIS tones
      if(e-s>=3*std::max(2,(int)(fs*0.0005)))
      {
        const int L=std::max(2,(int)(fs*0.0005));
        std::vector<std::complex<double>> z(e-s);
        for(int i=s;i<e;i++) z[i-s]=base(win,lpWide,mixFC,i);
        std::complex<double> acc(0,0);
        double norm=0;
        for(int i=L;i<e-s;i++) {acc+=z[i]*std::conj(z[i-L]); norm+=std::abs(z[i])*std::abs(z[i-L]);}
        if(norm>0 && std::abs(acc)>0.8*norm) {s=e; continue;}
      }
      const double f0=freqAround(yz,lpNarrow,s-G,s-1)-FC,f1=freqAround(yz,lpNarrow,e+1,e+G)-FC;
      const double ph0=std::arg(base(yz,lpNarrow,mixFC,s-1)),phE=std::arg(base(yz,lpNarrow,mixFC,e));
      const int n=e-s;
      std::vector<double> ph(n);
      double p=ph0;
      for(int t=1;t<=n;t++) {p+=2*M_PI*(f0+(f1-f0)*t/(n+1))/fs; ph[t-1]=p;}
      double r=phE-(ph[n-1]+2*M_PI*f1/fs);
      r=std::arg(std::complex<double>(cos(r),sin(r)));            // the phase still missing at the end, -pi..pi
      for(int t=1;t<=n;t++)
        {
          const double phase=ph[t-1]+r*t/(n+1);
          const int j=s+t-1;
          win[j]=q50*cos(2*M_PI*FC*j/fs+phase);
          made[j]=1;
        }
      blanked+=n;
      s=e;
    }
  total+=B;
  memcpy(out,win.data()+B,B*sizeof(double));
  memcpy(outBridged.data(),made.data()+B,B);
}
