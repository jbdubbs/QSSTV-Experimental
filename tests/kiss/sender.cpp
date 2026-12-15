// Listens on the KISS port given as argument, waits for one program to connect, sends a Mic-E packet and ends a moment later.
// run-kissutil.sh uses it with Dire Wolf's kissutil as the independent client.
#include "kissserver.h"
#include "mice.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <cstdio>

int main(int argc,char **argv)
{
  QCoreApplication app(argc,argv);
  const int port=argc>1 ? QString(argv[1]).toInt() : 29001;
  kissServer &k=kissServer::instance();
  if(!k.configure(true,port)) {fprintf(stderr,"%s\n",qPrintable(k.lastError()));return 2;}
  fprintf(stderr,"listening on %d\n",port);
  QElapsedTimer t;
  t.start();
  while(k.clientCount()==0 && t.elapsed()<15000) app.processEvents(QEventLoop::AllEvents,20);
  if(k.clientCount()==0) return 3;
  miceInfo m;
  m.source.call="W1AW";m.source.ssid=7;
  ax25Address a;ax25ParseAddress("WIDE1-1",a);m.path.append(a);
  m.lat=33.4273;m.lon=-112.1290;m.message=MICE_ENROUTE;m.text="QSSTV-E";
  QByteArray f;
  if(!miceEncode(m,f)) return 4;
  const int n=k.send(f);
  t.restart();
  while(t.elapsed()<1500) app.processEvents(QEventLoop::AllEvents,20);
  return n==1 ? 0 : 5;
}
