// Opens the serial port given as argument for the KISS output, sends a Mic-E packet three times, a second apart, and ends.
// run-kissutil.sh uses it with a relay (the virtual null-modem cable) and Dire Wolf's kissutil as the independent program.
#include "kissserial.h"
#include "mice.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <cstdio>

static void pump(QCoreApplication &app,int ms)
{
  QElapsedTimer t;
  t.start();
  while(t.elapsed()<ms) app.processEvents(QEventLoop::AllEvents,20);
}

int main(int argc,char **argv)
{
  QCoreApplication app(argc,argv);
  if(argc<2) return 2;
  kissSerial &k=kissSerial::instance();
  if(!k.configure(true,argv[1],argc>2 ? QString(argv[2]).toInt() : 9600)) {fprintf(stderr,"%s\n",qPrintable(k.statusText()));return 3;}
  fprintf(stderr,"%s\n",qPrintable(k.statusText()));
  pump(app,1000);
  miceInfo m;
  m.source.call="W1AW";m.source.ssid=7;
  ax25Address a;ax25ParseAddress("WIDE1-1",a);m.path.append(a);
  m.lat=33.4273;m.lon=-112.1290;m.message=MICE_ENROUTE;m.text="QSSTV-E";
  QByteArray f;
  if(!miceEncode(m,f)) return 4;
  int sent=0;
  for(int i=0;i<3;i++)
    {
      if(k.send(f)) sent++;
      pump(app,1000);
    }
  return sent==3 ? 0 : 5;
}
