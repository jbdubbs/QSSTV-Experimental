#ifndef RIGCONTROL_H
#define RIGCONTROL_H

#include <hamlib/rig.h>
#include <hamlib/port.h>
#include "xmlinterface.h"

#include <QObject>
#include "seriallines.h"
#include "cm108lines.h"
#include <QComboBox>
#include <QSerialPort>

extern "C" int write_block(hamlib_port_t *p, const char *txbuffer, size_t count);
extern "C" int read_block(hamlib_port_t *p, char *rxbuffer, size_t count);

#define RIGCMDTRIES 4



bool model_Sort(const rig_caps *caps1,const rig_caps *caps2);

struct scatParams
{
  QString configLabel;
  QString serialPort; /**<  serial port device*/
  QString radioModel;
  int radioModelNumber;
  QString civAddress;
  int baudrate; /**<  serial port baudrate*/
  QString parity;
  int stopbits;
  int databits;
  QString handshake;
  bool enableCAT;
  bool enableSerialPTT;
  QString pttSerialPort;
  bool activeRTS;
  bool activeDTR;
  bool nactiveRTS;
  bool nactiveDTR;
  ptt_type_t pttType;
  bool enableXMLRPC;
  int XMLRPCPort;
  double txOnDelay;
  bool enableCM108PTT;   /**<  a CM108 USB sound-card interface keys the transmitter through a GPIO pin (rig/cm108lines.h)*/
  QString cm108Device;   /**<  "auto" (the only one connected) or the path of the device*/
  int cm108Gpio;         /**<  the GPIO pin that keys it, 1 to 4*/
};

class rigControl: public QObject
{
  Q_OBJECT
public:
  rigControl(int radioIndex);
  //! what the box says when the radio could not be keyed (the reason is one sentence): the settings it names are the ones of the interface that is showing
  static QString pttProblemText(const QString &problem);
  ~rigControl();
  bool init();
  bool enabled() {return rigControlEnabled;}
  bool getFrequency(double &frequency);
  bool setFrequency(double frequency);
  bool getMode(QString &mode);
  bool setMode(QString mode, QString passBand);
  int getModelNumber(int idx);
  int getRadioModelIndex();
  bool getRadioList(QComboBox *cb);
  void disable();
  scatParams* params() {return &catParams;}
  void activatePTT(bool b);
  double getTxDelay() {return catParams.txOnDelay;}
  int rawCommand(QByteArray ba);
  QString initError;

private:

  RIG *my_rig;            // handle to rig (nstance)
  freq_t freq;            // frequency
  rmode_t rmode;          // radio mode of operation
  pbwidth_t width;
  int strength;           // S-Meter level
  int retcode;            // generic return code from functions
  bool rigControlEnabled;
  void errorMessage(int errorCode,QString command);
  void getRadioList();
  void closeRig();
  scatParams catParams;
  serialLines *pttLines;   // the RTS and DTR of the serial PTT port, opened when it is first keyed
  QString catUsbKey;        // Android: the USB adapter whose CAT bridge Hamlib is talking through (usbportname.h), or empty
  int bridgePtt=0;          // Android: RTS or DTR of that adapter keys the radio (Hamlib has no serial port to set them on): 0 none, 1 RTS, 2 DTR
  QString pttOpenPort;      // the port pttLines was opened on: another one in the settings opens it again
  bool setSerialPTTLines(bool b,QString &why);
  void releaseSerialPTT();
  cm108Ptt *cm108=nullptr;   // the CM108 GPIO PTT, opened when it is first keyed
  QString cm108OpenDevice;   // what it was opened with: another device or pin in the settings opens it again
  int cm108OpenGpio=0;
  bool openCM108(QString &why);   // opens the device of the settings, the pin low
  void releaseCM108();       // the pin low, the device let go
  bool setPTT(bool On);
  QString pttError;       // why the last setPTT() failed
  double lastFrequency;
  QStringList xmlModes;
  bool canSetFreq;
  bool canGetFreq;
  bool canSetMode;
  bool canGetMode;
  bool canSetPTT;
  bool canGetPTT;
};


#endif
