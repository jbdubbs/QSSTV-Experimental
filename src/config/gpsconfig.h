#ifndef GPSCONFIG_H
#define GPSCONFIG_H
#include "baseconfig.h"
#include <QTimer>

extern bool    gpsEnabled;
extern QString gpsPort;
extern int     gpsBaud;
extern bool    gpsPlaceLookup;     //!< look up the city and state of a position on the internet (%g)
extern int     gpsCoordFormat;
extern bool    miceEnabled;        //!< send a Mic-E position burst after a transmission (#84)
extern int     miceBaud;           //!< 1200 (VHF / UHF FM) or 300 (HF single sideband)
extern int     miceSsid;           //!< SSID of the call sign in the burst, 0 to 15
extern int     miceMessage;        //!< standard Mic-E message, miceMessage in mice.h (never Emergency)
extern QString miceSymbolChars;    //!< the symbol of the burst: two characters, the table (or overlay) character and the symbol character (#242)
extern QString micePath;           //!< digipeater path of the burst, as typed; empty (none) unless set     //!< how Lat / Long are shown (coordinateFormat in nmeaparser.h): decimal degrees or DD MM.mm
extern bool    aprsKissEnabled;    //!< hand the Mic-E burst after a received picture to an APRS program on a KISS TNC port (#241)
extern int     aprsKissPort;       //!< its TCP port on 127.0.0.1, KISS_DEFAULT_PORT unless changed

extern bool    aprsAgwEnabled;     //!< the same through the AGW packet engine interface (AGWPE), for YAAC, UI-View32 ... (#241)
extern int     aprsAgwPort;        //!< its TCP port on 127.0.0.1, AGW_DEFAULT_PORT unless changed

extern bool    aprsKissSerialEnabled;   //!< the same as KISS frames written to a serial port (desktop, #241)
extern QString aprsKissSerialPort;
extern int     aprsKissSerialBaud;      //!< 9600 unless changed

const int AGW_DEFAULT_PORT=29002;    //!< AGWPE is usually on 8000: a port above the ones software TNCs use does not get in the way of one
const int KISS_DEFAULT_PORT=29001;   //!< above the ports software TNCs use (Dire Wolf 8001, AGWPE 8000, 8100, 9100 ...) and below the ephemeral ports

namespace Ui {
class gpsConfig;
}

class gpsConfig : public baseConfig
{
  Q_OBJECT

public:
  explicit gpsConfig(QWidget *parent = 0);
  ~gpsConfig();
  void readSettings();
  void writeSettings();
  void getParams();
  void setParams();
  //! Cancel: the three outputs for APRS programs (and the boxes of the page) follow the saved settings again; they act at once while the page is open
  void revertOutputs();

private slots:
  void slotRescanPorts();
  void slotCheckPort();
  void slotTest();
  void slotCheckMicePath();
  void slotMiceToggled(bool on);
  void slotSymbolPicked(int index);
  void slotSymbolTyped();
  void slotKissStatus();
  void slotCheckKissSerial();
  void slotApplyOutputs();     //!< the three outputs follow the page now, without OK (the status lines show how that went)
  void slotApplySoon();        //!< a port or baud rate was changed: apply when it has been left alone for a moment

private:
  void showSymbol(const QString &chars);   //!< the symbol on the page: the characters and the matching preset
  QTimer applyTimer;                       //!< waits for a port number to be finished before the port is opened
  void applyOutputs(bool kissOn,int kissPort,bool agwOn,int agwPort,bool serialOn,const QString &serialPort,int serialBaud);
  QString goodSymbol;                      //!< the last pair of characters that could be sent
  QString portConflict(const QString &port) const;
  QString kissSerialConflict(const QString &port) const;   //!< why the serial KISS output cannot use \a port, empty when it can
  Ui::gpsConfig *ui;
};

#endif // GPSCONFIG_H
