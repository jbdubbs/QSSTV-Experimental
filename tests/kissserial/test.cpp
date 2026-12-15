// Tests of the serial KISS output for APRS programs (#241): src/aprs/kissserial.cpp against a pseudo terminal pair (Linux), the master
// side being the "APRS program" that reads what is written to the serial port.
#include "kissserial.h"
#include "ax25.h"
#include "mice.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <cstdio>
#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <unistd.h>

static int failures=0;
#define CHECK(cond) do{ if(!(cond)){ printf("FAIL line %d: %s\n",__LINE__,#cond); failures++; } }while(0)

struct pty
{
  int master=-1;
  QString slave;
  bool open()
  {
    master=posix_openpt(O_RDWR|O_NOCTTY);
    if(master<0 || grantpt(master)!=0 || unlockpt(master)!=0) return false;
    slave=QString::fromLocal8Bit(ptsname(master));
    return true;
  }
  void close() {if(master>=0) ::close(master);master=-1;}
  // what has been written to the slave, waiting up to ms for more to arrive
  QByteArray read(int ms)
  {
    QByteArray all;
    QElapsedTimer t;
    t.start();
    while(t.elapsed()<ms)
      {
        QCoreApplication::processEvents(QEventLoop::AllEvents,10);
        pollfd p={master,POLLIN,0};
        if(::poll(&p,1,10)>0 && (p.revents&POLLIN))
          {
            char buf[512];
            const ssize_t n=::read(master,buf,sizeof buf);
            if(n>0) all.append(buf,(int)n);
          }
      }
    return all;
  }
};

static void pump(int ms) {QElapsedTimer t;t.start();while(t.elapsed()<ms) QCoreApplication::processEvents(QEventLoop::AllEvents,10);}

static bool waitFor(bool (*cond)(),int ms)
{
  QElapsedTimer t;
  t.start();
  while(t.elapsed()<ms)
    {
      if(cond()) return true;
      QCoreApplication::processEvents(QEventLoop::AllEvents,20);
    }
  return cond();
}
static bool isOpenNow() {return kissSerial::instance().isOpen();}
static bool isClosedNow() {return !kissSerial::instance().isOpen();}

static QByteArray micEFrame(double lat,double lon)
{
  miceInfo m;
  m.source.call="W1AW";m.source.ssid=7;
  ax25Address a;ax25ParseAddress("WIDE1-1",a);m.path.append(a);
  m.lat=lat;m.lon=lon;m.message=MICE_ENROUTE;m.text="QSSTV-E";
  QByteArray f;
  miceEncode(m,f);
  return f;
}

int main(int argc,char **argv)
{
  QCoreApplication app(argc,argv);
  kissSerial &k=kissSerial::instance();
  QSignalSpy changed(&k,&kissSerial::statusChanged);
  QTemporaryDir dir;
  const QString link=dir.path()+"/ttyKISS";
  const QByteArray f1=micEFrame(33.4273,-112.1290),f2=micEFrame(47.6062,-122.3321);

  // off: nothing opens, nothing is sent
  CHECK(!k.isOpen() && !k.send(f1) && k.statusText()=="Off");
  // on without a port
  CHECK(!k.configure(true,QString(),9600) && k.statusText()==QString("No port chosen"));
  // on with a port that is not there: not open, the reason is said, a change was announced
  changed.clear();
  CHECK(!k.configure(true,link,9600));
  CHECK(!k.isOpen() && !k.lastError().isEmpty() && k.statusText().startsWith("Not open: ") && k.statusText().endsWith("(trying again)"));
  CHECK(changed.count()>=1);
  CHECK(!k.send(f1));   // nothing is kept for later

  // the port appears (the other end of the virtual cable is made): it opens by itself within a few seconds
  pty a;
  CHECK(a.open());
  CHECK(QFile::link(a.slave,link));
  CHECK(waitFor(isOpenNow,6000));
  CHECK(k.isOpen() && k.lastError().isEmpty() && k.statusText()==QString("Open %1 at 9600 baud").arg(link));

  // a frame comes out as a KISS frame, decoded back to the original, one after the other
  CHECK(k.send(f1));
  CHECK(k.send(f2));
  QByteArray got=a.read(500);
  QByteArray pending;
  QList<QByteArray> frames=kissDecode(pending,got);
  CHECK(frames.size()==2 && frames.value(0)==f1 && frames.value(1)==f2);
  CHECK(got.startsWith(QByteArray("\xC0\x00",2)) && got.endsWith(QByteArray("\xC0",1)));
  ax25Packet p;
  miceInfo mi;
  CHECK(frames.size()==2 && ax25Parse(frames.at(0),p) && miceDecode(p,mi) && qAbs(mi.lat-33.4273)<0.001);

  // what the program on the other end sends is dropped, the port stays open
  {
    const QByteArray noise=QByteArray(2000,'x');
    CHECK(::write(a.master,noise.constData(),noise.size())==noise.size());
    pump(200);
    CHECK(k.isOpen() && k.send(f1));
    CHECK(kissDecode(pending,a.read(300)).value(0)==f1);
  }

  // the same values again: nothing changes; another baud rate: the port is opened again with it
  changed.clear();
  CHECK(k.configure(true,link,9600) && changed.count()==0);
  CHECK(k.configure(true,link,19200) && k.statusText()==QString("Open %1 at 19200 baud").arg(link));
  CHECK(k.send(f2));
  CHECK(kissDecode(pending,a.read(300)).value(0)==f2);

  // the other end goes away (a pulled adapter, a closed pair): the port is let go of, and taken up again when there is one
  a.close();
  k.send(f1);   // a pty reports that the other end is gone when it is written to
  k.send(f1);
  CHECK(waitFor(isClosedNow,3000));
  CHECK(k.statusText().startsWith("Not open: ") && !k.lastError().isEmpty());
  pty b;
  CHECK(b.open());
  QFile::remove(link);
  CHECK(QFile::link(b.slave,link));
  CHECK(waitFor(isOpenNow,8000));
  pump(200);
  CHECK(k.isOpen() && k.send(f1));
  CHECK(kissDecode(pending,b.read(500)).contains(f1));

  // a program that never reads: the queue does not grow without end (the port is still usable, the program does not stall)
  for(int i=0;i<2000;i++) k.send(f1);
  pump(100);
  CHECK(k.isOpen());

  // off: the port is closed and the other end sees it close
  CHECK(!k.configure(false,QString(),9600));   // it says whether the port is open
  CHECK(!k.isOpen() && k.statusText()=="Off" && !k.send(f1));
  b.close();
  if(failures) {printf("%d FAILED\n",failures);return 1;}
  printf("all passed\n");
  return 0;
}
