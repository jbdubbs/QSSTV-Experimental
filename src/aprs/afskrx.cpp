#include "afskrx.h"
#include "ax25.h"

#include <cmath>
#include <cstdlib>

afskMode afskModeFor(int baud)
{
  if(baud==300) return afskMode{300,1600.0,1800.0};
  return afskMode{1200,1200.0,2200.0};
}

int afskPreambleFlags(int baud)
{
  const int bits=(int)std::floor(0.3*(baud==300?300:1200)+0.5);   // 300 ms
  return (bits+7)/8;
}

void afskRx::bank::init(double fs,int taps,double mark,double space)
{
  const double wm=2.0*M_PI*mark/fs,ws=2.0*M_PI*space/fs;
  rotMarkI=std::cos(wm);rotMarkQ=std::sin(wm);
  rotSpaceI=std::cos(ws);rotSpaceQ=std::sin(ws);
  mI.assign(2*taps,0.0);mQ.assign(2*taps,0.0);sI.assign(2*taps,0.0);sQ.assign(2*taps,0.0);
  clear();
}

void afskRx::bank::clear()
{
  markI=spaceI=1.0;markQ=spaceQ=0.0;
  std::fill(mI.begin(),mI.end(),0.0);std::fill(mQ.begin(),mQ.end(),0.0);
  std::fill(sI.begin(),sI.end(),0.0);std::fill(sQ.begin(),sQ.end(),0.0);
  rm=rs=0;
  levelMark=levelSpace=0;
}

bool afskRx::decision::mark(const bank &b) const
{
  const bool known=b.levelMark>0 && b.levelSpace>0;
  switch(type)
    {
    case RATIO:     return b.rm>=b.rs*value;
    case TILT:      return b.rm>=b.rs*(known ? b.levelMark/b.levelSpace : 1.0);
    case MARKONLY:  return known ? b.rm>=value*b.levelMark : b.rm>=b.rs;
    case SPACEONLY: return known ? !(b.rs>=value*b.levelSpace) : b.rm>=b.rs;
    }
  return false;
}

afskRx::afskRx(double sampleRate,int baud) : mode(afskModeFor(baud)), fs(sampleRate)
{
  win=(int)std::floor(fs/mode.baud+0.5);
  if(win<4) win=4;
  decimate=std::max(1,win/10);
  pllStep=(unsigned int)(4294967296.0/(fs/mode.baud/decimate));
  levelAlpha=1.0/24.0;   // 24 bits
  // the detector low-pass: root raised cosine, 2.8 bits long, roll-off 0.2
  {
    const double width=2.8,beta=0.2;
    const int taps=((int)(width*fs/mode.baud))|1;
    lowpass.assign(taps,0.0);
    double sum=0;
    for(int n=0;n<taps;n++)
      {
        const double t=(n-(taps-1)/2.0)/(fs/mode.baud);   // in bits
        double v;
        if(std::fabs(t)<1e-9) v=1.0+beta*(4.0/M_PI-1.0);
        else if(std::fabs(std::fabs(4*beta*t)-1.0)<1e-9) v=beta/std::sqrt(2.0)*((1+2/M_PI)*std::sin(M_PI/(4*beta))+(1-2/M_PI)*std::cos(M_PI/(4*beta)));
        else v=(std::sin(M_PI*t*(1-beta))+4*beta*t*std::cos(M_PI*t*(1+beta)))/(M_PI*t*(1-(4*beta*t)*(4*beta*t)));
        lowpass[n]=v;
        sum+=v;
      }
    for(double &v:lowpass) v/=sum;
  }
  // 1200 baud has a wide shift between its tones and one bank is enough; 300 baud has 200 Hz and SSB is tuned only to some tens of Hz
  const std::vector<double> offsets=mode.baud==300 ? std::vector<double>{-80.0,0.0,80.0} : std::vector<double>{0.0};
  banks.resize(offsets.size());
  for(size_t k=0;k<offsets.size();k++) banks[k].init(fs,(int)lowpass.size(),mode.markHz+offsets[k],mode.spaceHz+offsets[k]);
  badFrames=0;
  reset();
}

void afskRx::addClock(int bank,bool adaptive,decision timing,bool learns,const std::vector<decision> &slicerDecisions)
{
  clock c;
  c.bank=bank;
  c.adaptive=adaptive;
  c.timing=timing;
  c.learns=learns;
  c.pll=0;
  c.lastSign=false;
  c.score=0;
  for(const decision &d:slicerDecisions)
    {
      slicer s;
      s.how=d;
      s.lastTone=false;
      s.shift=0;
      s.ones=0;
      s.inFrame=false;
      s.curByte=s.curBits=0;
      slicers.push_back(s);
      c.slicers.push_back((int)slicers.size()-1);
    }
  clocks.push_back(c);
}

void afskRx::reset()
{
  for(bank &b:banks) b.clear();
  pos=0;
  decCount=0;
  renorm=0;
  clocks.clear();
  slicers.clear();
  /*
    What decides: the ratio of the energies as measured (TILT), even (RATIO 1) and 6 and 12 dB either way (a tilt of the audio path that
    is more than measured so far), and each detector alone (the weak tone of a very tilted path is lost in the leakage of the strong one).
    On every bank two clocks (loose, and stiffer once locked) take the timing from the measured tilt and carry all of them; and
    for every decision there are two clocks (loose, stiffer) that take their timing from that decision itself, as a path with
    a lot of tilt moves the transitions of a decision that is not its own.
  */
  const std::vector<decision> all={{decision::TILT,0},{decision::RATIO,1.0},{decision::RATIO,0.25},{decision::RATIO,4.0},
                                   {decision::RATIO,1.0/16},{decision::RATIO,16.0},{decision::MARKONLY,0.25},{decision::SPACEONLY,0.25}};
  for(size_t k=0;k<banks.size();k++)
    {
      for(int adaptive=0;adaptive<2;adaptive++)
        {
          addClock((int)k,adaptive!=0,decision{decision::TILT,0},adaptive==0,all);
          for(const decision &d:all) addClock((int)k,adaptive!=0,d,false,std::vector<decision>{d});
        }
    }
  lastFrame.clear();
  lastFrameAt=0;
  samples=0;
}

void afskRx::process(const float *audio,int count)
{
  const int taps=(int)lowpass.size();
  for(int n=0;n<count;n++)
    {
      const double x=audio[n];
      samples++;
      const bool lap=(++renorm==1024);
      if(lap) renorm=0;
      for(bank &b:banks)
        {
          // the oscillators turn by a complex multiplication (the length of the vector is put right now and then)
          double t=b.markI*b.rotMarkI-b.markQ*b.rotMarkQ;b.markQ=b.markI*b.rotMarkQ+b.markQ*b.rotMarkI;b.markI=t;
          t=b.spaceI*b.rotSpaceI-b.spaceQ*b.rotSpaceQ;b.spaceQ=b.spaceI*b.rotSpaceQ+b.spaceQ*b.rotSpaceI;b.spaceI=t;
          if(lap)
            {
              double g=1.0/std::sqrt(b.markI*b.markI+b.markQ*b.markQ);b.markI*=g;b.markQ*=g;
              g=1.0/std::sqrt(b.spaceI*b.spaceI+b.spaceQ*b.spaceQ);b.spaceI*=g;b.spaceQ*=g;
            }
          b.mI[pos]=b.mI[pos+taps]=x*b.markI;b.mQ[pos]=b.mQ[pos+taps]=x*b.markQ;
          b.sI[pos]=b.sI[pos+taps]=x*b.spaceI;b.sQ[pos]=b.sQ[pos+taps]=x*b.spaceQ;
        }
      const int newest=pos;
      if(++pos==taps) pos=0;
      if(++decCount<decimate) continue;
      decCount=0;
      for(bank &b:banks)
        {
          // the low-pass is symmetrical, so the order of the taps does not matter: the newest `taps` products are in one piece
          const double *pmi=&b.mI[newest+1],*pmq=&b.mQ[newest+1],*psi=&b.sI[newest+1],*psq=&b.sQ[newest+1];
          double a1=0,a2=0,a3=0,a4=0;
          for(int t=0;t<taps;t++)
            {
              const double w=lowpass[t];
              a1+=w*pmi[t];a2+=w*pmq[t];a3+=w*psi[t];a4+=w*psq[t];
            }
          b.rm=a1*a1+a2*a2;
          b.rs=a3*a3+a4*a4;
        }
      for(clock &ck:clocks)
        {
          bank &b=banks[ck.bank];
          const bool sign=ck.timing.mark(b);
          const int before=ck.pll;
          ck.pll=(int)((unsigned int)ck.pll+pllStep);
          if(sign!=ck.lastSign)
            {
              // where the transition came, against where it was expected (the middle of the phase range, half a bit from the last sample)
              const bool expected=std::llabs((long long)ck.pll)<(1ll<<29);
              if(expected) {if(ck.score<8) ck.score++;}
              else ck.score=std::max(0,ck.score-2);
              ck.pll=(int)((double)ck.pll*((ck.adaptive && ck.score>=4) ? 0.74 : 0.5));
              ck.lastSign=sign;
            }
          if(before>0 && ck.pll<0)
            {
              if(ck.learns)
                {
                  // at the middle of a bit the detector holds a whole bit of the tone: the level of the tone that won, not a ramp of a transition.
                  // Only a clear decision teaches (silence and noise do not).
                  const double ratio=(b.levelMark>0 && b.levelSpace>0) ? b.levelMark/b.levelSpace : 1.0;
                  if(b.rm>0 && b.rm>=b.rs*ratio*3.0) b.levelMark+=(b.rm-b.levelMark)*(b.levelMark>0 ? levelAlpha : 1.0);
                  else if(b.rs>0 && b.rs>=b.rm/ratio*3.0) b.levelSpace+=(b.rs-b.levelSpace)*(b.levelSpace>0 ? levelAlpha : 1.0);
                }
              for(int si:ck.slicers)
                {
                  slicer &sl=slicers[si];
                  const bool bit=sl.how.mark(b);   // true: mark
                  // sampled: NRZI, no change of tone is a 1
                  const bool v=(bit==sl.lastTone);
                  sl.lastTone=bit;
                  rawBit(sl,v);
                }
            }
        }
    }
}

void afskRx::rawBit(slicer &s,bool b)
{
  s.shift=(s.shift>>1)|(b?0x80u:0u);
  s.shift&=0xFF;
  if(b) s.ones++;
  else
    {
      const int was=s.ones;
      s.ones=0;
      if(was==6 && s.shift==0x7E)
        {
          frameEnd(s);    // a flag
          s.inFrame=true;
          s.frame.clear();
          s.curByte=s.curBits=0;
          return;
        }
      if(was>=7)
        {
          s.inFrame=false;   // abort
          return;
        }
      if(was==5) return;   // a stuffed zero
    }
  if(!s.inFrame) return;
  s.curByte=(s.curByte>>1)|(b?0x80:0);
  if(++s.curBits==8)
    {
      if(s.frame.size()>=330)
        {
          s.inFrame=false;   // longer than any APRS packet
          return;
        }
      s.frame.append((char)s.curByte);
      s.curBits=0;
      s.curByte=0;
    }
}

void afskRx::frameEnd(slicer &s)
{
  if(!s.inFrame) return;
  // the 0 and the six 1 bits of the closing flag are in the byte that is being filled: seven bits when the frame is a whole number of bytes
  if(s.curBits==7 && s.frame.size()>=17+2)
    {
      const QByteArray body=s.frame.left(s.frame.size()-2);
      const quint16 fcs=(quint8)s.frame.at(s.frame.size()-2)|((quint8)s.frame.at(s.frame.size()-1)<<8);
      if(ax25Crc(body)==fcs)
        {
          s.hits++;
          deliver(body);
          return;
        }
      badFrames++;
    }
}

void afskRx::deliver(const QByteArray &body)
{
  // the other slicers find the same frame within a few bits: once is enough
  if(body==lastFrame && samples-lastFrameAt<(unsigned long long)(fs*0.25)) return;
  lastFrame=body;
  lastFrameAt=samples;
  if(onFrame) onFrame(body);
}
