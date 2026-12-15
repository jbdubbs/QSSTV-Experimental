#include "ax25.h"

#include <QRegularExpression>
#include <QStringList>

quint16 ax25Crc(const QByteArray &data)
{
  quint16 crc=0xFFFF;
  for(char ch:data)
    {
      crc^=(quint8)ch;
      for(int i=0;i<8;i++) crc=(crc&1)? (crc>>1)^0x8408 : (crc>>1);
    }
  return crc^0xFFFF;
}

bool ax25ValidAddress(const ax25Address &a)
{
  if(a.call.isEmpty() || a.call.size()>6 || a.ssid<0 || a.ssid>15) return false;
  for(QChar c:a.call)
    {
      if(!((c>=QLatin1Char('A') && c<=QLatin1Char('Z')) || (c>=QLatin1Char('0') && c<=QLatin1Char('9')))) return false;
    }
  return true;
}

bool ax25ParseAddress(const QString &text,ax25Address &a)
{
  const QString t=text.trimmed().toUpper();
  const int dash=t.indexOf('-');
  ax25Address r;
  if(dash<0) r.call=t;
  else
    {
      r.call=t.left(dash);
      bool ok=false;
      r.ssid=t.mid(dash+1).toInt(&ok);
      if(!ok) return false;
    }
  if(!ax25ValidAddress(r)) return false;
  a=r;
  return true;
}

bool ax25ParsePath(const QString &text,QList<ax25Address> &path)
{
  QList<ax25Address> r;
  const QStringList parts=text.split(QRegularExpression("[,\\s]+"),Qt::SkipEmptyParts);
  if(parts.size()>8) return false;
  for(const QString &s:parts)
    {
      ax25Address a;
      if(!ax25ParseAddress(s,a)) return false;
      r.append(a);
    }
  path=r;
  return true;
}

namespace
{
void putAddress(QByteArray &out,const ax25Address &a,bool last,bool commandBit)
{
  QByteArray b(7,' ');
  for(int i=0;i<a.call.size();i++) b[i]=a.call.at(i).toLatin1();
  for(int i=0;i<6;i++) b[i]=(char)((quint8)b[i]<<1);
  quint8 s=0x60|((a.ssid&0x0F)<<1);
  if(commandBit || a.repeated) s|=0x80;
  if(last) s|=0x01;
  b[6]=(char)s;
  out.append(b);
}

bool getAddress(const QByteArray &f,int pos,ax25Address &a,bool &last)
{
  QString call;
  for(int i=0;i<6;i++)
    {
      const quint8 c=(quint8)f.at(pos+i);
      if(c&1) return false;
      const char ch=(char)(c>>1);
      if(ch!=' ') call.append(QLatin1Char(ch));
    }
  const quint8 s=(quint8)f.at(pos+6);
  a.call=call;
  a.ssid=(s>>1)&0x0F;
  a.repeated=(s&0x80)!=0;
  last=(s&1)!=0;
  return !call.isEmpty();
}
}

bool ax25Build(const ax25Packet &p,QByteArray &frame,QString *err)
{
  if(!ax25ValidAddress(p.destination) || !ax25ValidAddress(p.source))
    {
      if(err) *err=QString("invalid AX.25 address %1 > %2").arg(p.source.text(),p.destination.text());
      return false;
    }
  if(p.path.size()>8)
    {
      if(err) *err="too many digipeaters";
      return false;
    }
  for(const ax25Address &d:p.path)
    {
      if(!ax25ValidAddress(d))
        {
          if(err) *err=QString("invalid digipeater %1").arg(d.text());
          return false;
        }
    }
  QByteArray f;
  putAddress(f,p.destination,false,true);
  putAddress(f,p.source,p.path.isEmpty(),false);
  for(int i=0;i<p.path.size();i++) putAddress(f,p.path.at(i),i==p.path.size()-1,false);
  f.append((char)p.control);
  f.append((char)p.pid);
  f.append(p.info);
  frame=f;
  return true;
}

bool ax25Parse(const QByteArray &frame,ax25Packet &p)
{
  if(frame.size()<16) return false;   // two addresses, control and PID
  ax25Packet r;
  bool last=false;
  if(!getAddress(frame,0,r.destination,last) || last) return false;
  if(!getAddress(frame,7,r.source,last)) return false;
  int pos=14;
  while(!last)
    {
      if(r.path.size()>=8 || pos+7>frame.size()-2) return false;
      ax25Address d;
      if(!getAddress(frame,pos,d,last)) return false;
      r.path.append(d);
      pos+=7;
    }
  if(pos+2>frame.size()) return false;
  r.control=(quint8)frame.at(pos);
  r.pid=(quint8)frame.at(pos+1);
  if((r.control&0xEF)!=0x03) return false;   // UI frames only (the poll/final bit is ignored)
  r.info=frame.mid(pos+2);
  p=r;
  return true;
}

QVector<bool> ax25Tones(const QByteArray &frame,int preambleFlags,int tailFlags)
{
  QVector<bool> raw;   // data bits as they go on the line before NRZI
  auto flag=[&raw]()
    {
      static const int f[8]={0,1,1,1,1,1,1,0};
      for(int i=0;i<8;i++) raw.append(f[i]!=0);
    };
  for(int i=0;i<preambleFlags;i++) flag();
  QByteArray withFcs=frame;
  const quint16 crc=ax25Crc(frame);
  withFcs.append((char)(crc&0xFF));
  withFcs.append((char)(crc>>8));
  int ones=0;
  for(char ch:withFcs)
    {
      for(int i=0;i<8;i++)
        {
          const bool bit=(((quint8)ch>>i)&1)!=0;   // least significant bit first
          raw.append(bit);
          if(bit)
            {
              if(++ones==5)
                {
                  raw.append(false);   // bit stuffing
                  ones=0;
                }
            }
          else ones=0;
        }
    }
  for(int i=0;i<tailFlags;i++) flag();
  QVector<bool> tones;
  tones.reserve(raw.size());
  bool space=false;
  for(bool bit:raw)
    {
      if(!bit) space=!space;   // NRZI: a 0 changes the tone
      tones.append(space);
    }
  return tones;
}

QByteArray kissEncode(const QByteArray &frame)
{
  const char FEND=(char)0xC0,FESC=(char)0xDB,TFEND=(char)0xDC,TFESC=(char)0xDD;
  QByteArray out;
  out.reserve(frame.size()+8);
  out.append(FEND);
  out.append((char)0x00);
  for(char c:frame)
    {
      if(c==FEND) {out.append(FESC);out.append(TFEND);}
      else if(c==FESC) {out.append(FESC);out.append(TFESC);}
      else out.append(c);
    }
  out.append(FEND);
  return out;
}

QList<QByteArray> kissDecode(QByteArray &pending,const QByteArray &incoming)
{
  const quint8 FEND=0xC0,FESC=0xDB,TFEND=0xDC,TFESC=0xDD;
  QList<QByteArray> frames;
  for(char ch:incoming)
    {
      const quint8 c=(quint8)ch;
      if(c==FEND)
        {
          // the first byte is the command (low nibble 0 = data); the port is the high nibble
          if(pending.size()>1 && ((quint8)pending.at(0)&0x0F)==0) frames.append(pending.mid(1));
          pending.clear();
        }
      else pending.append(ch);
    }
  // un-escape the frames that were found (done after the split, so an escape cannot straddle two frames)
  for(QByteArray &f:frames)
    {
      QByteArray u;
      u.reserve(f.size());
      for(int i=0;i<f.size();i++)
        {
          const quint8 c=(quint8)f.at(i);
          if(c==FESC && i+1<f.size())
            {
              const quint8 n=(quint8)f.at(++i);
              u.append((char)(n==TFEND ? FEND : n==TFESC ? FESC : n));
            }
          else u.append((char)c);
        }
      f=u;
    }
  return frames;
}
