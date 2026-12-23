#ifndef SSTVTX_H
#define SSTVTX_H
#include "sstvparam.h"
#include "testpattern.h"


#include <vector>

class modeBase;
class imageViewer;

class sstvTx
{
public:
  sstvTx();
  ~sstvTx();
  void init();
  double calcTxTime(int overheadTime);
  /** before the transmission starts (PTT is not keyed yet): an analog OFDM picture is turned into audio, which takes a few seconds; false: no picture */
  bool prepare(imageViewer *ivPtr);
  /** the picture of the Transmit tab as RGB (3 bytes a pixel) in the size of an analog OFDM mode (320x240, 640x496), what its audio is made from; false: no picture */
  static bool ofdmPictureRgb(imageViewer *ivPtr,int mode,std::vector<unsigned char> &rgb);
  bool sendImage(imageViewer *ivPtr);
  void abort();
  bool aborted();
  void applyTemplate(QString templateFilename, bool useTemplate, imageViewer *ivPtr);
  void createTestPattern(imageViewer *ivPtr, etpSelect sel);


private:
  modeBase *currentMode;
  bool create(esstvMode m,DSPFLOAT clock);
  void sendPreamble();
  void sendVIS();
  void sendAvtHeader();
  esstvMode oldMode;
  std::vector<short> ofdmPcm;          //!< the audio of an analog OFDM picture, at the level it is played at (prepare())
  volatile bool ofdmAbort=false;
  unsigned long sampleCounter;
  double FSKIDTime();



};

#endif // SSTVTX_H
