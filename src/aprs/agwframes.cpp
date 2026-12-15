#include "agwframes.h"
#include "ax25.h"

static void put32(QByteArray &b,int at,quint32 v)
{
  for(int i=0;i<4;i++) b[at+i]=(char)((v>>(8*i))&0xFF);
}

static quint32 get32(const QByteArray &b,int at)
{
  quint32 v=0;
  for(int i=0;i<4;i++) v|=(quint32)(quint8)b.at(at+i)<<(8*i);
  return v;
}

static void putCall(QByteArray &b,int at,const QByteArray &call)
{
  const QByteArray c=call.left(9);   // 10 bytes with the NUL
  for(int i=0;i<c.size();i++) b[at+i]=c.at(i);
}

static QByteArray getCall(const QByteArray &b,int at)
{
  QByteArray c=b.mid(at,10);
  const int z=c.indexOf('\0');
  if(z>=0) c.truncate(z);
  return c;
}

QByteArray agwBuild(const agwHeader &h,const QByteArray &data)
{
  QByteArray b(AGW_HEADER_SIZE,'\0');
  b[0]=(char)h.port;
  b[4]=h.kind;
  b[6]=(char)h.pid;
  putCall(b,8,h.callFrom);
  putCall(b,18,h.callTo);
  put32(b,28,(quint32)data.size());
  return b+data;
}

QList<agwRequest> agwParseRequests(QByteArray &pending,const QByteArray &incoming,bool &bad)
{
  QList<agwRequest> out;
  bad=false;
  pending+=incoming;
  while(pending.size()>=AGW_HEADER_SIZE)
    {
      const quint32 len=get32(pending,28);
      if(len>(quint32)AGW_MAX_DATA)
        {
          bad=true;
          pending.clear();
          return out;
        }
      if(pending.size()<AGW_HEADER_SIZE+(int)len) break;
      agwRequest r;
      r.h.port=(quint8)pending.at(0);
      r.h.kind=pending.at(4);
      r.h.pid=(quint8)pending.at(6);
      r.h.callFrom=getCall(pending,8);
      r.h.callTo=getCall(pending,18);
      r.h.dataLen=len;
      r.data=pending.mid(AGW_HEADER_SIZE,(int)len);
      pending.remove(0,AGW_HEADER_SIZE+(int)len);
      out.append(r);
    }
  return out;
}

QByteArray agwAnswer(const agwRequest &r)
{
  agwHeader h;
  h.port=r.h.port;
  QByteArray data;
  switch(r.h.kind)
    {
    case 'R':   // version: 2005.127 (UI-View32 wants 2000.15 or later)
      h.kind='R';
      data=QByteArray(8,'\0');
      put32(data,0,2005);
      put32(data,4,127);
      break;
    case 'G':   // the ports: how many, then the name of each, each ending in ;
      h.kind='G';
      data=QByteArray("1;Port1 QSSTV-Experimental Mic-E;");
      data.append('\0');
      break;
    case 'g':   // what a port can do: values to keep the program content, nothing here is a radio
      h.kind='g';
      data=QByteArray(12,'\0');
      data[0]=0;                  // 1200 baud
      data[1]=1;                  // traffic level
      data[2]=0x19;               // TX delay
      data[3]=4;                  // TX tail
      data[4]=(char)0xC8;         // persistence
      data[5]=4;                  // slot time
      data[6]=7;                  // maximum frames
      data[7]=0;                  // connections
      put32(data,8,1);            // bytes waiting
      break;
    case 'X':   // register a call sign: a success, nothing is ever connected (this side only listens)
      h.kind='X';
      h.callFrom=r.h.callFrom;
      data=QByteArray(1,'\x01');
      break;
    case 'y':   // frames waiting for the port: none
      h.kind='y';
      data=QByteArray(4,'\0');
      break;
    default:
      return QByteArray();
    }
  return agwBuild(h,data);
}

QByteArray agwRawFrame(const QByteArray &frame)
{
  ax25Packet p;
  if(!ax25Parse(frame,p)) return QByteArray();
  agwHeader h;
  h.port=0;
  h.kind='K';
  h.callFrom=p.source.text().toLatin1();
  h.callTo=p.destination.text().toLatin1();
  return agwBuild(h,QByteArray(1,'\0')+frame);   // the first byte is the TNC port (port << 4)
}

QByteArray agwMonitorText(const QByteArray &frame,const QTime &when)
{
  ax25Packet p;
  if(!ax25Parse(frame,p)) return QByteArray();
  QByteArray t=" 1:Fm "+p.source.text().toLatin1()+" To "+p.destination.text().toLatin1();
  if(!p.path.isEmpty())
    {
      int lastRepeated=-1;
      for(int i=0;i<p.path.size();i++) if(p.path.at(i).repeated) lastRepeated=i;
      t+=" Via ";
      for(int i=0;i<p.path.size();i++)
        {
          if(i>0) t+=",";
          t+=p.path.at(i).text().toLatin1();
          if(i==lastRepeated) t+="*";
        }
    }
  t+=" <UI pid="+QByteArray::number(p.pid,16).toUpper().rightJustified(2,'0')+" Len="+QByteArray::number(p.info.size())+" >";
  t+="["+when.toString("HH:mm:ss").toLatin1()+"]\r";
  t+=p.info;
  t+="\r";
  return t;
}

QByteArray agwMonitorFrame(const QByteArray &frame,const QTime &when)
{
  ax25Packet p;
  if(!ax25Parse(frame,p)) return QByteArray();
  agwHeader h;
  h.port=0;
  h.kind='U';
  h.pid=(quint8)p.pid;
  h.callFrom=p.source.text().toLatin1();
  h.callTo=p.destination.text().toLatin1();
  QByteArray text=agwMonitorText(frame,when);
  text.append('\0');   // the length includes this
  return agwBuild(h,text);
}
