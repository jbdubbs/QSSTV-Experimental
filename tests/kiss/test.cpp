// Tests of the KISS port for APRS programs (#241): the KISS framing (src/aprs/ax25.cpp) and the TCP server (src/aprs/kissserver.cpp)
// with real sockets on this computer.
#include "ax25.h"
#include "mice.h"
#include "kissserver.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTcpServer>
#include <QTcpSocket>
#include <cstdio>

static int failures=0;
#define CHECK(cond) do{ if(!(cond)){ printf("FAIL line %d: %s\n",__LINE__,#cond); failures++; } }while(0)

// what a client has read so far, split into frames
struct client
{
  QTcpSocket sock;
  QByteArray pending;
  QList<QByteArray> frames;
  bool connectTo(int port)
  {
    sock.connectToHost("127.0.0.1",(quint16)port);
    return sock.waitForConnected(3000);
  }
  void poll(int ms)
  {
    QElapsedTimer t;
    t.start();
    while(t.elapsed()<ms)
      {
        QCoreApplication::processEvents(QEventLoop::AllEvents,10);
        sock.waitForReadyRead(10);
        frames+=kissDecode(pending,sock.readAll());
      }
  }
};

static void settle() {QElapsedTimer t;t.start();while(t.elapsed()<150) QCoreApplication::processEvents(QEventLoop::AllEvents,10);}

static QByteArray micEFrame(double lat,double lon)
{
  miceInfo m;
  m.source.call="W1AW";m.source.ssid=7;
  ax25Address a;ax25ParseAddress("WIDE1-1",a);m.path.append(a);
  m.lat=lat;m.lon=lon;m.message=MICE_ENROUTE;m.text="QSSTV-E";
  QByteArray f;
  QString err;
  if(!miceEncode(m,f,&err)) printf("encode: %s\n",qPrintable(err));
  return f;
}

static void testFraming()
{
  // known vectors
  CHECK(kissEncode(QByteArray("AB"))==QByteArray("\xC0\x00" "AB" "\xC0",5));
  CHECK(kissEncode(QByteArray("\xC0",1))==QByteArray("\xC0\x00\xDB\xDC\xC0",5));
  CHECK(kissEncode(QByteArray("\xDB",1))==QByteArray("\xC0\x00\xDB\xDD\xC0",5));
  CHECK(kissEncode(QByteArray())==QByteArray("\xC0\x00\xC0",3));
  // every byte value survives
  QByteArray all;
  for(int i=0;i<256;i++) all.append((char)i);
  all+=all;
  QByteArray pending;
  QList<QByteArray> f=kissDecode(pending,kissEncode(all));
  CHECK(f.size()==1 && f.at(0)==all && pending.isEmpty());
  // in pieces of one byte, two frames back to back (a flag between them may be shared), and noise before the first frame
  const QByteArray two=QByteArray("\xC0",1)+kissEncode(QByteArray("one"))+kissEncode(QByteArray("two"));
  pending.clear();
  f.clear();
  for(char c:two) f+=kissDecode(pending,QByteArray(1,c));
  CHECK(f.size()==2 && f.at(0)=="one" && f.at(1)=="two");
  // a command that is not a data frame is dropped; another port's data frame is kept
  pending.clear();
  f=kissDecode(pending,QByteArray("\xC0\x01\x20\xC0\xC0\x10zz\xC0",9));
  CHECK(f.size()==1 && f.at(0)=="zz" && pending.isEmpty());
  // a real packet is still a Mic-E packet after the trip
  const QByteArray frame=micEFrame(33.4273,-112.1290);
  CHECK(!frame.isEmpty());
  pending.clear();
  f=kissDecode(pending,kissEncode(frame));
  CHECK(f.size()==1 && f.at(0)==frame);
  ax25Packet p;
  miceInfo mi;
  CHECK(f.size()==1 && ax25Parse(f.at(0),p) && miceDecode(p,mi));
  CHECK(qAbs(mi.lat-33.4273)<0.001 && qAbs(mi.lon+112.1290)<0.001);
}

static void testServer()
{
  kissServer &k=kissServer::instance();
  // off: nothing listens, nothing is sent
  CHECK(!k.isListening());
  CHECK(k.send(QByteArray("x"))==0);
  CHECK(k.statusText()==QString("Off"));

  // a free port: take one from the system
  int port=0;
  {
    QTcpServer probe;
    CHECK(probe.listen(QHostAddress::LocalHost,0));
    port=probe.serverPort();
  }
  CHECK(k.configure(true,port));
  CHECK(k.isListening() && k.port()==port && k.lastError().isEmpty());
  CHECK(k.configure(true,port));   // the same again changes nothing
  CHECK(k.clientCount()==0 && k.statusText()==QString("Listening"));

  const QByteArray f1=micEFrame(33.4273,-112.1290);
  CHECK(k.send(f1)==0);            // nobody is connected: nothing is kept for a client that comes later

  client a,b;
  CHECK(a.connectTo(port));
  settle();
  CHECK(k.clientCount()==1);
  a.poll(100);
  CHECK(a.frames.isEmpty());       // nothing old arrives
  CHECK(b.connectTo(port));
  settle();
  CHECK(k.clientCount()==2);
  CHECK(k.statusText()==QString("Listening, 2 connected"));

  CHECK(k.send(f1)==2);
  a.poll(200);b.poll(200);
  CHECK(a.frames.size()==1 && a.frames.at(0)==f1);
  CHECK(b.frames.size()==1 && b.frames.at(0)==f1);

  // what a program sends is read and dropped; the connection stays
  a.sock.write(kissEncode(QByteArray("this is not for us")));
  a.sock.flush();
  settle();
  CHECK(k.clientCount()==2);

  // one leaves: the other still gets the next frame
  a.sock.disconnectFromHost();
  settle();
  settle();
  CHECK(k.clientCount()==1);
  const QByteArray f2=micEFrame(47.6062,-122.3321);
  CHECK(k.send(f2)==1);
  b.poll(200);
  CHECK(b.frames.size()==2 && b.frames.at(1)==f2);

  // a frame full of flag bytes
  const QByteArray odd=QByteArray("\xC0\xDB\xC0\xDB\xDC",5);
  CHECK(k.send(odd)==1);
  b.poll(200);
  CHECK(b.frames.size()==3 && b.frames.at(2)==odd);

  // another port: the clients are let go
  int port2=0;
  {
    QTcpServer probe;
    CHECK(probe.listen(QHostAddress::LocalHost,0));
    port2=probe.serverPort();
  }
  CHECK(k.configure(true,port2));
  settle();
  CHECK(k.clientCount()==0 && k.port()==port2);
  b.poll(100);
  CHECK(b.sock.state()!=QAbstractSocket::ConnectedState);

  // a port that is taken is said, and the server is not listening; configure(false) clears it
  QTcpServer taker;
  CHECK(taker.listen(QHostAddress::LocalHost,0));
  CHECK(!k.configure(true,taker.serverPort()));
  CHECK(!k.isListening() && !k.lastError().isEmpty());
  CHECK(k.statusText()==k.lastError() && k.lastProblem()==QString("Port %1: %2").arg(taker.serverPort()).arg(k.lastError()));
  CHECK(!k.configure(true,70000) && !k.lastError().isEmpty());
  CHECK(k.configure(false,0));
  CHECK(k.lastError().isEmpty() && k.statusText()==QString("Off"));

  // off again: a connection is refused
  client c;
  CHECK(!c.connectTo(port2));
}

int main(int argc,char **argv)
{
  QCoreApplication app(argc,argv);
  testFraming();
  testServer();
  if(failures) {printf("%d FAILED\n",failures);return 1;}
  printf("all passed\n");
  return 0;
}
