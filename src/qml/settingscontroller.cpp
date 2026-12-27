#include "settingscontroller.h"
#include "appglobal.h"
#include "appmodel.h"
#include "configdialog.h"
#include "calibrationcontroller.h"
#include "configparams.h"
#include "deviceclocks.h"
#include "devicegains.h"
#include "directoriesconfig.h"
#include "gpsconfig.h"
#include "mice.h"
#include "kissserver.h"
#include "agwserver.h"
#include "qmlui.h"
#include "cwconfig.h"
#include "gpsreader.h"
#include "waterfallconfig.h"
#include "mainwindow.h"
#include "soundbase.h"
#include "soundconfig.h"
#include "soundqtmultimedia.h"
#include "guiconfig.h"
#include "nmeaparser.h"
#include "operatorconfig.h"
#include "rigcontrol.h"
#include "serialports.h"
#include "platformfiles.h"
#include "applog.h"
#ifdef Q_OS_ANDROID
#include "androidusb.h"
#endif
#include "rxwidget.h"
#include "txcontroller.h"
#include "txwidget.h"
#include <QComboBox>
#include <QVariantMap>
#include <QJSEngine>
#include <QQmlEngine>
#include <QSettings>
#include <QTimer>

static SettingsController *theSettings=nullptr;

SettingsController::SettingsController(QObject *parent):QObject(parent)
{
  connect(&kissServer::instance(),&kissServer::statusChanged,this,&SettingsController::positionChanged);
  connect(&agwServer::instance(),&agwServer::statusChanged,this,&SettingsController::positionChanged);
  if(gpsReaderPtr)
    {
      connect(gpsReaderPtr,&gpsReader::positionUpdated,this,[this](double lat,double lon)
        {
          m_lat=lat; m_lon=lon; m_haveFix=true; m_trackState=gpsReader::TRACKFIXED; m_gpsReason.clear();
          emit positionChanged();
        });
      connect(gpsReaderPtr,&gpsReader::trackingState,this,[this](int state,const QString &reason)
        {
          m_trackState=state; m_gpsReason=reason;
          if(state!=gpsReader::TRACKFIXED) m_haveFix=false;
          emit positionChanged();
        });
    }
  // the city and state lookup of the Transmit tab (also asked for by the tracking and by typed-in coordinates): the Position page shows what it does
  if(txWidgetPtr) connect(txWidgetPtr,&txWidget::placeStateChanged,this,&SettingsController::positionChanged);
}

SettingsController *SettingsController::instance()
{
  if(!theSettings) theSettings=new SettingsController;
  return theSettings;
}

SettingsController *SettingsController::create(QQmlEngine *,QJSEngine *)
{
  QJSEngine::setObjectOwnership(instance(),QJSEngine::CppOwnership);
  return instance();
}

// the globals hold "NOCALL" and the like until the operator fills them in: the page shows those as empty fields
static QString shown(const QString &s,const char *placeholder) {return s==QLatin1String(placeholder) ? QString() : s;}

QString SettingsController::callsign() const {return shown(myCallsign,"NOCALL");}
QString SettingsController::firstName() const {return shown(myFirstname,"NOFIRSTNAME");}
QString SettingsController::lastName() const {return shown(myLastname,"NONAME");}
QString SettingsController::qth() const {return shown(myQth,"NOWHERE");}
QString SettingsController::locator() const {return shown(myLocator,"NOLOCATOR");}

void SettingsController::saveOperator()
{
  QSettings qSettings;
  qSettings.beginGroup("PERSONAL");
  qSettings.setValue("callsign",myCallsign);
  qSettings.setValue("qth",myQth);
  qSettings.setValue("lastname",myLastname);
  qSettings.setValue("firstname",myFirstname);
  qSettings.setValue("locator",myLocator);
  qSettings.endGroup();
  emit operatorChanged();
  emit TxController::instance()->detailsChanged();   // the Transmit screen shows the call sign in its details line
}

void SettingsController::setCallsign(const QString &s)
{
  const QString old=callsign();   // what the page showed: empty while it is "NOCALL"
  const QString v=s.trimmed().toUpper();
  myCallsign=v.isEmpty() ? QStringLiteral("NOCALL") : v;
  saveOperator();
  // The CW tool and the CW at the end of a picture send the "Text sent as CW", which is empty on a new install and would be silence. It follows
  // the call sign until the operator writes a text of their own: empty or still the old call sign (CW has no case) is replaced, anything else is kept (#192).
  const QString now=callsign();
  if((::cwText.isEmpty() || ::cwText.compare(old,Qt::CaseInsensitive)==0) && ::cwText!=now) setCwText(now);
}

void SettingsController::setFirstName(const QString &s)
{
  const QString v=s.trimmed();
  myFirstname=v.isEmpty() ? QStringLiteral("NOFIRSTNAME") : v;
  saveOperator();
}

void SettingsController::setLastName(const QString &s)
{
  const QString v=s.trimmed();
  myLastname=v.isEmpty() ? QStringLiteral("NONAME") : v;
  saveOperator();
}

void SettingsController::setQth(const QString &s)
{
  const QString v=s.trimmed();
  myQth=v.isEmpty() ? QStringLiteral("NOWHERE") : v;
  saveOperator();
}

// a grid square is two letters, two digits, and optionally two letters and two digits more; it is kept as typed apart from the case of the letters
void SettingsController::setLocator(const QString &s)
{
  QString v=s.trimmed();
  if(v.length()>=2) v=v.left(2).toUpper()+v.mid(2,2)+v.mid(4,2).toLower()+v.mid(6);
  myLocator=v.isEmpty() ? QStringLiteral("NOLOCATOR") : v;
  saveOperator();
}

QString SettingsController::operatorSummary() const
{
  QStringList parts;
  if(!callsign().isEmpty()) parts<<callsign();
  if(!firstName().isEmpty()) parts<<firstName();
  return parts.isEmpty() ? tr("Not set") : parts.join(QStringLiteral(" · "));
}

// ---- pictures ----

QStringList SettingsController::imageFormats() const
{
  QStringList l;
  if(rxWidgetPtr)
    if(const QComboBox *c=rxWidgetPtr->findChild<QComboBox *>("defaultImageFormatComboBox"))
      for(int i=0;i<c->count();i++) l<<c->itemText(i);
  if(l.contains("jpg")) l.removeAll("jpeg");   // the same format under two names
  return l;
}

QString SettingsController::imageFormat() const {return ::defaultImageFormat;}

void SettingsController::setImageFormat(const QString &f)
{
  if(rxWidgetPtr)
    if(QComboBox *c=rxWidgetPtr->findChild<QComboBox *>("defaultImageFormatComboBox"))
      c->setCurrentText(f);   // the receive page saves it (slotGetParams)
  emit picturesChanged();
}

bool SettingsController::saveSent() const {return ::saveTXimages;}

void SettingsController::setSaveSent(bool on)
{
  ::saveTXimages=on;
  QSettings qSettings;
  qSettings.beginGroup("DIRECTORIES");
  qSettings.setValue("saveTXimages",on);
  qSettings.endGroup();
  emit picturesChanged();
}

QString SettingsController::picturesSummary() const
{
  return tr("Saved as %1").arg(::defaultImageFormat.toUpper());
}

// ---- position ----

bool SettingsController::gpsOn() const {return ::gpsEnabled && txWidgetPtr && txWidgetPtr->gpsTracks();}

void SettingsController::setGpsOn(bool on)
{
  ::gpsEnabled=on;
  QSettings qSettings;
  qSettings.beginGroup("GPS");
  qSettings.setValue("enabled",on);
  qSettings.endGroup();
  if(txWidgetPtr)
    {
      txWidgetPtr->gpsSettingsChanged();
      txWidgetPtr->setGpsTracking(on);   // the GPS button of the Transmit tab: the reader runs (the system asks for the permission) or stops
    }
  emit positionChanged();
}

bool SettingsController::placeLookup() const {return ::gpsPlaceLookup;}

void SettingsController::setPlaceLookup(bool on)
{
  ::gpsPlaceLookup=on;
  QSettings qSettings;
  qSettings.beginGroup("GPS");
  qSettings.setValue("placeLookup",on);
  qSettings.endGroup();
  if(on && txWidgetPtr) txWidgetPtr->lookupPlaceNow();   // switched on: the place is looked up at once, so the page shows it works (#188)
  emit positionChanged();
}

int SettingsController::coordFormat() const {return ::gpsCoordFormat==COORDDEGMIN ? 1 : 0;}

void SettingsController::setCoordFormat(int f)
{
  ::gpsCoordFormat=(f==1) ? COORDDEGMIN : COORDDECIMAL;
  QSettings qSettings;
  qSettings.beginGroup("GPS");
  qSettings.setValue("coordinateFormat",::gpsCoordFormat);
  qSettings.endGroup();
  if(txWidgetPtr) txWidgetPtr->positionFormatChanged();
  emit positionChanged();
}

int SettingsController::gpsState() const
{
  if(!gpsOn()) return 0;
  if(m_trackState==gpsReader::TRACKFAILED) return 3;
  if(m_haveFix && m_trackState==gpsReader::TRACKFIXED) return 2;
  return 1;
}

// the row "Location now": the city and state the pictures carry, or what the lookup is doing about it
QString SettingsController::placeSummary() const
{
  if(!txWidgetPtr) return QString();
  if(txWidgetPtr->placeLookupState()==txWidget::PLACELOOKING) return tr("Looking up the city and state");
  if(txWidgetPtr->placeLookupState()==txWidget::PLACEFAILED)
    return tr("Could not look it up: %1. It is tried again in a minute.").arg(txWidgetPtr->placeLookupReason());
  const QString place=txWidgetPtr->placeNow();
  if(!place.isEmpty()) return place;
  return m_haveFix ? tr("Looking up the city and state") : tr("Waiting for the position");
}

QString SettingsController::positionText() const
{
  if(!m_haveFix) return QString();
  if(::gpsCoordFormat==COORDDEGMIN)
    {
      auto dm=[](double v,char pos,char neg)
        {
          const char hemi=v>=0 ? pos : neg;
          v=qAbs(v);
          const int deg=int(v);
          return QStringLiteral("%1° %2' %3").arg(deg).arg((v-deg)*60.0,0,'f',2).arg(QLatin1Char(hemi));
        };
      return dm(m_lat,'N','S')+QStringLiteral(", ")+dm(m_lon,'E','W');
    }
  return QStringLiteral("%1, %2").arg(m_lat,0,'f',5).arg(m_lon,0,'f',5);
}

QString SettingsController::positionSummary() const
{
  if(!gpsOn()) return tr("GPS off");
  if(gpsState()==3) return tr("GPS on · no position");
  return ::gpsPlaceLookup ? tr("GPS on · city and state looked up") : tr("GPS on · from the phone");
}

// ---- audio and radio ----

QString SettingsController::audioSummary() const {return AppModel::instance()->routeText();}

QStringList SettingsController::inputDevices() const
{
  QStringList in,out;
  getCardList(in,out);
  return in;
}

QStringList SettingsController::outputDevices() const
{
  QStringList in,out;
  getCardList(in,out);
  return out;
}

QString SettingsController::inputDevice() const {return ::inputAudioDevice;}
QString SettingsController::outputDevice() const {return ::outputAudioDevice;}
int SettingsController::micPreset() const {return ::micPreset;}
int SettingsController::rxGainDb() const {return qRound(::rxGainDb);}
QString SettingsController::routeDetail() const {return soundIOPtr ? soundIOPtr->routeSummary() : QString();}
bool SettingsController::swapChannel() const {return ::swapChannel;}
bool SettingsController::duplicateChannel() const {return ::duplicateChannel;}
bool SettingsController::pttToneOtherChannel() const {return ::pttToneOtherChannel;}
bool SettingsController::cm108CardControls() const {return ::cm108CardControls;}

// the same keys the sound page writes; a changed device or microphone setting reopens the sound device (as OK in the classic dialog does)
void SettingsController::saveSound(const char *key,const QVariant &value,bool restart)
{
  QSettings qSettings;
  qSettings.beginGroup("SOUND");
  qSettings.setValue(key,value);
  qSettings.endGroup();
  if(restart && mainWindowPtr)
    QTimer::singleShot(0,mainWindowPtr,[]{mainWindowPtr->soundSettingsChanged();   // outside the tap that asked for it
                                           emit SettingsController::instance()->audioChanged();});
  emit audioChanged();
}

// another sound device brings its own clock (issue #194): the clock in use follows, in the settings and in the Configuration > Sound fields
static void useDeviceClocks()
{
  loadDeviceClocks();
  if(configDialogPtr) configDialogPtr->setSoundClocks(::rxClock,::txClock);
  QSettings s;
  s.beginGroup("SOUND");
  s.setValue("rxclock",::rxClock);
  s.setValue("txclock",::txClock);
  s.endGroup();
  if(CalibrationController::instance()) emit CalibrationController::instance()->clocksChanged();
}

void SettingsController::setInputDevice(const QString &d)
{
  if(d==::inputAudioDevice) return;
  ::inputAudioDevice=d;
  useDeviceClocks();
  loadDeviceGain();   // another input brings its own gain (#238)
  if(soundIOPtr) soundIOPtr->setRxGainDb(::rxGainDb);
  saveSound("rxGainDb",::rxGainDb,false);
  saveSound("inputAudioDevice",d,true);
}

void SettingsController::setOutputDevice(const QString &d)
{
  if(d==::outputAudioDevice) return;
  ::outputAudioDevice=d;
  useDeviceClocks();
  saveSound("outputAudioDevice",d,true);
}

void SettingsController::setMicPreset(int p)
{
  if(p<micPresetAuto || p>micPresetStandard || p==::micPreset) return;
  ::micPreset=p;
  saveSound("micPreset",p,true);   // the preset is chosen when the stream is opened
}

void SettingsController::setRxGainDb(int db)
{
  ::rxGainDb=qBound(int(rxGainMinDb),db,int(rxGainMaxDb));
  if(soundIOPtr) soundIOPtr->setRxGainDb(::rxGainDb);   // no reopening needed
  storeDeviceGain(::inputAudioDevice,::rxGainDb);        // the gain belongs to the input device (#238)
  saveSound("rxGainDb",::rxGainDb,false);
}

// the channels: the speaker stream has one channel or two (a key tone in the other one) and is chosen when it is opened, so those two reopen it; the swap is read as the audio goes
void SettingsController::setSwapChannel(bool on)
{
  if(on==::swapChannel) return;
  ::swapChannel=on;
  saveSound("swapChannel",on,false);
}

// read when the sound starts: it takes effect the next time the sound is started
void SettingsController::setCm108CardControls(bool on)
{
  if(on==::cm108CardControls) return;
  ::cm108CardControls=on;
  saveSound("cm108CardControls",on,false);
}

void SettingsController::setDuplicateChannel(bool on)
{
  if(on==::duplicateChannel) return;
  ::duplicateChannel=on;
  saveSound("duplicateChannel",on,true);
}

void SettingsController::setPttToneOtherChannel(bool on)
{
  if(on==::pttToneOtherChannel) return;
  ::pttToneOtherChannel=on;
  saveSound("pttToneOtherChannel",on,true);
}

// ---- radio control ----

QVariantList SettingsController::adapters() const
{
  QVariantList l;
#ifdef Q_OS_ANDROID
  for(const androidUsbPort &p:androidUsbPorts())
    {
      QVariantMap m;
      m["name"]=p.name;
      m["text"]=p.description.isEmpty() ? p.name : p.description;
      l.append(m);
    }
#else
  for(const serialPortChoice &p:serialPortList())
    {
      QVariantMap m;
      m["name"]=p.name;
      m["text"]=p.info.isEmpty() ? p.name : p.info;
      l.append(m);
    }
#endif
  return l;
}

QString SettingsController::adapter() const
{
  return rigControllerPtr ? rigControllerPtr->params()->serialPort : QString();
}

QString SettingsController::adapterText() const
{
  const QString a=adapter();
  for(const QVariant &v:adapters())
    if(v.toMap().value("name").toString()==a) return v.toMap().value("text").toString();
  return a.isEmpty() ? QString() : a;
}

void SettingsController::setAdapter(const QString &name)
{
  if(!rigControllerPtr) return;
  scatParams *cp=rigControllerPtr->params();
  cp->serialPort=name;
  cp->pttSerialPort=name;   // the same adapter carries the radio commands and the key line
  saveRadio();
}

QStringList SettingsController::radioModels() const
{
  static QStringList list;
  if(list.isEmpty() && rigControllerPtr)
    {
      QComboBox tmp;
      rigControllerPtr->getRadioList(&tmp);
      for(int i=0;i<tmp.count();i++) list<<tmp.itemText(i);
    }
  return list;
}

QString SettingsController::radioModel() const
{
  if(!rigControllerPtr) return QString();
  const scatParams *cp=rigControllerPtr->params();
  return cp->enableCAT ? cp->radioModel : QString();
}

QString SettingsController::radioModelText() const
{
  const QString m=radioModel().trimmed();
  return m;
}

void SettingsController::setRadioModel(const QString &model)
{
  if(!rigControllerPtr) return;
  scatParams *cp=rigControllerPtr->params();
  if(model.isEmpty())
    {
      cp->enableCAT=false;
    }
  else
    {
      cp->radioModel=model;
      cp->enableCAT=true;
      cp->enableSerialPTT=false;   // the key line of a CAT adapter is driven through the CAT port
      if(cp->pttType==RIG_PTT_NONE && cp->activeRTS) cp->pttType=RIG_PTT_SERIAL_RTS;
    }
  saveRadio();
}

int SettingsController::pttMode() const
{
  if(!rigControllerPtr) return 0;
  const scatParams *cp=rigControllerPtr->params();
  if(cp->enableCM108PTT) return 4;
  if(cp->enableSerialPTT) return (cp->activeRTS || cp->nactiveRTS) ? 1 : (cp->activeDTR || cp->nactiveDTR) ? 2 : 0;
  switch(cp->pttType)
    {
    case RIG_PTT_SERIAL_RTS: return 1;
    case RIG_PTT_SERIAL_DTR: return 2;
    case RIG_PTT_RIG:
    case RIG_PTT_RIG_MICDATA: return cp->enableCAT ? 3 : 0;   // a CAT command needs a radio to send it to
    default: return 0;
    }
}

void SettingsController::setPttMode(int mode)
{
  if(!rigControllerPtr) return;
  scatParams *cp=rigControllerPtr->params();
  const bool inverted=cp->nactiveRTS || cp->nactiveDTR;   // the choice of the line keeps whether it keys the radio when it is low
  cp->enableSerialPTT=false;
  cp->enableCM108PTT=false;   // the choice made here replaces a CM108 chosen on the desktop page
  cp->activeRTS=cp->activeDTR=cp->nactiveRTS=cp->nactiveDTR=false;
  cp->pttType=RIG_PTT_NONE;
  if(mode==1 || mode==2)
    {
      if(cp->enableCAT) cp->pttType=(mode==1) ? RIG_PTT_SERIAL_RTS : RIG_PTT_SERIAL_DTR;   // through the CAT adapter
      else
        {
          cp->enableSerialPTT=true;   // no radio control: the adapter only keys the transmitter
          cp->pttSerialPort=cp->serialPort;
          (mode==1 ? (inverted ? cp->nactiveRTS : cp->activeRTS) : (inverted ? cp->nactiveDTR : cp->activeDTR))=true;
        }
    }
  else if(mode==3) cp->pttType=RIG_PTT_RIG;
  else if(mode==4)
    {
      cp->enableCM108PTT=true;   // the only CM108 that is connected (Auto), the pin it was set to
      if(cp->cm108Gpio<1 || cp->cm108Gpio>4) cp->cm108Gpio=3;
    }
  saveRadio();
}

// ---- radio details: what the desktop CAT page has and a radio on a USB adapter may need ----

double SettingsController::txOnDelay() const {return rigControllerPtr ? rigControllerPtr->params()->txOnDelay : 0.0;}

void SettingsController::setTxOnDelay(double seconds)
{
  if(!rigControllerPtr) return;
  rigControllerPtr->params()->txOnDelay=qBound(0.0,seconds,5.0);
  saveRadio();
}

QString SettingsController::civAddress() const {return rigControllerPtr ? rigControllerPtr->params()->civAddress : QString();}

void SettingsController::setCivAddress(const QString &hex)
{
  if(!rigControllerPtr) return;
  rigControllerPtr->params()->civAddress=hex.trimmed();
  saveRadio();
}

static const QStringList parityNames={"None","Odd","Even"};
static const QStringList handshakeNames={"Default","None","Hardware","XOn/XOff"};

int SettingsController::parity() const {return rigControllerPtr ? qMax(0,int(parityNames.indexOf(rigControllerPtr->params()->parity))) : 0;}

void SettingsController::setParity(int index)
{
  if(!rigControllerPtr || index<0 || index>=parityNames.size()) return;
  rigControllerPtr->params()->parity=parityNames.at(index);
  saveRadio();
}

int SettingsController::stopBits() const {return rigControllerPtr ? rigControllerPtr->params()->stopbits : 1;}

void SettingsController::setStopBits(int bits)
{
  if(!rigControllerPtr || (bits!=1 && bits!=2)) return;
  rigControllerPtr->params()->stopbits=bits;
  saveRadio();
}

int SettingsController::dataBits() const {return rigControllerPtr ? rigControllerPtr->params()->databits : 8;}

void SettingsController::setDataBits(int bits)
{
  if(!rigControllerPtr || (bits!=7 && bits!=8)) return;
  rigControllerPtr->params()->databits=bits;
  saveRadio();
}

int SettingsController::handshake() const {return rigControllerPtr ? qMax(0,int(handshakeNames.indexOf(rigControllerPtr->params()->handshake))) : 0;}

void SettingsController::setHandshake(int index)
{
  if(!rigControllerPtr || index<0 || index>=handshakeNames.size()) return;
  rigControllerPtr->params()->handshake=handshakeNames.at(index);
  saveRadio();
}

// the adapter keys the radio with RTS or DTR itself only when no radio control is chosen (enableSerialPTT): that line is then either high or low when keyed
bool SettingsController::pttInvertible() const {return rigControllerPtr && rigControllerPtr->params()->enableSerialPTT;}

bool SettingsController::pttInverted() const
{
  if(!rigControllerPtr) return false;
  const scatParams *cp=rigControllerPtr->params();
  return cp->nactiveRTS || cp->nactiveDTR;
}

void SettingsController::setPttInverted(bool on)
{
  if(!rigControllerPtr || !pttInvertible()) return;
  scatParams *cp=rigControllerPtr->params();
  const bool rts=cp->activeRTS || cp->nactiveRTS;
  cp->activeRTS=cp->nactiveRTS=cp->activeDTR=cp->nactiveDTR=false;
  if(rts) (on ? cp->nactiveRTS : cp->activeRTS)=true;
  else (on ? cp->nactiveDTR : cp->activeDTR)=true;
  saveRadio();
}

int SettingsController::cm108Gpio() const {return rigControllerPtr ? rigControllerPtr->params()->cm108Gpio : 3;}

void SettingsController::setCm108Gpio(int gpio)
{
  if(!rigControllerPtr || gpio<1 || gpio>4) return;
  rigControllerPtr->params()->cm108Gpio=gpio;
  saveRadio();
}

int SettingsController::baudRate() const {return rigControllerPtr ? rigControllerPtr->params()->baudrate : 9600;}

void SettingsController::setBaudRate(int baud)
{
  if(!rigControllerPtr) return;
  rigControllerPtr->params()->baudrate=baud;
  saveRadio();
}

QString SettingsController::radioSummary() const
{
  if(!rigControllerPtr) return tr("Not available");
  const QString model=radioModel().trimmed();
  QStringList parts;
  parts<<(model.isEmpty() ? tr("No radio control") : model);
  switch(pttMode())
    {
    case 1: parts<<tr("RTS line keys the radio"); break;
    case 2: parts<<tr("DTR line keys the radio"); break;
    case 3: parts<<tr("CAT keys the radio"); break;
    case 4: parts<<tr("CM108 pin %1 keys the radio").arg(cm108Gpio()); break;
    default: parts<<tr("VOX or manual"); break;
    }
  return parts.join(QStringLiteral(" · "));
}

// the same keys the CAT page writes, then the rig controller starts again with them
void SettingsController::saveRadio()
{
  scatParams *cp=rigControllerPtr->params();
  QSettings qSettings;
  qSettings.beginGroup(cp->configLabel);
  qSettings.setValue("serialPort",cp->serialPort);
  qSettings.setValue("radioModel",cp->radioModel);
  qSettings.setValue("civAddress",cp->civAddress);
  qSettings.setValue("baudrate",cp->baudrate);
  qSettings.setValue("parity",cp->parity);
  qSettings.setValue("stopbits",cp->stopbits);
  qSettings.setValue("databits",cp->databits);
  qSettings.setValue("handshake",cp->handshake);
  qSettings.setValue("enableCAT",cp->enableCAT);
  qSettings.setValue("enableSerialPTT",cp->enableSerialPTT);
  qSettings.setValue("pttSerialPort",cp->pttSerialPort);
  qSettings.setValue("activeRTS",cp->activeRTS);
  qSettings.setValue("activeDTR",cp->activeDTR);
  qSettings.setValue("nactiveRTS",cp->nactiveRTS);
  qSettings.setValue("nactiveDTR",cp->nactiveDTR);
  qSettings.setValue("pttType",int(cp->pttType));
  qSettings.setValue("enableCM108PTT",cp->enableCM108PTT);
  qSettings.setValue("cm108Device",cp->cm108Device);
  qSettings.setValue("cm108Gpio",cp->cm108Gpio);
  qSettings.setValue("txOnDelay",cp->txOnDelay);
  qSettings.endGroup();
  emit radioChanged();
  QTimer::singleShot(0,this,[]   // outside the tap that asked for it: opening an adapter may ask the person first
    {
      if(!rigControllerPtr) return;
      rigControllerPtr->disable();
      if(rigControllerPtr->params()->enableCAT) rigControllerPtr->init();
    });
}

void SettingsController::rescanAdapters() {emit radioChanged();}

bool SettingsController::logAvailable() const
{
#ifdef Q_OS_ANDROID
  return appLogFileOn();
#else
  return false;
#endif
}

void SettingsController::shareLog() {platformFiles::shareLog();}

void SettingsController::testPtt()
{
  if(!rigControllerPtr || m_pttTesting) return;
  m_pttTesting=true;
  emit radioChanged();
  rigControllerPtr->activatePTT(true);
  QTimer::singleShot(1200,this,[this]
    {
      if(rigControllerPtr) rigControllerPtr->activatePTT(false);
      m_pttTesting=false;
      emit radioChanged();
    });
}

// ---- identification: CW and the waterfall text ----

static void saveKey(const char *group,const char *key,const QVariant &value)
{
  QSettings qSettings;
  qSettings.beginGroup(group);
  qSettings.setValue(key,value);
  qSettings.endGroup();
}

QString SettingsController::cwText() const {return ::cwText;}
int SettingsController::cwTone() const {return ::cwTone;}
int SettingsController::cwSpeed() const {return ::cwWPM;}
int SettingsController::wfFontSize() const {return ::wfFontSize;}
bool SettingsController::wfBold() const {return ::wfBold;}

// ---- Mic-E position burst (#84): the same settings and keys as Configuration > GPS of the desktop
bool SettingsController::miceOn() const {return ::miceEnabled;}
void SettingsController::setMiceOn(bool on)
{
  ::miceEnabled=on;
  saveKey("GPS","miceEnabled",on);
  emit positionChanged();
  // a call sign that cannot be sent is told now, not when the first burst is skipped (#84); the switch stays on
  const QString problem=on ? miceCallsignProblem(myCallsign) : QString();
  if(!problem.isEmpty()) qmlUi::notice(tr("The burst will not be sent: %1").arg(problem));
}
int SettingsController::miceBaudIndex() const {return ::miceBaud==300 ? 1 : 0;}
void SettingsController::setMiceBaudIndex(int i) {::miceBaud=(i==1) ? 300 : 1200; saveKey("GPS","miceBaud",::miceBaud); emit positionChanged();}
int SettingsController::miceSsidValue() const {return ::miceSsid;}
void SettingsController::setMiceSsid(int ssid) {::miceSsid=qBound(0,ssid,15); saveKey("GPS","miceSsid",::miceSsid); emit positionChanged();}
int SettingsController::miceMessageValue() const {return ::miceMessage;}
void SettingsController::setMiceMessage(int m) {::miceMessage=qBound(int(MICE_OFFDUTY),m,int(MICE_PRIORITY)); saveKey("GPS","miceMessage",::miceMessage); emit positionChanged();}
int SettingsController::miceSymbolValue() const
{
  return ::miceSymbolChars.size()==2 ? miceSymbolIndexOf(::miceSymbolChars.at(0).toLatin1(),::miceSymbolChars.at(1).toLatin1()) : -1;
}
void SettingsController::setMiceSymbol(int s)
{
  if(s<0 || s>=miceSymbolCount) return;
  ::miceSymbolChars=QString(QChar(::miceSymbols[s].table))+QChar(::miceSymbols[s].code);
  saveKey("GPS","miceSymbolChars",::miceSymbolChars);
  emit positionChanged();
}
QString SettingsController::miceSymbolText() const {return ::miceSymbolChars;}
// two characters that cannot be sent are not taken (the field shows the old ones again)
void SettingsController::setMiceSymbolText(const QString &t)
{
  const QString c=t.trimmed();
  if(c.size()==2 && miceSymbolValid(c.at(0).toLatin1(),c.at(1).toLatin1()))
    {
      ::miceSymbolChars=c;
      saveKey("GPS","miceSymbolChars",::miceSymbolChars);
    }
  else qmlUi::notice(tr("The symbol is two characters: / or \\ or an overlay character 0-9 or A-Z, then the symbol character, for example /T or 0A"));
  emit positionChanged();
}
QString SettingsController::miceSymbolSummary() const
{
  const int i=miceSymbolValue();
  if(i>=0) return QString("%1  (%2)").arg(tr(::miceSymbols[i].name),::miceSymbolChars);
  return tr("Other  (%1)").arg(::miceSymbolChars);
}
QString SettingsController::micePathValue() const {return ::micePath;}

// ---- the KISS port for an APRS program (#241): the same settings and keys as Configuration > GPS of the desktop
bool SettingsController::kissOn() const {return ::aprsKissEnabled;}
void SettingsController::setKissOn(bool on)
{
  ::aprsKissEnabled=on;
  saveKey("GPS","aprsKissEnabled",on);
  if(!kissServer::instance().configure(::aprsKissEnabled,::aprsKissPort)) qmlUi::notice(kissServer::instance().lastProblem());
  emit positionChanged();
}
QString SettingsController::kissPortText() const {return QString::number(::aprsKissPort);}
void SettingsController::setKissPortText(const QString &port)
{
  bool ok=false;
  const int p=port.trimmed().toInt(&ok);
  if(ok && p>=1024 && p<=65535)
    {
      ::aprsKissPort=p;
      saveKey("GPS","aprsKissPort",p);
      if(!kissServer::instance().configure(::aprsKissEnabled,::aprsKissPort)) qmlUi::notice(kissServer::instance().lastProblem());
    }
  else qmlUi::notice(tr("The port must be a number from 1024 to 65535"));
  emit positionChanged();
}
QString SettingsController::kissStatus() const {return kissServer::instance().statusText();}

// ---- the same through the AGW packet engine interface (AGWPE, #241)
bool SettingsController::agwOn() const {return ::aprsAgwEnabled;}
void SettingsController::setAgwOn(bool on)
{
  ::aprsAgwEnabled=on;
  saveKey("GPS","aprsAgwEnabled",on);
  if(!agwServer::instance().configure(::aprsAgwEnabled,::aprsAgwPort)) qmlUi::notice(agwServer::instance().lastProblem());
  emit positionChanged();
}
QString SettingsController::agwPortText() const {return QString::number(::aprsAgwPort);}
void SettingsController::setAgwPortText(const QString &port)
{
  bool ok=false;
  const int p=port.trimmed().toInt(&ok);
  if(ok && p>=1024 && p<=65535)
    {
      ::aprsAgwPort=p;
      saveKey("GPS","aprsAgwPort",p);
      if(!agwServer::instance().configure(::aprsAgwEnabled,::aprsAgwPort)) qmlUi::notice(agwServer::instance().lastProblem());
    }
  else qmlUi::notice(tr("The port must be a number from 1024 to 65535"));
  emit positionChanged();
}
QString SettingsController::agwStatus() const {return agwServer::instance().statusText();}

// a path that cannot be sent is not taken (the field shows the old one again)
void SettingsController::setMicePath(const QString &path)
{
  QList<ax25Address> parsed;
  const QString p=path.trimmed().toUpper();
  if(ax25ParsePath(p,parsed))
    {
      ::micePath=p;
      saveKey("GPS","micePath",::micePath);
    }
  emit positionChanged();
}

QStringList SettingsController::miceMessages() const
{
  QStringList l;
  for(int i=MICE_OFFDUTY;i<=MICE_PRIORITY;i++) l<<miceMessageName(i);
  return l;
}

QStringList SettingsController::miceSymbols() const
{
  QStringList l;
  for(int i=0;i<miceSymbolCount;i++) l<<QString("%1  (%2%3)").arg(tr(::miceSymbols[i].name)).arg(QLatin1Char(::miceSymbols[i].table)).arg(QLatin1Char(::miceSymbols[i].code));
  return l;
}

QString SettingsController::miceSummary() const
{
  if(!::miceEnabled) return tr("Off");
  return tr("%1-%2, %3, %4 baud").arg(myCallsign.trimmed().toUpper().section('-',0,0).isEmpty() ? QStringLiteral("?") : myCallsign.trimmed().toUpper().section('-',0,0)).arg(::miceSsid).arg(miceMessageName(::miceMessage)).arg(::miceBaud);
}

void SettingsController::setCwText(const QString &t) {::cwText=t.trimmed(); saveKey("CW","cwtext",::cwText); emit identChanged();}
void SettingsController::setCwTone(int hz) {::cwTone=qBound(200,hz,2000); saveKey("CW","cwtone",::cwTone); emit identChanged();}
void SettingsController::setCwSpeed(int wpm) {::cwWPM=qBound(5,wpm,40); saveKey("CW","cwWPM",::cwWPM); emit identChanged();}
void SettingsController::setWfFontSize(int size) {::wfFontSize=qBound(6,size,48); saveKey("WATERFALL","wfFontSize",::wfFontSize); emit identChanged();}
void SettingsController::setWfBold(bool on) {::wfBold=on; saveKey("WATERFALL","wfBold",on); emit identChanged();}
QString SettingsController::wfFont() const {return ::wfFont;}
QString SettingsController::wfSample() const {return ::sampleString;}
void SettingsController::setWfFont(const QString &family) {if(family.isEmpty()) return; ::wfFont=family; saveKey("WATERFALL","wfFont",::wfFont); emit identChanged();}
void SettingsController::setWfSample(const QString &text) {::sampleString=text; saveKey("WATERFALL","sampleString",::sampleString); emit identChanged();}

static QString *waterfallMarker(const QString &key)
{
  if(key=="startPic") return &::startPicWF;
  if(key=="endPic") return &::endPicWF;
  if(key=="fix") return &::fixWF;
  if(key=="bsr") return &::bsrWF;
  if(key=="startBin") return &::startBinWF;
  if(key=="endBin") return &::endBinWF;
  if(key=="startRepeater") return &::startRepeaterWF;
  if(key=="endRepeater") return &::endRepeaterWF;
  return nullptr;
}

QString SettingsController::waterfallText(const QString &key) const
{
  const QString *s=waterfallMarker(key);
  return s ? *s : QString();
}

void SettingsController::setWaterfallText(const QString &key,const QString &text)
{
  QString *s=waterfallMarker(key);
  if(!s) return;
  *s=text;
  saveKey("WATERFALL",(key+"WF").toLatin1().constData(),text);   // startPicWF, endPicWF ... the keys of the classic page
  emit identChanged();
}
