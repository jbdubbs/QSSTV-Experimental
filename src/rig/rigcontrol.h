#ifndef RIGCONTROL_H
#define RIGCONTROL_H

#include <hamlib/rig.h>
#include <hamlib/port.h>
#include "xmlinterface.h"

#include <QElapsedTimer>
#include <QObject>
#include <memory>
#include "catqueue.h"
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

struct catRadio;       // the Hamlib side of rigControl: only the CAT thread touches it (rigcontrol.cpp)
struct catResult;

/*!
  Radio control and PTT. Hamlib's calls wait for the radio (20 s for a rigctld that went quiet), so none of them is made on the
  GUI thread: they are queued for a thread of their own (catQueue). Everything here returns at once; the only wait is for the radio
  to confirm that it was keyed, and that one ends after pttWaitMs.
*/
class rigControl: public QObject
{
  Q_OBJECT
public:
  static const int pttWaitMs=2000;   //!< how long a transmission waits for the radio to say it is keyed
  static const int retryMs=10000;    //!< how long after a failed frequency read the next one is tried

  rigControl(int radioIndex);
  //! what the box says when the radio could not be keyed (the reason is one sentence): the settings it names are the ones of the interface that is showing
  static QString pttProblemText(const QString &problem);
  ~rigControl();
  void init();                        //!< (re)connects. Returns at once; connectionFinished() follows, initError says what went wrong.
  bool connecting() const {return connectPending;}
  bool idle() const;                  //!< no CAT command is waiting or running
  bool enabled() {return rigControlEnabled;}
  bool getFrequency(double &frequency);   //!< the frequency read last; asks for a new one
  bool setFrequency(double frequency);    //!< queued; false when there is no radio to give it to
  bool setMode(QString mode, QString passBand);
  int getModelNumber(int idx);
  int getRadioModelIndex();
  bool getRadioList(QComboBox *cb);
  void disable();
  void shutdown();                    //!< at quit: gives the radio a few seconds to take what is queued (PTT off) and close
  scatParams* params() {return &catParams;}
  void activatePTT(bool b);
  double getTxDelay() {return catParams.txOnDelay;}
  void rawCommand(QByteArray ba);
  QString initError;

signals:
  void connectionFinished();          //!< the connection asked for by init() is there, or is not going to be (initError)

private:

  std::shared_ptr<catRadio> radio;    // shared with the queued commands, which may outlive this object
  catQueue queue;
  int generation=0;                   // of the connection: what answers from an older one say is dropped
  bool connectPending=false;
  bool shutDown=false;
  bool rigControlEnabled;
  void getRadioList();
  void closeRig();
  void connectDone(int gen,const catResult &result);
  void frequencyDone(int gen,bool ok,double frequency);
  void reconnectIfLeftKeyed();
  QElapsedTimer owedSince;      // the last attempt at a PTT off that is still owed
  scatParams catParams;
  serialLines *pttLines;   // the RTS and DTR of the serial PTT port, opened when it is first keyed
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
  bool pttWanted=false;   // the radio was last asked to transmit
  double lastFrequency;
  bool frequencyValid=false;
  bool frequencyAsked=false;    // a read is queued or running
  bool frequencyFailed=false;   // the last read failed: the next one waits retryMs
  QElapsedTimer sinceFailure;
  QStringList xmlModes;
  bool canSetFreq=false;
  bool canGetFreq=false;
  bool canSetMode=false;
  bool canSetPTT=false;
};


#endif
