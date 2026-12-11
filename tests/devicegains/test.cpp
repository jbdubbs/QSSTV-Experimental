// The receive gain per input device (issue #238): store, load, the range, negative gains, 0 dB is no entry, names with / and \ , the migration.
// Built and run by tests/devicegains/build.sh (only devicegains.cpp is compiled; the globals are the test's own).
#include <QCoreApplication>
#include <QSettings>
#include <QTemporaryDir>
#include <cstdio>
#include "devicegains.h"

double rxGainDb=0.0;
QString inputAudioDevice;

static int failures=0;
#define CHECK(c) do{ if(!(c)){ printf("FAIL line %d: %s\n",__LINE__,#c); failures++; } }while(0)

int main(int argc,char **argv)
{
  QCoreApplication app(argc,argv);
  QCoreApplication::setOrganizationName("devicegainstest");
  QCoreApplication::setApplicationName("devicegainstest");
  QTemporaryDir dir;
  QSettings::setPath(QSettings::NativeFormat,QSettings::UserScope,dir.path());
  QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,dir.path());
  QSettings::setDefaultFormat(QSettings::IniFormat);

  const QString usb="USB audio: Digirig/Mobile \\ 1";   // a slash and a backslash in a name
  const QString mic="Phone microphone";

  // the range
  CHECK(gainOk(-30) && gainOk(30) && gainOk(0) && !gainOk(-30.5) && !gainOk(31));

  // migration: the gain in use belongs to the device in use, once
  inputAudioDevice=usb; rxGainDb=-12;
  migrateDeviceGains();
  CHECK(deviceGain(usb)==-12);
  rxGainDb=7; migrateDeviceGains();   // a second time does nothing
  CHECK(deviceGain(usb)==-12);

  // another device has its own gain, 0 when none was chosen
  inputAudioDevice=mic; loadDeviceGain();
  CHECK(rxGainDb==0);
  storeDeviceGain(mic,18);
  inputAudioDevice=usb; loadDeviceGain();
  CHECK(rxGainDb==-12);
  inputAudioDevice=mic; loadDeviceGain();
  CHECK(rxGainDb==18);

  // the limits are stored, what is outside them is not
  storeDeviceGain(usb,-30); CHECK(deviceGain(usb)==-30);
  storeDeviceGain(usb,30);  CHECK(deviceGain(usb)==30);
  storeDeviceGain(usb,-31); CHECK(deviceGain(usb)==30);   // refused, the old one stays
  storeDeviceGain(usb,-5);  CHECK(deviceGain(usb)==-5);

  // 0 dB is no entry; the other device stays; the table shrinks without a tail
  storeDeviceGain(usb,0);
  CHECK(deviceGain(usb)==0);
  CHECK(deviceGain(mic)==18);
  { QSettings s; CHECK(s.value("DEVICEGAINS/rx/size").toInt()==1); }
  storeDeviceGain(mic,0);
  { QSettings s; CHECK(s.value("DEVICEGAINS/rx/size").toInt()==0); }

  // no device, no entry
  storeDeviceGain(QString(),10);
  CHECK(deviceGain(QString())==0);

  printf(failures ? "%d FAILED\n" : "all passed\n",failures);
  return failures?1:0;
}
