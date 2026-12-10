#ifndef TXFUNCTIONS_H
#define TXFUNCTIONS_H

#include <QThread>
#include <QVector>
#include "appdefs.h"
#include "drmparams.h"
#include "testpattern.h"

#define SILENCEDELAY 0.600           // send silence after transmission

extern int templateIndex;
extern bool useTemplate;
extern bool useCW;
extern bool useFSKID;
extern bool useVOX;

class sstvTx;
class drmTx;
class imageViewer;



class txFunctions  : public QThread
{
  Q_OBJECT
public:
  enum etxState
  {
    TXIDLE,	//!< in idle loop
    TXACTIVE,
    TXSENDTONE,
    TXSENDWFID,
    TXSENDCWID,
    TXSENDDRM,
    TXSENDDRMPIC,
    TXSENDDRMBINARY,
    TXSENDDRMBSR,
    TXSENDDRMFIX,
    TXSENDDRMTXT,
    TXSSTVIMAGE,
    TXSSTVPOST,
    TXRESTART,
    TXPREPARESSTV,
    TXPREPAREDRMPIC,
    TXPREPAREDRMBINARY,
    TXTEST

  };
  txFunctions(QObject *parent);
  ~txFunctions();
  void init();
  void run();
  void stopThread();
  void startTX(etxState state);
  void prepareTX(etxState state);
  void stopAndWait();
  void setToneParam(double duration,double lowerFreq,double upperFreq=0)
  {
    toneDuration=duration;
    toneLowerFrequency=lowerFreq;
    toneUpperFrequency=upperFreq;
  }
  bool prepareFIX(QByteArray bsrByteArray);
  bool prepareBinary(QString fileName);
  void sendBSR(QByteArray *p,drmTxParams dp);
  void applyTemplate(imageViewer *ivPtr,QString templateFilename);
  void forgetTxFileName();
  etxState getTXState() { return txState;}
//  void setOnlineStatus(bool online, QString info="");
  //  bool initDRMFIX(txSession *sessionPtr);
  int calcTxTime(bool binary, int overhead);
  void txTestPattern(imageViewer *ivPtr, etpSelect sel);
  bool txBusy();
  //! The position the Mic-E burst at the end of this transmission reports (#84); set on the GUI thread when the transmission starts
  void setMicEPosition(bool valid,double lat,double lon) {micePosValid=valid;micePosLat=lat;micePosLon=lon;}

private:
  void waitTxOn();
  void waitEnd();
  void sendCW();
  void sendFSKID();
  void sendPostamble();
  void sendTestPattern();
  void syncBurst();
  void sendFSKChar(int IDChar);
  bool micEBurst(QVector<bool> &tones,QString *why=nullptr);   //!< the tones of the Mic-E burst; false when none is to be sent, \a why then says why unless the option is off (logged too)
  double micEDuration();                     //!< seconds the burst takes with its lead-in silence, 0 when none is sent
  void sendMicE();
  void switchTxState(etxState newState);
  void startProgress(double duration);
  void prepareTXComplete(bool ok);
  void startFailed();   //!< the picture could not be prepared: back to idle, and the GUI unlocks and says why (#166)
  etxState txState;
  bool started;
  bool abort;
  double toneDuration;
  double toneLowerFrequency;
  double toneUpperFrequency;
  QString binaryFilename;
  sstvTx *sstvTxPtr;
  drmTx *drmTxPtr;
  bool micePosValid=false;
  double micePosLat=0,micePosLon=0;
  int lastDrmTxTime=0;   //!< what calcTxTime() last worked out, given back while a DRM transmission runs (#229)
};

#endif // TXFUNCTIONS_H
