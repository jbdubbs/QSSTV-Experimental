// Tests of src/aprs: the CRC, the Mic-E encoder and decoder against known values and a sweep of positions, and the 1200 baud AFSK
// receiver against audio made here by a modulator that is independent of the program's (it runs at its own sample clock, with noise,
// a tone offset and a level tilt).
#include "ax25.h"
#include "mice.h"
#include "afskrx.h"

#include <QCoreApplication>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

static int failures=0;
#define CHECK(cond) do{ if(!(cond)){ printf("FAIL line %d: %s\n",__LINE__,#cond); failures++; } }while(0)

static miceInfo sample(double lat,double lon,int msg=MICE_INSERVICE)
{
  miceInfo m;
  m.source.call="W1AW";m.source.ssid=1;
  ax25Address a;ax25ParseAddress("WIDE1-1",a);m.path.append(a);
  ax25ParseAddress("WIDE2-1",a);m.path.append(a);
  m.lat=lat;m.lon=lon;m.message=msg;m.text="QSSTV-E";
  return m;
}

static bool roundTrip(const miceInfo &in,miceInfo &out)
{
  QByteArray frame;
  QString err;
  if(!miceEncode(in,frame,&err)) {printf("encode: %s\n",qPrintable(err));return false;}
  ax25Packet p;
  if(!ax25Parse(frame,p)) return false;
  return miceDecode(p,out);
}

// AFSK audio of a frame: own phase accumulator, bit timing from a clock that may be off, tones that may be offset
static std::vector<float> modulateTones(const QVector<bool> &tones,double fs,double clockError,double toneOffset,double markGain,double spaceGain,
                                        int leadSamples,int tailSamples,int baud)
{
  const afskMode md=afskModeFor(baud);
  std::vector<float> out(leadSamples,0.f);
  double phase=0,t=0;
  const double bitLen=fs/md.baud/(1.0+clockError);
  double nextBit=0;
  size_t idx=0;
  const double total=tones.size()*bitLen;
  while(t<total)
    {
      if(t>=nextBit && idx<(size_t)tones.size()) {idx++;nextBit+=bitLen;}
      const bool space=tones[idx>0?idx-1:0];
      const double f=(space?md.spaceHz:md.markHz)+toneOffset;
      phase+=2*M_PI*f/fs;
      out.push_back((float)((space?spaceGain:markGain)*std::sin(phase)));
      t+=1.0;
    }
  out.insert(out.end(),tailSamples,0.f);
  return out;
}

static std::vector<float> modulate(const QByteArray &frame,double fs,double clockError,double toneOffset,double markGain,double spaceGain,
                                   int leadSamples,int tailSamples,int baud=1200)
{
  return modulateTones(ax25Tones(frame,afskPreambleFlags(baud),3),fs,clockError,toneOffset,markGain,spaceGain,leadSamples,tailSamples,baud);
}

static int decodeAll(const std::vector<float> &audio,std::vector<QByteArray> &frames,int baud=1200)
{
  afskRx rx(12000.0,baud);
  rx.setFrameCallback([&frames](const QByteArray &f){frames.push_back(f);});
  // in stripes of 1024 like the program
  for(size_t i=0;i<audio.size();i+=1024)
    rx.process(audio.data()+i,(int)std::min<size_t>(1024,audio.size()-i));
  return (int)frames.size();
}

int main(int argc,char **argv)
{
  QCoreApplication app(argc,argv);

  // CRC-16/X.25 check value
  CHECK(ax25Crc("123456789")==0x906E);

  // Mic-E: 33 25.64 N 112 07.74 W, message M3 Returning (the APRS spec example: destination S32U*T, longitude bytes "(_f")
  {
    miceInfo m=sample(33+25.64/60.0,-(112+7.74/60.0),MICE_RETURNING);
    QByteArray frame;
    CHECK(miceEncode(m,frame,nullptr));
    ax25Packet p;
    CHECK(ax25Parse(frame,p));
    CHECK(p.destination.call=="S32UVT");
    CHECK(p.info.left(4)=="`(_f");
    CHECK(p.info.at(7)=='>' && p.info.at(8)=='/');
    CHECK(p.info.mid(9)=="QSSTV-E");
    CHECK(p.source.text()=="W1AW-1");
    CHECK(p.path.size()==2 && p.path.at(1).text()=="WIDE2-1");
    miceInfo r;
    CHECK(miceDecode(p,r));
    CHECK(std::fabs(r.lat-m.lat)<1e-4 && std::fabs(r.lon-m.lon)<1e-4);
    CHECK(r.message==MICE_RETURNING);
    CHECK(r.text=="QSSTV-E" && r.speedKnots==0 && r.courseDegrees==0);
  }
  // the spec's own bytes: destination PPPPPP and information "`(_fn\"Oj/" is 112 07.74 W, 20 knots, course 251, jeep
  {
    ax25Packet p;
    p.destination.call="PPPPPP";p.source.call="N0CALL";
    p.info=QByteArray("`(_fn\"Oj/");
    miceInfo r;
    CHECK(miceDecode(p,r));
    CHECK(std::fabs(r.lon+(112+7.74/60.0))<1e-6);
    CHECK(r.speedKnots==20 && r.courseDegrees==251 && r.symbolCode=='j' && r.symbolTable=='/');
    CHECK(r.message==MICE_EMERGENCY || r.message==MICE_OFFDUTY);   // all P: bits 111 = Off Duty
    CHECK(r.message==MICE_OFFDUTY);
  }
  // a burst as the program sends it (#242): no path, no text, the shortest packet there is; every preset symbol, and typed ones
  {
    miceInfo m;
    m.source.call="W1AW";m.source.ssid=7;
    m.lat=33.4273;m.lon=-112.1290;m.message=MICE_ENROUTE;
    int n=0;
    for(int i=0;i<miceSymbolCount;i++)
      {
        CHECK(miceSymbolValid(miceSymbols[i].table,miceSymbols[i].code));
        CHECK(miceSymbolIndexOf(miceSymbols[i].table,miceSymbols[i].code)==i);   // none is listed twice
        m.symbolTable=miceSymbols[i].table;m.symbolCode=miceSymbols[i].code;
        QByteArray frame;
        miceInfo r;
        ax25Packet p;
        CHECK(miceEncode(m,frame,nullptr) && ax25Parse(frame,p) && miceDecode(p,r));
        CHECK(frame.size()==25 && p.path.isEmpty() && p.info.size()==9);   // 7+7 addresses, control, PID, 9 bytes of information (the FCS is added on the air)
        CHECK(r.symbolTable==m.symbolTable && r.symbolCode==m.symbolCode && r.text.isEmpty() && std::fabs(r.lat-33.4273)<1e-4);
        n++;
      }
    CHECK(n>=30);
    // the symbols asked for in #242: the VHF and HF house, the SSTV monitor, ten numbered squares
    CHECK(miceSymbolIndexOf('/','-')>=0 && miceSymbolIndexOf('\\','-')>=0 && miceSymbolIndexOf('/','T')>=0);
    for(char d='0';d<='9';d++) CHECK(miceSymbolIndexOf(d,'A')>=0);
    // any pair can be typed: the table or overlay character is / \ 0-9 A-Z, the symbol character any printable one
    CHECK(miceSymbolValid('/','T') && miceSymbolValid('\\','-') && miceSymbolValid('0','A') && miceSymbolValid('9','A') && miceSymbolValid('Z','x') && miceSymbolValid('/','!') && miceSymbolValid('/','~'));
    CHECK(!miceSymbolValid('a','A') && !miceSymbolValid('#','A') && !miceSymbolValid('/',' ') && !miceSymbolValid('/',0x7F) && !miceSymbolValid('1',0x01) && !miceSymbolValid(0,'A'));
    // an overlay digit goes into the packet as it is (the a-j of the compressed format is not used in Mic-E)
    m.symbolTable='5';m.symbolCode='A';
    QByteArray frame;
    CHECK(miceEncode(m,frame,nullptr));
    ax25Packet p;
    CHECK(ax25Parse(frame,p) && p.info.mid(7)==QByteArray("A5"));
    // the old setting was an index into a shorter list
    CHECK(miceLegacySymbolChars(0)=="/>" && miceLegacySymbolChars(2)=="/-" && miceLegacySymbolChars(9)=="/'" && miceLegacySymbolChars(10)==MICE_DEFAULT_SYMBOL && miceLegacySymbolChars(-1)==MICE_DEFAULT_SYMBOL);
    // the length on the air: 300 ms of flags, the 25 bytes and the FCS, closing flags; about half a second at 1200 baud, about 1.1 s at 300
    m.symbolTable='/';m.symbolCode='>';
    CHECK(miceEncode(m,frame,nullptr));
    const int bits1200=ax25Tones(frame,afskPreambleFlags(1200),3).size();
    const int bits300=ax25Tones(frame,afskPreambleFlags(300),3).size();
    printf("burst without path and text: %d bits = %.3f s at 1200 baud, %d bits = %.2f s at 300 baud\n",bits1200,bits1200/1200.0,bits300,bits300/300.0);
    CHECK(bits1200>=600 && bits1200<620 && bits1200/1200.0<0.52);
    CHECK(bits300>=330 && bits300<350 && bits300/300.0<1.2);   // the 300 ms of flags are 90 bits there
    // with the path and the text of before it was 0.65 s
    miceInfo old=m;
    ax25Address a;ax25ParseAddress("WIDE1-1",a);old.path.append(a);ax25ParseAddress("WIDE2-1",a);old.path.append(a);
    old.text="QSSTV-E";
    QByteArray oldFrame;
    CHECK(miceEncode(old,oldFrame,nullptr));
    CHECK(ax25Tones(oldFrame,afskPreambleFlags(1200),3).size()>bits1200+150);
  }
  // every message, both hemispheres, the longitude ranges
  {
    const double lats[]={0.0,0.0001,33.4273,-33.8688,89.9999,-89.9999,47.6062,-0.0083};
    const double lons[]={0.0,0.0001,-0.0001,5.5,-5.5,9.9999,10.0,99.9999,100.0,105.5,109.9999,110.0,112.129,151.2093,-122.3321,179.9999,-179.9999};
    int n=0;
    for(double la:lats) for(double lo:lons) for(int msg=0;msg<=MICE_EMERGENCY;msg++)
      {
        miceInfo in=sample(la,lo,msg),out;
        if(!roundTrip(in,out)) {printf("no round trip %f %f %d\n",la,lo,msg);failures++;continue;}
        if(std::fabs(out.lat-la)>0.5/6000+1e-9 || std::fabs(out.lon-lo)>0.5/6000+1e-9 || out.message!=msg)
          {printf("mismatch %f %f %d -> %f %f %d\n",la,lo,msg,out.lat,out.lon,out.message);failures++;}
        n++;
      }
    printf("positions checked: %d\n",n);
    // random sweep
    std::mt19937 rng(1);
    std::uniform_real_distribution<double> uLat(-90,90),uLon(-179.9999,179.9999);
    for(int i=0;i<20000;i++)
      {
        const double la=uLat(rng),lo=uLon(rng);
        miceInfo in=sample(la,lo,i%8),out;
        if(!roundTrip(in,out) || std::fabs(out.lat-la)>0.5/6000+1e-9 || std::fabs(out.lon-lo)>0.5/6000+1e-9 || out.message!=i%8)
          {printf("sweep mismatch %f %f\n",la,lo);failures++;if(failures>10) return 1;}
      }
  }
  // what cannot be sent
  {
    QByteArray frame;QString err;
    miceInfo m=sample(10,10);
    m.source.call="TOOLONG1";
    CHECK(!miceEncode(m,frame,&err));
    m=sample(10,10);m.message=MICE_CUSTOM;
    CHECK(!miceEncode(m,frame,&err));
    m=sample(95,10);
    CHECK(!miceEncode(m,frame,&err));
  }
  // the call sign check of the transmitter and the settings
  CHECK(miceCallsignProblem("W1AW").isEmpty());
  CHECK(miceCallsignProblem(" wa8lmf-9 ").isEmpty());
  CHECK(miceCallsignProblem("").contains("empty"));
  CHECK(miceCallsignProblem("NOCALL").contains("NOCALL"));
  CHECK(miceCallsignProblem("W1AW/P").contains("W1AW/P"));
  CHECK(miceCallsignProblem("TOOLONG1").contains("cannot be sent"));
  // address parsing
  {
    ax25Address a;
    CHECK(ax25ParseAddress("wa8lmf-9",a) && a.call=="WA8LMF" && a.ssid==9);
    CHECK(!ax25ParseAddress("W1AW-16",a));
    CHECK(!ax25ParseAddress("W1AW!",a));
    QList<ax25Address> path;
    CHECK(ax25ParsePath("WIDE1-1, WIDE2-1",path) && path.size()==2);
    CHECK(ax25ParsePath("",path) && path.isEmpty());
    CHECK(!ax25ParsePath("A,B,C,D,E,F,G,H,I",path));
  }

  // Audio, at both baud rates. Clean, on the nominal clock
  QByteArray frame;
  CHECK(miceEncode(sample(47.6062,-122.3321),frame,nullptr));
  const int bauds[]={1200,300};
  for(int baud:bauds)
    {
      printf("== %d baud\n",baud);
      {
        std::vector<QByteArray> got;
        auto audio=modulate(frame,12000,0,0,1,1,12000,12000,baud);
        CHECK(decodeAll(audio,got,baud)==1);
        if(!got.empty()) CHECK(got[0]==frame);
      }
      // the other mode must not hear it as a packet
      {
        std::vector<QByteArray> got;
        auto audio=modulate(frame,12000,0,0,1,1,12000,12000,baud);
        decodeAll(audio,got,baud==1200?300:1200);
        CHECK(got.empty());
      }
      // clock errors, tone offsets (an SSB link is off by some tens of Hz), level tilt (de-emphasis: one tone weaker)
      {
        int ok=0,total=0;
        const double clk[]={-0.02,-0.01,0,0.01,0.02};
        const std::vector<double> off1200={-60,0,60};
        const std::vector<double> off300={-100,-50,0,50,100};
        const double tilt[][2]={{1,1},{1,0.5},{0.5,1}};
        for(double c:clk) for(double o:(baud==300?off300:off1200)) for(auto &t:tilt)
          {
            std::vector<QByteArray> got;
            auto audio=modulate(frame,12000,c,o,t[0],t[1],5000,5000,baud);
            total++;
            if(decodeAll(audio,got,baud)>=1 && got[0]==frame) ok++;
            else printf("  missed: clock %+.2f offset %+.0f tilt %.2f/%.2f\n",c,o,t[0],t[1]);
          }
        printf("clock/offset/tilt cases decoded: %d of %d\n",ok,total);
        CHECK(ok==total);
      }
      // noise
      {
        std::mt19937 rng(7);
        std::normal_distribution<double> g(0,1);
        const double snrDb[]={20,15,12,10};
        for(double snr:snrDb)
          {
            int ok=0;const int trials=40;
            for(int k=0;k<trials;k++)
              {
                auto audio=modulate(frame,12000,0.003*(k%3-1),(k%5-2)*(baud==300?8.0:10.0),1,1,5000,5000,baud);
                // SNR in the 3 kHz audio band: signal power 0.5, noise spread over 6 kHz (the whole band at 12 kHz)
                const double sigma=std::sqrt(0.5/std::pow(10.0,snr/10.0)*(6000.0/3000.0));
                for(auto &x:audio) x+=(float)(sigma*g(rng));
                std::vector<QByteArray> got;
                if(decodeAll(audio,got,baud)>=1 && got[0]==frame) ok++;
              }
            printf("SNR %2.0f dB in 3 kHz: %d of %d bursts decoded\n",snr,ok,trials);
            if(snr>=15) CHECK(ok>=trials*9/10);
          }
      }
      // a corrupted frame is rejected (the CRC), noise alone gives nothing
      {
        QVector<bool> tones=ax25Tones(frame,afskPreambleFlags(baud),3);
        const int at=afskPreambleFlags(baud)*8+60;   // inside the data: three tones turned over (NRZI turns six bits of data)
        for(int i=0;i<3;i++) tones[at+i]=!tones[at+i];
        std::vector<float> audio=modulateTones(tones,12000,0,0,1,1,5000,5000,baud);
        std::vector<QByteArray> got;
        CHECK(decodeAll(audio,got,baud)==0);
        std::mt19937 rng(3);
        std::normal_distribution<double> g(0,1);
        std::vector<float> noise(12000*60);
        for(auto &x:noise) x=(float)g(rng);
        got.clear();
        CHECK(decodeAll(noise,got,baud)==0);
      }
      // two packets in a row, and one after a long stretch of unrelated audio (a picture's tones)
      {
        std::vector<float> audio;
        for(int i=0;i<12000*3;i++) audio.push_back((float)std::sin(2*M_PI*(1500+400*std::sin(i*0.001))*i/12000.0));   // wobbling 1500 Hz
        auto b1=modulate(frame,12000,0,0,1,1,3000,3000,baud);
        audio.insert(audio.end(),b1.begin(),b1.end());
        audio.insert(audio.end(),b1.begin(),b1.end());
        std::vector<QByteArray> got;
        CHECK(decodeAll(audio,got,baud)==2);
      }
      // speed: seconds of audio per second of CPU
      {
        std::vector<float> audio(12000*600,0.f);
        std::mt19937 rng(5);
        std::normal_distribution<double> g(0,1);
        for(auto &x:audio) x=(float)g(rng);
        std::vector<QByteArray> got;
        clock_t t0=clock();
        decodeAll(audio,got,baud);
        const double s=double(clock()-t0)/CLOCKS_PER_SEC;
        printf("receiver speed: %.0f seconds of audio per CPU second (%.2f %% of one core in real time)\n",600.0/s,100.0*s/600.0);
      }
    }
  printf(failures?"FAILED: %d\n":"all passed\n",failures);
  return failures?1:0;
}
