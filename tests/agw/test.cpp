// Tests of the AGWPE output for APRS programs (#241): the frames (src/aprs/agwframes.cpp) against values worked out by hand from the AGWPE
// TCP/IP interface description, and the server (src/aprs/agwserver.cpp) with real sockets and a scripted program.
#include "agwframes.h"
#include "agwserver.h"
#include "ax25.h"
#include "mice.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTcpServer>
#include <QTcpSocket>
#include <cstdio>

static int failures=0;
#define CHECK(cond) do{ if(!(cond)){ printf("FAIL line %d: %s\n",__LINE__,#cond); failures++; } }while(0)

static QByteArray plainFrame()
{
  ax25Packet p;
  ax25ParseAddress("N0CALL-1",p.source);
  ax25ParseAddress("APRS",p.destination);
  p.info="!4903.50N/07201.75W-Test";
  QByteArray f;
  ax25Build(p,f);
  return f;
}

static QByteArray micEFrame()
{
  miceInfo m;
  m.source.call="W1AW";m.source.ssid=7;
  ax25Address a;ax25ParseAddress("WIDE1-1",a);m.path.append(a);
  m.lat=33.4273;m.lon=-112.1290;m.message=MICE_ENROUTE;m.text="QSSTV-E";
  QByteArray f;
  miceEncode(m,f);
  return f;
}

static quint32 le32(const QByteArray &b,int at)
{
  quint32 v=0;
  for(int i=0;i<4;i++) v|=(quint32)(quint8)b.at(at+i)<<(8*i);
  return v;
}

static void testFrames()
{
  // a header: R from port 0, nothing else
  agwHeader h;
  h.kind='R';
  QByteArray b=agwBuild(h,QByteArray());
  CHECK(b.size()==36 && b.at(4)=='R' && le32(b,28)==0);
  // port 2, kind U, PID F0, calls, 5 bytes of data: every field at its place
  h.port=2;h.kind='U';h.pid=0xF0;h.callFrom="W1AW-7";h.callTo="SS2UVT";
  b=agwBuild(h,QByteArray("hello"));
  CHECK(b.size()==41);
  CHECK((quint8)b.at(0)==2 && b.at(4)=='U' && (quint8)b.at(6)==0xF0);
  CHECK(b.mid(8,10)==QByteArray("W1AW-7\0\0\0\0",10) && b.mid(18,10)==QByteArray("SS2UVT\0\0\0\0",10));
  CHECK(b.mid(28,4)==QByteArray("\x05\x00\x00\x00",4) && b.mid(32,4)==QByteArray(4,'\0') && b.mid(36)=="hello");
  // a call sign longer than the field is cut, never written over the next field
  h.callFrom="ABCDEFGHIJKLMNOP";
  b=agwBuild(h,QByteArray());
  CHECK(b.mid(8,10)==QByteArray("ABCDEFGHI\0",10) && b.mid(18,10)==QByteArray("SS2UVT\0\0\0\0",10));
  h.callFrom="W1AW-7";

  // parse: whole, in pieces, two together
  bool bad=false;
  QByteArray pending;
  const QByteArray one=agwBuild(h,QByteArray("hello"));
  QList<agwRequest> r=agwParseRequests(pending,one,bad);
  CHECK(!bad && r.size()==1 && r.at(0).h.kind=='U' && r.at(0).h.port==2 && r.at(0).h.callFrom=="W1AW-7" && r.at(0).h.callTo=="SS2UVT" && r.at(0).data=="hello" && pending.isEmpty());
  pending.clear();
  QList<agwRequest> all;
  for(char c:one+one) all+=agwParseRequests(pending,QByteArray(1,c),bad);
  CHECK(!bad && all.size()==2 && all.at(1).data=="hello" && pending.isEmpty());
  pending.clear();
  r=agwParseRequests(pending,one+one.left(20),bad);
  CHECK(r.size()==1 && pending.size()==20);
  r=agwParseRequests(pending,one.mid(20),bad);
  CHECK(r.size()==1 && pending.isEmpty());
  // data that is too long is not an AGWPE client
  h.kind='M';
  QByteArray huge=agwBuild(h,QByteArray());
  huge[28]=(char)0xFF;huge[29]=(char)0xFF;huge[30]=(char)0xFF;huge[31]=0x7F;
  pending.clear();
  r=agwParseRequests(pending,huge,bad);
  CHECK(bad && r.isEmpty() && pending.isEmpty());

  // answers
  agwRequest q;
  q.h.kind='R';
  QByteArray a=agwAnswer(q);
  CHECK(a.size()==44 && a.at(4)=='R' && le32(a,28)==8 && le32(a,36)==2005 && le32(a,40)==127);
  q.h.kind='G';
  a=agwAnswer(q);
  CHECK(a.at(4)=='G' && a.mid(36)==QByteArray("1;Port1 QSSTV-Experimental Mic-E;\0",34) && le32(a,28)==34);
  q.h.kind='g';q.h.port=0;
  a=agwAnswer(q);
  CHECK(a.size()==48 && a.at(4)=='g' && le32(a,28)==12 && le32(a,44)==1 && (quint8)a.at(36)==0 && (quint8)a.at(38)==0x19 && (quint8)a.at(40)==0xC8);
  q.h.kind='X';q.h.callFrom="W1AW";
  a=agwAnswer(q);
  CHECK(a.size()==37 && a.at(4)=='X' && a.mid(8,4)=="W1AW" && a.at(36)==1 && le32(a,28)==1);
  q.h.kind='y';
  a=agwAnswer(q);
  CHECK(a.size()==40 && a.at(4)=='y' && le32(a,28)==4 && le32(a,36)==0);
  for(char k:QByteArray("mkxPMVKCDH")) {q.h.kind=k;CHECK(agwAnswer(q).isEmpty());}   // no answer: m and k are the server's, the others are ignored

  // the monitor text, worked out by hand: no path, 24 bytes of information
  const QByteArray plain=plainFrame();
  CHECK(!plain.isEmpty());
  const QByteArray text=agwMonitorText(plain,QTime(1,2,3));
  CHECK(text==QByteArray(" 1:Fm N0CALL-1 To APRS <UI pid=F0 Len=24 >[01:02:03]\r!4903.50N/07201.75W-Test\r"));
  b=agwMonitorFrame(plain,QTime(1,2,3));
  CHECK(b.at(4)=='U' && (quint8)b.at(6)==0xF0 && b.mid(8,8)==QByteArray("N0CALL-1",8) && b.mid(18,4)=="APRS");
  CHECK(le32(b,28)==(quint32)text.size()+1 && b.mid(36)==text+QByteArray(1,'\0'));
  // a path, a repeated digipeater marked with a star
  ax25Packet p;
  ax25ParseAddress("N0CALL-1",p.source);ax25ParseAddress("APRS",p.destination);
  ax25ParsePath("WIDE1-1,WIDE2-1",p.path);
  p.path[0].repeated=true;
  p.info="x";
  QByteArray f;
  ax25Build(p,f);
  CHECK(agwMonitorText(f,QTime(23,59,59))==QByteArray(" 1:Fm N0CALL-1 To APRS Via WIDE1-1*,WIDE2-1 <UI pid=F0 Len=1 >[23:59:59]\rx\r"));
  // the Mic-E burst: the information field has bytes above 0x7F and control bytes, none of them is changed
  const QByteArray mice=micEFrame();
  ax25Packet mp;
  CHECK(ax25Parse(mice,mp));
  const QByteArray mt=agwMonitorText(mice,QTime(0,0,0));
  CHECK(mt.startsWith(" 1:Fm W1AW-7 To "+mp.destination.text().toLatin1()+" Via WIDE1-1 <UI pid=F0 Len="+QByteArray::number(mp.info.size())+" >[00:00:00]\r"));
  CHECK(mt.endsWith(mp.info+"\r"));
  // the raw frame: K, the calls, the port byte 0, the frame
  b=agwRawFrame(plain);
  CHECK(b.at(4)=='K' && b.mid(8,8)=="N0CALL-1" && b.mid(18,4)=="APRS" && le32(b,28)==(quint32)plain.size()+1 && b.at(36)==0 && b.mid(37)==plain);
  // not an AX.25 UI frame: nothing
  CHECK(agwRawFrame(QByteArray("junk")).isEmpty() && agwMonitorFrame(QByteArray("junk"),QTime(0,0,0)).isEmpty());
}

// a scripted APRS program
struct program
{
  QTcpSocket sock;
  QByteArray pending;
  QList<agwRequest> got;
  bool connectTo(int port)
  {
    sock.connectToHost("127.0.0.1",(quint16)port);
    return sock.waitForConnected(3000);
  }
  void ask(char kind,const QByteArray &data=QByteArray(),const QByteArray &from=QByteArray())
  {
    agwHeader h;
    h.kind=kind;
    h.callFrom=from;
    sock.write(agwBuild(h,data));
    sock.flush();
  }
  void poll(int ms)
  {
    QElapsedTimer t;
    t.start();
    while(t.elapsed()<ms)
      {
        QCoreApplication::processEvents(QEventLoop::AllEvents,10);
        sock.waitForReadyRead(10);
        bool bad;
        got+=agwParseRequests(pending,sock.readAll(),bad);
      }
  }
  int count(char kind) const {int n=0;for(const agwRequest &r:got) if(r.h.kind==kind) n++;return n;}
  void clear() {got.clear();}
};

static void settle() {QElapsedTimer t;t.start();while(t.elapsed()<150) QCoreApplication::processEvents(QEventLoop::AllEvents,10);}

static void testServer()
{
  agwServer &s=agwServer::instance();
  int port=0;
  {
    QTcpServer probe;
    CHECK(probe.listen(QHostAddress::LocalHost,0));
    port=probe.serverPort();
  }
  CHECK(s.configure(true,port));
  const QByteArray frame=micEFrame();
  CHECK(s.send(frame)==0);

  program a,b;
  CHECK(a.connectTo(port));
  settle();
  CHECK(s.clientCount()==1);
  CHECK(s.send(frame)==0);          // connected, asked for nothing: nothing is sent
  a.poll(100);
  CHECK(a.got.isEmpty());

  // the questions an APRS program asks first, in two writes so that a request is split
  a.ask('R');
  a.ask('G');
  a.ask('g');
  a.ask('X',QByteArray(),"W1AW");
  a.ask('y');
  a.poll(300);
  CHECK(a.count('R')==1 && a.count('G')==1 && a.count('g')==1 && a.count('X')==1 && a.count('y')==1 && a.got.size()==5);
  if(a.got.size()==5) CHECK(a.got.at(0).h.kind=='R' && le32(a.got.at(0).data,0)==2005);
  a.clear();
  {
    agwHeader h;
    h.kind='R';
    const QByteArray req=agwBuild(h,QByteArray());
    a.sock.write(req.left(10));a.sock.flush();
    a.poll(100);
    CHECK(a.got.isEmpty());
    a.sock.write(req.mid(10));a.sock.flush();
    a.poll(200);
    CHECK(a.count('R')==1);
    a.clear();
  }

  // m: the monitor text
  a.ask('m');
  settle();
  CHECK(s.send(frame)==1);
  a.poll(200);
  CHECK(a.got.size()==1 && a.count('U')==1);
  if(!a.got.isEmpty()) CHECK(a.got.at(0).data.startsWith(" 1:Fm W1AW-7 To ") && a.got.at(0).data.endsWith(QByteArray("\r\0",2)) && a.got.at(0).h.callFrom=="W1AW-7");
  a.clear();
  // k as well: both
  a.ask('k');
  settle();
  CHECK(s.send(frame)==1);
  a.poll(200);
  CHECK(a.count('U')==1 && a.count('K')==1 && a.got.size()==2);
  if(a.count('K')==1)
    for(const agwRequest &r:a.got) if(r.h.kind=='K') CHECK(r.data.size()==frame.size()+1 && r.data.mid(1)==frame && r.h.callFrom=="W1AW-7");
  a.clear();
  // m again: it is a switch; only the raw frame is left
  a.ask('m');
  settle();
  CHECK(s.send(frame)==1);
  a.poll(200);
  CHECK(a.count('K')==1 && a.got.size()==1);
  a.clear();

  // a second program has its own switches
  CHECK(b.connectTo(port));
  settle();
  CHECK(s.clientCount()==2);
  CHECK(s.send(frame)==1);          // only a is asking
  a.poll(200);b.poll(100);
  CHECK(a.got.size()==1 && b.got.isEmpty());   // and b gets nothing it did not ask for, nor an old frame
  a.clear();
  b.ask('m');
  settle();
  CHECK(s.send(frame)==2);
  a.poll(200);b.poll(200);
  CHECK(a.count('K')==1 && a.got.size()==1 && b.count('U')==1 && b.got.size()==1);
  a.clear();b.clear();

  // a request to transmit is read and dropped: the connection stays, nothing is answered
  a.ask('M',QByteArray("hello"));
  a.ask('V',QByteArray("hello"));
  a.ask('K',QByteArray(40,'x'));
  a.ask('C');
  a.poll(200);
  CHECK(a.got.isEmpty() && s.clientCount()==2);

  // garbage with a length that is far too long: that program is let go, the other stays
  {
    agwHeader h;
    h.kind='M';
    QByteArray huge=agwBuild(h,QByteArray());
    huge[28]=(char)0xFF;huge[29]=(char)0xFF;huge[30]=(char)0xFF;huge[31]=0x7F;
    a.sock.write(huge);a.sock.flush();
    settle();settle();
    CHECK(s.clientCount()==1);
    b.ask('R');
    b.poll(200);
    CHECK(b.count('R')==1);
  }

  // not an AX.25 frame: nothing sent, nothing breaks
  CHECK(s.send(QByteArray("junk"))==0);
  CHECK(s.configure(false,0));
  settle();
  b.poll(100);
  CHECK(b.sock.state()!=QAbstractSocket::ConnectedState);
}

int main(int argc,char **argv)
{
  QCoreApplication app(argc,argv);
  testFrames();
  testServer();
  if(failures) {printf("%d FAILED\n",failures);return 1;}
  printf("all passed\n");
  return 0;
}
