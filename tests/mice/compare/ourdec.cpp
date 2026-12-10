// Decodes the packets of a 48 kHz wav file with the program's own receiver chain: the program's 48 -> 12 kHz input filter
// (dsp/downsamplefilter), then the AFSK receiver of src/aprs, in stripes of 1024 samples as in the program.
//   ourdec [--baud 1200|300] [--front none] file.wav       one line per frame:  <seconds> <hex of the frame without FCS>
// --front none: plain decimation by 4 after a short averaging (to see what the input filter does to the result)
#include "afskrx.h"
#include "downsamplefilter.h"
#include "logging.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QFile>
#include <cstdio>
#include <cstring>
#include <vector>

// what downsamplefilter.cpp wants from the program
int transmissionModeIndex=0;
logFile *logFilePtr=nullptr;
void logFile::add(const char *,const char *,int,QString,unsigned short) {}

static bool readWav(const char *fn,std::vector<short> &mono,int &rate)
{
  FILE *f=fopen(fn,"rb");
  if(!f) return false;
  std::vector<unsigned char> raw;
  unsigned char buf[65536];
  size_t n;
  while((n=fread(buf,1,sizeof buf,f))>0) raw.insert(raw.end(),buf,buf+n);
  fclose(f);
  if(raw.size()<44 || memcmp(raw.data(),"RIFF",4) || memcmp(raw.data()+8,"WAVE",4)) return false;
  size_t pos=12;
  int ch=1,bits=16;
  rate=0;
  while(pos+8<=raw.size())
    {
      unsigned size=raw[pos+4]|(raw[pos+5]<<8)|(raw[pos+6]<<16)|((unsigned)raw[pos+7]<<24);
      if(!memcmp(raw.data()+pos,"fmt ",4))
        {
          ch=raw[pos+10]|(raw[pos+11]<<8);
          rate=raw[pos+12]|(raw[pos+13]<<8)|(raw[pos+14]<<16)|((unsigned)raw[pos+15]<<24);
          bits=raw[pos+22]|(raw[pos+23]<<8);
        }
      else if(!memcmp(raw.data()+pos,"data",4))
        {
          if(bits!=16) return false;
          size_t avail=raw.size()-(pos+8);
          if(size>avail) size=(unsigned)avail;
          const short *s=(const short *)(raw.data()+pos+8);
          for(size_t i=0;i+ch<=size/2;i+=ch) mono.push_back(s[i]);
          return true;
        }
      pos+=8+size+(size&1);
    }
  return false;
}

int main(int argc,char **argv)
{
  QCoreApplication app(argc,argv);
  int baud=1200;
  bool front=true;
  bool stats=false;
  const char *file=nullptr;
  for(int i=1;i<argc;i++)
    {
      if(!strcmp(argv[i],"--baud") && i+1<argc) baud=atoi(argv[++i]);
      else if(!strcmp(argv[i],"--stats")) stats=true;
      else if(!strcmp(argv[i],"--front") && i+1<argc) front=strcmp(argv[++i],"none")!=0;
      else file=argv[i];
    }
  if(!file) {fprintf(stderr,"usage: ourdec [--baud 1200|300] [--front none] file.wav\n");return 2;}
  std::vector<short> x;
  int rate=0;
  if(!readWav(file,x,rate) || rate!=48000) {fprintf(stderr,"need a 16 bit 48 kHz wav\n");return 2;}
  afskRx rx(12000.0,baud);
  double now=0;
  int count=0;
  rx.setFrameCallback([&](const QByteArray &fr)
    {
      printf("%.3f %s\n",now,fr.toHex().constData());
      count++;
    });
  downsampleFilter filt(DOWNSAMPLESIZE,true);
  filt.init();
  const size_t block=DOWNSAMPLESIZE;
  std::vector<short> in(block);
  std::vector<float> out(RXSTRIPE);
  for(size_t p=0;p+block<=x.size();p+=block)
    {
      if(front)
        {
          memcpy(in.data(),x.data()+p,block*sizeof(short));
          filt.downSample4(in.data());
          const FILTERPARAMTYPE *d=filt.filteredDataPtr();
          for(int i=0;i<RXSTRIPE;i++) out[i]=(float)d[i];
        }
      else
        {
          for(int i=0;i<RXSTRIPE;i++) out[i]=(float)((x[p+4*i]+x[p+4*i+1]+x[p+4*i+2]+x[p+4*i+3])/4.0);
        }
      now=double(p+block)/48000.0;
      rx.process(out.data(),RXSTRIPE);
    }
  fprintf(stderr,"%d frames\n",count);
  if(stats)
    {
      fprintf(stderr,"slicer hits:");
      for(unsigned long long h:rx.slicerHits()) fprintf(stderr," %llu",h);
      fprintf(stderr,"\n");
    }
  return 0;
}
