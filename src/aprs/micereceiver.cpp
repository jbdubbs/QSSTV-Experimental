#include "micereceiver.h"
#include "ax25.h"
#include "gpsconfig.h"
#include "nmeaparser.h"
#include "pictureposition.h"
#include "appdefs.h"
#include <QStringList>

micEReceiver::micEReceiver() : rx1200(SAMPLERATE,1200), rx300(SAMPLERATE,300)
{
  auto onFrame=[this](const QByteArray &frame)
    {
      // the same packet again soon: the receiver reads the start of a picture twice (it rewinds to the sync pulse)
      if(frame==lastFrame && samples-lastAt<(unsigned long long)SAMPLERATE*10) return;
      ax25Packet p;
      miceInfo m;
      if(!ax25Parse(frame,p) || !miceDecode(p,m)) return;
      lastFrame=frame;
      lastAt=samples;
      emit micEReceived(m.source.call,describe(m),picturePosition::record(m,QDateTime::currentDateTimeUtc()),frame);
    };
  rx1200.setFrameCallback(onFrame);
  rx300.setFrameCallback(onFrame);
}

void micEReceiver::reset()
{
  rx1200.reset();
  rx300.reset();
}

void micEReceiver::process(const float *audio,int count)
{
  samples+=count;
  rx1200.process(audio,count);
  rx300.process(audio,count);
}

QString micEReceiver::describe(const miceInfo &m)
{
  // one line for each part, so that the status of the Receive tab does not get wider with them
  QStringList l;
  l<<QString("Mic-E %1").arg(m.source.text());
  l<<miceMessageName(m.message,m.customNumber);
  l<<QString("%1 %2").arg(formatCoordinate(m.lat,true,gpsCoordFormat),formatCoordinate(m.lon,false,gpsCoordFormat));
  if(m.speedKnots>0) l<<QString("%1 kn %2°").arg(m.speedKnots).arg(m.courseDegrees);
  if(!m.text.isEmpty()) l<<m.text;
  return l.join('\n');
}
