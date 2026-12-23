#ifndef SSTVPARAM_H
#define SSTVPARAM_H
#include <QString>
#include "appglobal.h"

/** \file */

/**
SSTV Parameter functions
@author Johan Maes - ON4QZ
*/


//#define NUMFAXMODES 3 //!< Number of FAX Modes for RX and TX


#define GREENLINE 0 //!< index for green line buffer
#define BLUELINE 1  //!< index for blue line buffer
#define REDLINE 2		//!< index for red line buffer
#define YLINEODD 3 //!< index for intensity line buffer 0 
#define YLINEEVEN 4 //!< index for intensity line buffer 1

#define DEMODAM 0
#define DEMODFM 1



/**
  \brief SSTV Modes

  M1 to FAX480 are using sync pulses, AVT modes do not use syncs.
*/
enum esstvMode
{
  M1,
  M2,
  S1,
  S2,
  SDX,
  SC2_60,
  SC2_120,
  SC2_180,
  R24,
  R36,
  R72,
  P3,
  P5,
  P7,
  BW8,
  BW12,
  PD50,
  PD90,
  PD120,
  PD120W,
  PD160,
  PD180,
  PD240,
  PD290,
  MP73,
  MP115,
  MP140,
  MP175,
  MR73,
  MR90,
  MR115,
  MR140,
  MR175,
  ML180,
  ML240,
  ML280,
  ML320,
  JB60,
  FAX480,
  AVT24,
  AVT90,
  AVT94,
  MP73N,
  MP110N,
  MP140N,
  MC110N,
  MC140N,
  MC180N,
  JB31,
  JB124,
  NOTVALID
};

#define NUMSSTVMODES NOTVALID //!< Number of SSTV Modes for RX and TX
#define STARTNARROW MP73N
#define ENDNARROW MC180N
#define STARTOFDM JB31          //!< the analog OFDM modes (src/analogofdm): not line by line, no sync pulses, received by sstvRx, started by its VIS code
#define ENDOFDM JB124

#define FAX480PHASINGLINES 20   // white lines with a sync pulse that FAX480 sends before its 480 lines of picture
#define STARTWIDE M1
#define ENDWIDE FAX480


/*

// struct used in frequency detection
struct sTimeFreq
{
  DSPFLOAT t;            // time in sec
  DSPFLOAT dt;           // minimum duration in sec
  unsigned int f;     // frequency to detect (freq=0 if any freq)
};
*/

/** \brief sstv parameter structure

  Structure containing all the mode depended parameters  Some of the parameters are updated at run time

*/

struct sSSTVParam
{
  QString name;
  QString shortName;
  enum esstvMode mode;
  DSPFLOAT imageTime;
  unsigned int numberOfPixels; // NumberOfPixels per Line
  unsigned int numberOfDisplayLines;
  unsigned int numberOfDataLines;  // data lines
  quint32 VISCode;
  float sync;			//used for rx
  float fp;
  float bp;
  float blank;
  float synct;		// used for tx
  float fpt;
  float bpt;
  float blankt;
  DSPFLOAT pixelDuration;
  int subcarrier;
  int deviation;
};



extern sSSTVParam SSTVTable[NUMSSTVMODES+1];
//extern sFAXParam FAXTable[NUMFAXMODES+1];

extern sSSTVParam rxSSTVParam;
//extern sFAXParam  rxFAXParam;
extern sSSTVParam txSSTVParam;
//extern sFAXParam txFAXParam;
extern DSPFLOAT *lineTimeTableRX;
extern DSPFLOAT *lineTimeTableTX;


void setupSSTVLineTimeTable(esstvMode modeIndex,DSPFLOAT clock,bool transmit);
DSPFLOAT getLineLength(esstvMode modeIndex,DSPFLOAT clock);
DSPFLOAT getSyncWidth(esstvMode modeIndex,DSPFLOAT clock);
bool txLeadingSync(esstvMode m);          //!< the transmitter sends the sync pulse of the first line, as MMSSTV does (the stop bit of the VIS code and the sync pulse run together)
//void setupFAXLineTimeTable(DSPFLOAT clock);
bool  initializeSSTVParametersIndex(esstvMode modeIndex,bool tx);
//bool  initializeFAXParametersIndex(efaxMode modeIndex,bool tx);
esstvMode lookupVIS(unsigned int vc);
inline bool isOfdmMode(int m) {return m>=STARTOFDM && m<=ENDOFDM;}

namespace aofdm {struct Config;}
const aofdm::Config &ofdmConfigOf(int mode);     //!< the modem of an analog OFDM mode (picture size, profile, VIS code)

// The length of an analog OFDM transmission is the operator's choice (the picture gets better the longer it lasts; the table has the default). Every
// mode has its own: JB124 has four times the picture of JB31 and takes about four times as long for as good a picture.
struct sOfdmLength {int min,max,def;};
sOfdmLength ofdmLengthLimits(int mode);   //!< seconds: JB31 10 to 240 (31), JB124 30 to 290 (124)
int ofdmSecondsOf(int mode);              //!< what the Transmit tab says for that mode (and --length)
void setOfdmSecondsOf(int mode,int seconds);   //!< (kept within the limits)
int ofdmTxSymbols(int mode);              //!< data symbols of 45 ms for that
double ofdmTxImageTime(int mode);         //!< seconds of the picture part of a transmission: the two training symbols and the data symbols
QString getSSTVModeNameLong(esstvMode m);
QString getSSTVModeNameShort(esstvMode m);

void dumpSamplesPerLine();
//QString getFAXModeNameLong(efaxMode m);
//QString getFAXModeShort(efaxMode m);

void printActiveSSTVParam(bool tx);
//void copyCustomParam(bool tx);
quint32 getMaxLineSamples();

extern bool autoSlantAdjust;
extern bool autoSave;
extern bool autoCleanCopy;
extern bool rxNoiseBlanker;
extern bool rxAvgPhase;
extern bool rxOfdmSmooth;   //!< a finished JB31 or JB124 picture is made with the smooth decoder (Quality Enhance); off: the plain estimate
extern int rxPictureFilter;
#define NUMBEROFSENSITIVITIES 4   // the rows of sensitivityArray (syncprocessor.cpp): sensitivity is an index into it
extern int sensitivity;
extern esstvMode sstvModeIndexRx;
extern esstvMode sstvModeIndexTx;
#endif





