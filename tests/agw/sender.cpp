// Listens on the AGWPE port given as argument, waits for a program to connect and to switch the monitor text on, then sends a Mic-E
// packet three times, a second apart, and ends. run-aclients.sh uses it with Dire Wolf's aclients as the independent program.
#include "agwserver.h"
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
  const int port=argc>1 ? QString(argv[1]).toInt() : 29002;
  agwServer &s=agwServer::instance();
  if(!s.configure(true,port)) {fprintf(stderr,"%s\n",qPrintable(s.lastError()));return 2;}
  fprintf(stderr,"listening on %d\n",port);
  QElapsedTimer t;
  t.start();
  while(s.clientCount()==0 && t.elapsed()<15000) app.processEvents(QEventLoop::AllEvents,20);
  if(s.clientCount()==0) return 3;
  pump(app,1500);   // the program asks for the monitor text first
  miceInfo m;
  m.source.call="W1AW";m.source.ssid=7;
  ax25Address a;ax25ParseAddress("WIDE1-1",a);m.path.append(a);
  m.lat=33.4273;m.lon=-112.1290;m.message=MICE_ENROUTE;m.text="QSSTV-E";
  QByteArray f;
  if(!miceEncode(m,f)) return 4;
  int sent=0;
  for(int i=0;i<3;i++)
    {
      sent+=s.send(f);
      pump(app,1000);
    }
  return sent>0 ? 0 : 5;
}
