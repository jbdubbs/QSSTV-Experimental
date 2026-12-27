#ifndef SETTINGSCONTROLLER_H
#define SETTINGSCONTROLLER_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

class QQmlEngine;
class QJSEngine;

/*!
  What the settings pages of the Qt Quick interface read and write. Each value is the program's own global (the one the desktop
  Configuration pages fill) and is saved under the same QSettings key at once: there is no OK and no Cancel. A singleton for QML
  ("SettingsController").
*/
class SettingsController : public QObject
{
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON
  // operator
  Q_PROPERTY(QString callsign READ callsign WRITE setCallsign NOTIFY operatorChanged)
  Q_PROPERTY(QString firstName READ firstName WRITE setFirstName NOTIFY operatorChanged)
  Q_PROPERTY(QString lastName READ lastName WRITE setLastName NOTIFY operatorChanged)
  Q_PROPERTY(QString qth READ qth WRITE setQth NOTIFY operatorChanged)
  Q_PROPERTY(QString locator READ locator WRITE setLocator NOTIFY operatorChanged)   //!< the grid square typed in (the %l macro of a template)
  Q_PROPERTY(QString operatorSummary READ operatorSummary NOTIFY operatorChanged)   //!< "NT0Y · Jason", or "Not set"
  // pictures
  Q_PROPERTY(QStringList imageFormats READ imageFormats CONSTANT)
  Q_PROPERTY(QString imageFormat READ imageFormat WRITE setImageFormat NOTIFY picturesChanged)
  Q_PROPERTY(bool saveSent READ saveSent WRITE setSaveSent NOTIFY picturesChanged)   //!< keep a copy of what is sent
  Q_PROPERTY(QString picturesSummary READ picturesSummary NOTIFY picturesChanged)
  // position
  Q_PROPERTY(bool gpsOn READ gpsOn WRITE setGpsOn NOTIFY positionChanged)
  Q_PROPERTY(bool placeLookup READ placeLookup WRITE setPlaceLookup NOTIFY positionChanged)   //!< the position is sent to OpenStreetMap to find city and state
  Q_PROPERTY(int coordFormat READ coordFormat WRITE setCoordFormat NOTIFY positionChanged)    //!< 0 decimal degrees, 1 degrees and minutes
  Q_PROPERTY(QString positionSummary READ positionSummary NOTIFY positionChanged)
  // Mic-E position burst at the end of a transmission (#84)
  Q_PROPERTY(bool miceOn READ miceOn WRITE setMiceOn NOTIFY positionChanged)
  Q_PROPERTY(int miceBaud READ miceBaudIndex WRITE setMiceBaudIndex NOTIFY positionChanged)       //!< 0: 1200 baud, 1: 300 baud
  Q_PROPERTY(int miceSsid READ miceSsidValue WRITE setMiceSsid NOTIFY positionChanged)
  Q_PROPERTY(int miceMessage READ miceMessageValue WRITE setMiceMessage NOTIFY positionChanged)   //!< index in miceMessages
  Q_PROPERTY(int miceSymbol READ miceSymbolValue WRITE setMiceSymbol NOTIFY positionChanged)      //!< index in miceSymbols, -1 for two typed characters that are none of them
  Q_PROPERTY(QString miceSymbolText READ miceSymbolText WRITE setMiceSymbolText NOTIFY positionChanged)   //!< the two characters of the symbol (#242)
  Q_PROPERTY(QString miceSymbolSummary READ miceSymbolSummary NOTIFY positionChanged)
  Q_PROPERTY(QString micePath READ micePathValue WRITE setMicePath NOTIFY positionChanged)
  Q_PROPERTY(QStringList miceMessages READ miceMessages CONSTANT)
  Q_PROPERTY(QStringList miceSymbols READ miceSymbols CONSTANT)
  Q_PROPERTY(QString miceSummary READ miceSummary NOTIFY positionChanged)
  Q_PROPERTY(bool kissOn READ kissOn WRITE setKissOn NOTIFY positionChanged)                 //!< position of a received picture to an APRS program on a KISS TCP port (#241)
  Q_PROPERTY(QString kissPort READ kissPortText WRITE setKissPortText NOTIFY positionChanged)
  Q_PROPERTY(QString kissStatus READ kissStatus NOTIFY positionChanged)
  Q_PROPERTY(bool agwOn READ agwOn WRITE setAgwOn NOTIFY positionChanged)                    //!< the same through the AGW packet engine interface (AGWPE)
  Q_PROPERTY(QString agwPort READ agwPortText WRITE setAgwPortText NOTIFY positionChanged)
  Q_PROPERTY(QString agwStatus READ agwStatus NOTIFY positionChanged)
  Q_PROPERTY(int gpsState READ gpsState NOTIFY positionChanged)                        //!< 0 off, 1 waiting for a position, 2 position known, 3 cannot get one
  Q_PROPERTY(QString gpsReason READ gpsReason NOTIFY positionChanged)                  //!< why not (permission, service off ...)
  Q_PROPERTY(QString positionText READ positionText NOTIFY positionChanged)            //!< the position now, in the chosen format
  Q_PROPERTY(QString placeSummary READ placeSummary NOTIFY positionChanged)            //!< the city and state now ("Location now"), or what the lookup is doing
  // audio and radio
  Q_PROPERTY(QString audioSummary READ audioSummary NOTIFY audioChanged)
  Q_PROPERTY(QStringList inputDevices READ inputDevices NOTIFY audioChanged)
  Q_PROPERTY(QStringList outputDevices READ outputDevices NOTIFY audioChanged)
  Q_PROPERTY(QString inputDevice READ inputDevice WRITE setInputDevice NOTIFY audioChanged)
  Q_PROPERTY(QString outputDevice READ outputDevice WRITE setOutputDevice NOTIFY audioChanged)
  Q_PROPERTY(int micPreset READ micPreset WRITE setMicPreset NOTIFY audioChanged)   //!< 0 automatic, 1 unprocessed, 2 voice recognition, 3 standard
  Q_PROPERTY(int rxGainDb READ rxGainDb WRITE setRxGainDb NOTIFY audioChanged)       //!< -30 to 30, remembered per input device
  Q_PROPERTY(QString routeDetail READ routeDetail NOTIFY audioChanged)                //!< what the sound system really opened
  Q_PROPERTY(bool swapChannel READ swapChannel WRITE setSwapChannel NOTIFY audioChanged)                      //!< the audio in the other channel (not with both channels)
  Q_PROPERTY(bool duplicateChannel READ duplicateChannel WRITE setDuplicateChannel NOTIFY audioChanged)      //!< the same audio in both channels
  Q_PROPERTY(bool cm108CardControls READ cm108CardControls WRITE setCm108CardControls NOTIFY audioChanged)   //!< the volumes of a CM108 sound card are set when the sound starts (#239)
  Q_PROPERTY(bool pttToneOtherChannel READ pttToneOtherChannel WRITE setPttToneOtherChannel NOTIFY audioChanged)   //!< a key tone in the other channel (not with both channels)
  // identification: CW and the text sent into the waterfall
  Q_PROPERTY(QString cwText READ cwText WRITE setCwText NOTIFY identChanged)
  Q_PROPERTY(int cwTone READ cwTone WRITE setCwTone NOTIFY identChanged)           //!< Hz
  Q_PROPERTY(int cwSpeed READ cwSpeed WRITE setCwSpeed NOTIFY identChanged)        //!< words per minute
  Q_PROPERTY(int wfFontSize READ wfFontSize WRITE setWfFontSize NOTIFY identChanged)
  Q_PROPERTY(bool wfBold READ wfBold WRITE setWfBold NOTIFY identChanged)
  Q_PROPERTY(QString wfFont READ wfFont WRITE setWfFont NOTIFY identChanged)
  Q_PROPERTY(QString wfSample READ wfSample WRITE setWfSample NOTIFY identChanged)   //!< the text the waterfall font is shown with
  // radio control (CAT and push to talk through a USB adapter)
  Q_PROPERTY(QVariantList adapters READ adapters NOTIFY radioChanged)                 //!< [{name, text}] the serial adapters that are attached
  Q_PROPERTY(QString adapter READ adapter WRITE setAdapter NOTIFY radioChanged)       //!< the name of the one in use, or empty
  Q_PROPERTY(QString adapterText READ adapterText NOTIFY radioChanged)
  Q_PROPERTY(QStringList radioModels READ radioModels CONSTANT)
  Q_PROPERTY(QString radioModel READ radioModel WRITE setRadioModel NOTIFY radioChanged)   //!< a model of the list; empty: no radio control
  Q_PROPERTY(QString radioModelText READ radioModelText NOTIFY radioChanged)
  Q_PROPERTY(int pttMode READ pttMode WRITE setPttMode NOTIFY radioChanged)           //!< 0 none (VOX), 1 RTS line, 2 DTR line, 3 CAT command, 4 CM108 GPIO
  Q_PROPERTY(int cm108Gpio READ cm108Gpio WRITE setCm108Gpio NOTIFY radioChanged)     //!< the pin that keys a CM108 interface, 1 to 4
  Q_PROPERTY(int baudRate READ baudRate WRITE setBaudRate NOTIFY radioChanged)
  Q_PROPERTY(QString radioSummary READ radioSummary NOTIFY radioChanged)
  Q_PROPERTY(bool pttTesting READ pttTesting NOTIFY radioChanged)
  // radio details (Settings > Audio and radio > Radio details)
  Q_PROPERTY(double txOnDelay READ txOnDelay WRITE setTxOnDelay NOTIFY radioChanged)       //!< seconds between keying the radio and the first tone
  Q_PROPERTY(QString civAddress READ civAddress WRITE setCivAddress NOTIFY radioChanged)   //!< the CI-V address of an Icom, hex
  Q_PROPERTY(int parity READ parity WRITE setParity NOTIFY radioChanged)                   //!< 0 none, 1 odd, 2 even
  Q_PROPERTY(int stopBits READ stopBits WRITE setStopBits NOTIFY radioChanged)             //!< 1 or 2
  Q_PROPERTY(int dataBits READ dataBits WRITE setDataBits NOTIFY radioChanged)             //!< 7 or 8
  Q_PROPERTY(int handshake READ handshake WRITE setHandshake NOTIFY radioChanged)          //!< 0 the radio's default, 1 none, 2 hardware, 3 XOn/XOff
  Q_PROPERTY(bool pttInverted READ pttInverted WRITE setPttInverted NOTIFY radioChanged)   //!< the RTS or DTR line keys the radio when it is low (no radio control chosen)
  Q_PROPERTY(bool pttInvertible READ pttInvertible NOTIFY radioChanged)                    //!< the key line is one the adapter drives itself, so it can be turned over

public:
  static SettingsController *instance();
  static SettingsController *create(QQmlEngine *,QJSEngine *);

  QString callsign() const;
  void setCallsign(const QString &s);
  QString firstName() const;
  void setFirstName(const QString &s);
  QString lastName() const;
  void setLastName(const QString &s);
  QString qth() const;
  void setQth(const QString &s);
  QString locator() const;
  void setLocator(const QString &s);
  QString operatorSummary() const;

  QStringList imageFormats() const;
  QString imageFormat() const;
  void setImageFormat(const QString &f);
  bool saveSent() const;
  void setSaveSent(bool on);
  QString picturesSummary() const;

  bool gpsOn() const;
  void setGpsOn(bool on);
  bool placeLookup() const;
  void setPlaceLookup(bool on);
  int coordFormat() const;
  void setCoordFormat(int f);
  QString positionSummary() const;
  bool miceOn() const;
  void setMiceOn(bool on);
  int miceBaudIndex() const;
  void setMiceBaudIndex(int i);
  int miceSsidValue() const;
  void setMiceSsid(int ssid);
  int miceMessageValue() const;
  void setMiceMessage(int m);
  int miceSymbolValue() const;
  void setMiceSymbol(int s);
  QString miceSymbolText() const;
  void setMiceSymbolText(const QString &t);
  QString miceSymbolSummary() const;
  QString micePathValue() const;
  void setMicePath(const QString &path);
  QStringList miceMessages() const;
  QStringList miceSymbols() const;
  QString miceSummary() const;
  bool kissOn() const;
  void setKissOn(bool on);
  QString kissPortText() const;
  void setKissPortText(const QString &port);
  QString kissStatus() const;
  bool agwOn() const;
  void setAgwOn(bool on);
  QString agwPortText() const;
  void setAgwPortText(const QString &port);
  QString agwStatus() const;
  int gpsState() const;
  QString gpsReason() const {return m_gpsReason;}
  QString positionText() const;
  QString placeSummary() const;

  QString audioSummary() const;
  QStringList inputDevices() const;
  QStringList outputDevices() const;
  QString inputDevice() const;
  void setInputDevice(const QString &d);
  QString outputDevice() const;
  void setOutputDevice(const QString &d);
  int micPreset() const;
  void setMicPreset(int p);
  int rxGainDb() const;
  void setRxGainDb(int db);
  QString routeDetail() const;
  bool swapChannel() const;
  void setSwapChannel(bool on);
  bool duplicateChannel() const;
  void setDuplicateChannel(bool on);
  bool pttToneOtherChannel() const;
  bool cm108CardControls() const;
  void setCm108CardControls(bool on);
  void setPttToneOtherChannel(bool on);

  QString cwText() const;
  void setCwText(const QString &t);
  int cwTone() const;
  void setCwTone(int hz);
  int cwSpeed() const;
  void setCwSpeed(int wpm);
  int wfFontSize() const;
  void setWfFontSize(int size);
  bool wfBold() const;
  void setWfBold(bool on);
  QString wfFont() const;
  void setWfFont(const QString &family);
  QString wfSample() const;
  void setWfSample(const QString &text);
  //! the text of one marker sent in the waterfall: startPic, endPic, fix, bsr, startBin, endBin, startRepeater, endRepeater
  Q_INVOKABLE QString waterfallText(const QString &key) const;
  Q_INVOKABLE void setWaterfallText(const QString &key,const QString &text);

  QVariantList adapters() const;
  QString adapter() const;
  void setAdapter(const QString &name);
  QString adapterText() const;
  QStringList radioModels() const;
  QString radioModel() const;
  void setRadioModel(const QString &model);
  QString radioModelText() const;
  int pttMode() const;
  void setPttMode(int mode);
  int cm108Gpio() const;
  void setCm108Gpio(int gpio);
  int baudRate() const;
  void setBaudRate(int baud);
  QString radioSummary() const;
  bool pttTesting() const {return m_pttTesting;}
  double txOnDelay() const;
  void setTxOnDelay(double seconds);
  QString civAddress() const;
  void setCivAddress(const QString &hex);
  int parity() const;
  void setParity(int index);
  int stopBits() const;
  void setStopBits(int bits);
  int dataBits() const;
  void setDataBits(int bits);
  int handshake() const;
  void setHandshake(int index);
  bool pttInverted() const;
  void setPttInverted(bool on);
  bool pttInvertible() const;
  Q_INVOKABLE void testPtt();         //!< keys the transmitter for a moment
  Q_INVOKABLE void rescanAdapters();
  Q_PROPERTY(bool logAvailable READ logAvailable CONSTANT)   //!< this build writes the log file (a test build: Android with ENABLELOGGING)
  bool logAvailable() const;
  Q_INVOKABLE void shareLog();        //!< Android: the program's log to another app (mail, a messenger)

signals:
  void operatorChanged();
  void picturesChanged();
  void positionChanged();
  void audioChanged();
  void identChanged();
  void radioChanged();

private:
  explicit SettingsController(QObject *parent=nullptr);
  void saveOperator();
  void saveSound(const char *key,const QVariant &value,bool restart);
  void saveRadio();                 //!< writes the rig parameters and starts the rig controller again
  bool m_pttTesting=false;
  int m_trackState=-1;           //!< gpsReader::trackState, or -1 before the first report
  QString m_gpsReason;
  bool m_haveFix=false;
  double m_lat=0,m_lon=0;
};

#endif // SETTINGSCONTROLLER_H
