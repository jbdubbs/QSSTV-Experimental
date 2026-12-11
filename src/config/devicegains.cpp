#include "devicegains.h"
#include "soundconfig.h"
#include <QSettings>
#include <QVector>
#include <math.h>

bool gainOk(double db) {return db>=rxGainMinDb && db<=rxGainMaxDb;}

namespace
{
struct entry
{
  QString device;
  double gain;
};

const char *groupName="DEVICEGAINS/rx";

QVector<entry> readAll()
{
  QVector<entry> list;
  QSettings s;
  const int n=s.beginReadArray(groupName);
  for(int i=0;i<n;i++)
    {
      s.setArrayIndex(i);
      entry e;
      e.device=s.value("device").toString();
      e.gain=s.value("gain").toDouble();
      if(!e.device.isEmpty() && gainOk(e.gain) && e.gain!=0.0) list.append(e);
    }
  s.endArray();
  return list;
}

void writeAll(const QVector<entry> &list)
{
  QSettings s;
  s.remove(groupName);   // an array that got shorter must not leave its old tail behind
  s.beginWriteArray(groupName,list.size());
  for(int i=0;i<list.size();i++)
    {
      s.setArrayIndex(i);
      s.setValue("device",list[i].device);
      s.setValue("gain",list[i].gain);
    }
  s.endArray();
}

int find(const QVector<entry> &list,const QString &device)
{
  for(int i=0;i<list.size();i++) if(list[i].device==device) return i;
  return -1;
}
}

double deviceGain(const QString &device)
{
  const QVector<entry> list=readAll();
  const int i=find(list,device);
  return i<0 ? 0.0 : list[i].gain;
}

void storeDeviceGain(const QString &device,double db)
{
  if(device.isEmpty() || !gainOk(db)) return;
  QVector<entry> list=readAll();
  const int i=find(list,device);
  if(db==0.0)
    {
      if(i<0) return;
      list.removeAt(i);
    }
  else if(i>=0) list[i].gain=db;
  else list.append(entry{device,db});
  writeAll(list);
}

void loadDeviceGain()
{
  rxGainDb=deviceGain(inputAudioDevice);
}

void migrateDeviceGains()
{
  QSettings s;
  if(s.value("DEVICEGAINS/migrated",false).toBool()) return;
  // the gain in use was chosen for the device in use
  if(rxGainDb!=0.0) storeDeviceGain(inputAudioDevice,rxGainDb);
  s.setValue("DEVICEGAINS/migrated",true);
}
