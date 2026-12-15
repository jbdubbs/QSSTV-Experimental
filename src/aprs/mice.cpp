#include "mice.h"

#include <cmath>

// The symbols to choose from; any other pair of characters can be typed (miceSymbolValid). Numbered squares are the alternate-table
// symbol A (a box) with the digit as its overlay character, which is what goes in the table position.
const miceSymbol miceSymbols[]=
{
  {QT_TR_NOOP("Car"),'/','>'},
  {QT_TR_NOOP("Person"),'/','['},
  {QT_TR_NOOP("House (VHF)"),'/','-'},
  {QT_TR_NOOP("House (HF)"),'\\','-'},
  {QT_TR_NOOP("SSTV monitor"),'/','T'},
  {QT_TR_NOOP("Numbered square 0"),'0','A'},
  {QT_TR_NOOP("Numbered square 1"),'1','A'},
  {QT_TR_NOOP("Numbered square 2"),'2','A'},
  {QT_TR_NOOP("Numbered square 3"),'3','A'},
  {QT_TR_NOOP("Numbered square 4"),'4','A'},
  {QT_TR_NOOP("Numbered square 5"),'5','A'},
  {QT_TR_NOOP("Numbered square 6"),'6','A'},
  {QT_TR_NOOP("Numbered square 7"),'7','A'},
  {QT_TR_NOOP("Numbered square 8"),'8','A'},
  {QT_TR_NOOP("Numbered square 9"),'9','A'},
  {QT_TR_NOOP("Bicycle"),'/','b'},
  {QT_TR_NOOP("Motorcycle"),'/','<'},
  {QT_TR_NOOP("Van"),'/','v'},
  {QT_TR_NOOP("Truck"),'/','k'},
  {QT_TR_NOOP("Jeep"),'/','j'},
  {QT_TR_NOOP("Yacht"),'/','Y'},
  {QT_TR_NOOP("Small aircraft"),'/','\''},
  {QT_TR_NOOP("Helicopter"),'/','X'},
  {QT_TR_NOOP("Balloon"),'/','O'},
  {QT_TR_NOOP("Recreational vehicle"),'/','R'},
  {QT_TR_NOOP("Bus"),'/','U'},
  {QT_TR_NOOP("Ambulance"),'/','a'},
  {QT_TR_NOOP("Fire truck"),'/','f'},
  {QT_TR_NOOP("Eyeball (events)"),'/','E'},
  {QT_TR_NOOP("ATV"),'/','V'},
  {QT_TR_NOOP("Incident command post"),'/','c'},
  {QT_TR_NOOP("Aid station"),'/','A'},
};
const int miceSymbolCount=sizeof(miceSymbols)/sizeof(miceSymbols[0]);

bool miceSymbolValid(char table,char code)
{
  const bool tableOk=table=='/' || table=='\\' || (table>='0' && table<='9') || (table>='A' && table<='Z');
  return tableOk && code>=0x21 && code<=0x7E;
}

int miceSymbolIndexOf(char table,char code)
{
  for(int i=0;i<miceSymbolCount;i++)
    {
      if(miceSymbols[i].table==table && miceSymbols[i].code==code) return i;
    }
  return -1;
}

// the list the symbol was chosen from before the symbol became two typed characters (the setting was its index)
QString miceLegacySymbolChars(int index)
{
  static const char *old[]={"/>","/[","/-","/b","/<","/v","/k","/j","/Y","/'"};
  if(index<0 || index>=(int)(sizeof(old)/sizeof(old[0]))) return QString(MICE_DEFAULT_SYMBOL);
  return QString::fromLatin1(old[index]);
}

QString miceMessageName(int message,int customNumber)
{
  static const char *names[]={"Off Duty","En Route","In Service","Returning","Committed","Special","Priority","Emergency"};
  if(message>=MICE_OFFDUTY && message<=MICE_EMERGENCY) return QString::fromLatin1(names[message]);
  if(message==MICE_CUSTOM) return QString("Custom %1").arg(customNumber);
  return QString();
}

namespace
{
// message bits A B C of a standard message: M0 is 111, M1 110 ... M6 001, Emergency 000
int messageBits(int message) {return 7-message;}

char destChar(int digit,bool bit) {return (char)((bit?'P':'0')+digit);}
}

QString miceCallsignProblem(const QString &callsign)
{
  const QString call=callsign.trimmed().toUpper().section('-',0,0);
  if(call.isEmpty()) return "the call sign is empty (set it in Configuration > Operator)";
  if(call=="NOCALL") return "the call sign is NOCALL (set yours in Configuration > Operator)";
  ax25Address a;
  a.call=call;
  if(!ax25ValidAddress(a)) return QString("the call sign %1 cannot be sent in an APRS packet (1 to 6 letters and digits)").arg(call);
  return QString();
}

bool miceEncode(const miceInfo &info,QByteArray &frame,QString *err)
{
  if(info.message<MICE_OFFDUTY || info.message>MICE_EMERGENCY)
    {
      if(err) *err="only the standard Mic-E messages can be sent";
      return false;
    }
  if(!(info.lat>=-90.0 && info.lat<=90.0 && info.lon>=-180.0 && info.lon<180.0)) // 180 W is the edge of the encodable range
    {
      if(err) *err="position out of range";
      return false;
    }
  const bool north=info.lat>=0;
  const bool west=info.lon<0;
  const int latTotal=(int)std::floor(std::fabs(info.lat)*6000.0+0.5);   // hundredths of a minute
  const int lonTotal=(int)std::floor(std::fabs(info.lon)*6000.0+0.5);
  if(latTotal>90*6000 || lonTotal>179*6000+5999)
    {
      if(err) *err="position out of range";
      return false;
    }
  const int latDeg=latTotal/6000,latMin=(latTotal%6000)/100,latHun=latTotal%100;
  const int lonDeg=lonTotal/6000,lonMin=(lonTotal%6000)/100,lonHun=lonTotal%100;

  const int bits=messageBits(info.message);
  const int digits[6]={latDeg/10,latDeg%10,latMin/10,latMin%10,latHun/10,latHun%10};
  bool lonOffset=false;
  int d;
  if(lonDeg<=9) {lonOffset=true;d=lonDeg+90;}
  else if(lonDeg<=99) d=lonDeg;
  else if(lonDeg<=109) {lonOffset=true;d=lonDeg-20;}
  else {lonOffset=true;d=lonDeg-100;}

  QByteArray dest(6,'0');
  dest[0]=destChar(digits[0],(bits&4)!=0);
  dest[1]=destChar(digits[1],(bits&2)!=0);
  dest[2]=destChar(digits[2],(bits&1)!=0);
  dest[3]=destChar(digits[3],north);
  dest[4]=destChar(digits[4],lonOffset);
  dest[5]=destChar(digits[5],west);

  // speed and course; a station at rest sends what the Kenwood radios send: speed 0 as 800, course 0 as 400
  int speed=info.speedKnots,course=info.courseDegrees;
  if(speed<0 || speed>799 || course<0 || course>360)
    {
      if(err) *err="speed or course out of range";
      return false;
    }
  speed+=800;
  if(course<400) course+=400;
  QByteArray inf;
  inf.append('`');
  inf.append((char)(d+28));
  inf.append((char)((lonMin<10?lonMin+60:lonMin)+28));
  inf.append((char)(lonHun+28));
  inf.append((char)(speed/10+28));
  inf.append((char)((speed%10)*10+course/100+28));
  inf.append((char)(course%100+28));
  inf.append(info.symbolCode);
  inf.append(info.symbolTable);
  inf.append(info.text.toLatin1());

  ax25Packet p;
  p.destination.call=QString::fromLatin1(dest);
  p.source=info.source;
  p.path=info.path;
  p.info=inf;
  return ax25Build(p,frame,err);
}

bool miceDecode(const ax25Packet &p,miceInfo &out)
{
  if(p.info.size()<9) return false;
  const char dti=p.info.at(0);
  if(dti!='`' && dti!='\'' && dti!=0x1C && dti!=0x1D) return false;
  const QString dest=p.destination.call;
  if(dest.size()!=6) return false;
  int digit[6];
  bool bit[6];
  bool stdBit[3]={false,false,false},customBit[3]={false,false,false};
  for(int i=0;i<6;i++)
    {
      const char c=dest.at(i).toLatin1();
      if(c>='0' && c<='9') {digit[i]=c-'0';bit[i]=false;}
      else if(c>='A' && c<='J' && i<3) {digit[i]=c-'A';bit[i]=true;if(i<3) customBit[i]=true;}
      else if(c=='K' && i<3) {digit[i]=0;bit[i]=true;customBit[i]=true;}
      else if(c=='L') {digit[i]=0;bit[i]=false;}
      else if(c>='P' && c<='Y') {digit[i]=c-'P';bit[i]=true;if(i<3) stdBit[i]=true;}
      else if(c=='Z') {digit[i]=0;bit[i]=true;if(i<3) stdBit[i]=true;}
      else return false;
    }
  miceInfo r;
  const int latDeg=digit[0]*10+digit[1],latMin=digit[2]*10+digit[3],latHun=digit[4]*10+digit[5];
  if(latDeg>90 || latMin>59) return false;
  r.lat=latDeg+(latMin+latHun/100.0)/60.0;
  if(!bit[3]) r.lat=-r.lat;
  const bool lonOffset=bit[4];
  const bool west=bit[5];

  const quint8 *b=(const quint8 *)p.info.constData();
  if(b[1]<28 || b[2]<28 || b[3]<28 || b[4]<28 || b[5]<28 || b[6]<28) return false;
  int d=b[1]-28;
  if(lonOffset) d+=100;
  if(d>=190 && d<=199) d-=190;
  else if(d>=180 && d<=189) d-=80;
  int m=b[2]-28;
  if(m>=60) m-=60;
  const int h=b[3]-28;
  if(d>179 || m>59 || h>99) return false;
  r.lon=d+(m+h/100.0)/60.0;
  if(west) r.lon=-r.lon;

  int speed=(b[4]-28)*10+(b[5]-28)/10;
  int course=((b[5]-28)%10)*100+(b[6]-28);
  if(speed>=800) speed-=800;
  if(course>=400) course-=400;
  r.speedKnots=speed;
  r.courseDegrees=course;
  r.symbolCode=(char)b[7];
  r.symbolTable=(char)b[8];

  // the message: A B C from the first three characters
  const int nStd=(int)stdBit[0]+(int)stdBit[1]+(int)stdBit[2];
  const int nCustom=(int)customBit[0]+(int)customBit[1]+(int)customBit[2];
  const int bits=(bit[0]?4:0)|(bit[1]?2:0)|(bit[2]?1:0);
  if(nStd>0 && nCustom>0) r.message=MICE_UNKNOWN;
  else if(nCustom>0 && bits!=0)
    {
      r.message=MICE_CUSTOM;
      r.customNumber=7-bits;
    }
  else r.message=7-bits;   // standard (no bit set is the Emergency message)

  QByteArray rest=p.info.mid(9);
  if(!rest.isEmpty())
    {
      const char c=rest.at(0);
      if(c==' ' || c=='>' || c==']' || c=='`' || c=='\'' || c=='_')
        {
          r.hasType=true;
          r.typeByte=c;
          rest=rest.mid(1);
        }
    }
  // the text may carry a Base-91 altitude "xxx}" (APRS 10): left in the text, it is only shown
  r.text=QString::fromLatin1(rest).trimmed();
  r.source=p.source;
  r.path=p.path;
  out=r;
  return true;
}
