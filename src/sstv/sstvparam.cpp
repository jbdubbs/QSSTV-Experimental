/**************************************************************************
*   Copyright (C) 2000-2019 by Johan Maes                                 *
*   on4qz@telenet.be                                                      *
*   https://www.qsl.net/o/on4qz                                           *
*                                                                         *
*   This program is free software; you can redistribute it and/or modify  *
*   it under the terms of the GNU General Public License as published by  *
*   the Free Software Foundation; either version 2 of the License, or     *
*   (at your option) any later version.                                   *
*                                                                         *
*   This program is distributed in the hope that it will be useful,       *
*   but WITHOUT ANY WARRANTY; without even the implied warranty of        *
*   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the         *
*   GNU General Public License for more details.                          *
*                                                                         *
*   You should have received a copy of the GNU General Public License     *
*   along with this program; if not, write to the                         *
*   Free Software Foundation, Inc.,                                       *
*   59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.             *
***************************************************************************/
#include "sstvparam.h"
#include "appglobal.h"
#include "supportfunctions.h"
#include "configparams.h"
#include "aofdm.h"
#include <math.h>


static int ofdmSeconds[2]={31,124};      // JB31, JB124

sOfdmLength ofdmLengthLimits(int mode) {return mode==JB124 ? sOfdmLength{30,290,124} : sOfdmLength{10,240,31};}
int ofdmSecondsOf(int mode) {return ofdmSeconds[mode==JB124 ? 1 : 0];}
void setOfdmSecondsOf(int mode,int seconds)
{
  const sOfdmLength l=ofdmLengthLimits(mode);
  ofdmSeconds[mode==JB124 ? 1 : 0]=qBound(l.min,seconds,l.max);
}
int ofdmTxSymbols(int mode) {return ofdmSecondsOf(mode)*1000/45;}
double ofdmTxImageTime(int mode) {return (2+ofdmTxSymbols(mode))*0.045;}
const aofdm::Config &ofdmConfigOf(int mode) {return mode==JB124 ? aofdm::jb124Config() : aofdm::jb31Config();}

bool autoSlantAdjust;
bool autoSave;
bool autoCleanCopy;   //!< also save a noise-reduced copy (<name>_clean) of every saved analog picture (#218)
bool rxNoiseBlanker=true;   //!< cut bursts of static out of the received audio (dsp/noiseblanker.h, #218)
bool rxOfdmSmooth=true;     //!< the smooth (total variation) decoder makes the finished picture of an analog OFDM mode (aofdm::renderImage, Quality Enhance)
bool rxAvgPhase=true;       //!< read pictures from the phase steps averaged over a few samples (filter::avgWindow, #218)
int rxPictureFilter=0;      //!< 0 standard, 1 sharp, 2 sharpest: the width of the video filter pictures of every mode are read through at least (#235)
int sensitivity;
int filterIndex;

DSPFLOAT *lineTimeTableRX=NULL;
DSPFLOAT *lineTimeTableTX=NULL;
sSSTVParam rxSSTVParam;
//sFAXParam  rxFAXParam;
sSSTVParam txSSTVParam;
//sFAXParam txFAXParam;
esstvMode sstvModeIndexRx;


esstvMode sstvModeIndexTx;


/**
 		\brief setup the lineTable 

	Setup a table containing the relative positions expressed in samples	
	\param modeIndex index of the different modes: Martin1=0 , ....
	\param clock the adjusted samplingrate
  \param transmit true if time table for transmit
*/
/*!
  A line is sync, porch, picture. The transmitter sends the sync pulse of a line at its end (after the picture of the line before), so the first line
  had none: the 30 ms stop bit of the VIS code was followed by the porch (which was sent as the colour of the first pixel) and the picture. MMSSTV, and the
  standard, send the sync pulse of the first line as well (the 1200 Hz run after the VIS data is the stop bit and the sync pulse together: 34.5 ms in
  Martin 1, 35.5 ms in P3, 37.5 in P5, 36 ms in Robot 24 and B/W 8 and 12, 39 ms in Robot 36 and 72, MP, MR and ML, 50 ms in PD, and 38.5 ms in Scottie 1, recorded from MMSSTV.EXE itself on 2026-11-20).
  Measured with MMSSTV's transmitter code, and with the program for Scottie 1 (the code of MMSSTV that the port is made from has no sync in front of Scottie,
  the program has); Scottie DX, P7 and PD120W are the same in MMSSTV's code as the modes of their families that were recorded (Scottie 1 and 2, P3 and P5, PD50 to PD290). MP73-N, MP110-N, MC110-N and MC140-N were recorded as well (MP140-N and MC180-N are the same), and SC2-60 (SC2-120 and 180 are the same). The modes that have not been
  measured (FAX480, JB60) keep the old start.
*/
bool txLeadingSync(esstvMode m)
{
  if(m==M1 || m==M2 || m==S1 || m==S2 || m==SDX || m==BW8 || m==BW12) return true;
  if(m>=R24 && m<=R72) return true;
  if(m>=SC2_60 && m<=SC2_180) return true;     // (SC2-60 recorded, 35.5 ms; SC2-120 and 180 are the same)
  if(m>=P3 && m<=P7) return true;
  if(m>=PD50 && m<=PD290) return true;     // (PD120W too: the timing of PD120 in a wider picture)
  if(m>=MP73 && m<=ML320) return true;
  if(m>=STARTNARROW && m<=ENDNARROW) return true;     // (the narrow modes: 9 ms (MP-N) and 8 ms (MC-N) of 1900 Hz right after the 24 bits of the VIS code)
  return false;
}

void setupSSTVLineTimeTable(esstvMode modeIndex,DSPFLOAT clock, bool transmit)
{
  unsigned int i;
  if(transmit)
    {
      if (lineTimeTableTX!=NULL) delete [] lineTimeTableTX;
      lineTimeTableTX=new DSPFLOAT [SSTVTable[modeIndex].numberOfDataLines+1];
      for (i=0;i<SSTVTable[modeIndex].numberOfDataLines+1;i++)
        {
          lineTimeTableTX[i]=((SSTVTable[modeIndex].imageTime*((DSPFLOAT)i))/(DSPFLOAT)SSTVTable[modeIndex].numberOfDataLines)*clock;
        }
    }
  else
  {
    if (lineTimeTableRX!=NULL) delete [] lineTimeTableRX;
    lineTimeTableRX=new DSPFLOAT [SSTVTable[modeIndex].numberOfDataLines+1];
    for (i=0;i<SSTVTable[modeIndex].numberOfDataLines+1;i++)
      {
        lineTimeTableRX[i]=((SSTVTable[modeIndex].imageTime*((DSPFLOAT)i))/(DSPFLOAT)SSTVTable[modeIndex].numberOfDataLines)*clock;
      }
  }



}

/*!
	return the linelength expressed in number of samples
*/

DSPFLOAT getLineLength(esstvMode modeIndex,DSPFLOAT clock)
{
	return (SSTVTable[modeIndex].imageTime/(DSPFLOAT)SSTVTable[modeIndex].numberOfDataLines)*clock;
}

void dumpSamplesPerLine()
{
  int i;
  for(i=0;i<ENDNARROW;i++)
    {
      QString msg=QString("%1  %2").arg(getSSTVModeNameShort((esstvMode) i)).arg(getLineLength((esstvMode) i,12000));
      logFilePtr->addToAux(msg);
      qDebug() << msg;
    }

}


/*!
	return the sync width expressed in number of samples
*/

DSPFLOAT getSyncWidth(esstvMode modeIndex,DSPFLOAT clock)
{
	return (SSTVTable[modeIndex].sync*clock);
}




/**
 * \brief setup active parameters

		Setup active parameters given the modeIndex
 * \param[in] modeIndex selected mode
 * \param[in] tx if set to true then parameters for transmit
 * \return true if successful 
*/
bool  initializeSSTVParametersIndex(esstvMode modeIndex,bool tx)
{
  if (modeIndex < NUMSSTVMODES)
    {
      if(tx) txSSTVParam=SSTVTable[modeIndex];
      else rxSSTVParam=SSTVTable[modeIndex];
      if(tx && isOfdmMode(modeIndex)) txSSTVParam.imageTime=ofdmTxImageTime(modeIndex);     // (the table has the default length)
      // FAX480: a picture is 480 lines, and the transmitter sends 20 white phasing lines before it (500 lines in all). The receiver shows every
      // line it gets, the phasing lines (when the transmitter sent them) at the top.
      if(!tx && modeIndex==FAX480) rxSSTVParam.numberOfDisplayLines=500;
      printActiveSSTVParam(tx);
      return true;
    } 
	return false;
}

/**
 * \brief print active parameters

	Print the active parameters for debugging purposes (to logFilePtr and/or console) \sa logFile
*/


#ifndef QT_NO_DEBUG
void printActiveSSTVParam(bool tx)
{

  double clock;
  sSSTVParam * SSTVParam;
  if(tx)
  {
    SSTVParam=&txSSTVParam;
    clock=txClock;
  }
  else
  {
    SSTVParam=&rxSSTVParam;
    clock=rxClock;
  }
  addToLog(QString("name=%1, shortname=%2").arg(SSTVParam->name).arg(SSTVParam->shortName),LOGPARAM);
  addToLog(QString("imageTime=%1,numpix=%2,numDisplayLines=%3, numDataLines=%4,viscode=%5").arg(SSTVParam->imageTime)
              .arg(SSTVParam->numberOfPixels).arg(SSTVParam->numberOfDisplayLines).arg(SSTVParam->numberOfDataLines).arg(QString::number(SSTVParam->VISCode,16)),LOGPARAM);
  addToLog(QString("Samplecounters imageTime=%1 , lineTime=%2").arg(rint(SSTVParam->imageTime*clock)).arg(rint(SSTVParam->imageTime*11025./SSTVParam->numberOfDataLines)),LOGPARAM);
}
#else
void printActiveSSTVParam(bool) {}
#endif

/**
 * setup parameters given the VIS code 
 * @param vc VIS code of the mode to select
 * @return Returns the modeIndex if successful else NOTVALID
*/
esstvMode lookupVIS(unsigned int vc)
{
	if(vc==0) return NOTVALID;
  esstvMode t=M1;
  do
    {
      if (SSTVTable[(int)t].VISCode==vc)
    {
        break;
      }
	    t=(esstvMode)(t+1);
    }
  while (t<NUMSSTVMODES);
  if(t>=NUMSSTVMODES) return NOTVALID;
	return t;
}

/**
	\brief longname lookup
	
	Returns the long name of the mode
	\param[in] modeIndex selected mode 
	\return  short name of the mode or empty string if not a valid mode
*/

QString getSSTVModeNameLong(esstvMode modeIndex)
{
	if(modeIndex==NOTVALID) return QString("");
	return(SSTVTable[(int)modeIndex].name);
}

/**
	\brief shortname lookup
	
	Returns the short name of the mode
	\param[in] modeIndex selected mode 
	\return short name of the mode or empty string  if not a valid mode
*/

QString getSSTVModeNameShort(esstvMode modeIndex)
{
  if(modeIndex==NOTVALID) return QString("");
  return(SSTVTable[(int)modeIndex].shortName);
}








// if slant \ raise image time

/**
	\brief parameter table for all SSTV, FAX and CALIBRATION modes
*/
sSSTVParam SSTVTable[NUMSSTVMODES+1]=
{
//  name      shortName  mode      imagetime Pix Dis Txl  VIS     sync    fp      bp     blank   synctx   fptx    bptx    blanktx
  {"Martin 1"  ,"M1",     M1,      114.290176,320,256,256,0xAC  ,0.004862,0.000572,0.000572,0.000572,0.004862,0.000572,0.000572,0.000572,0.,1900,400 },
  {"Martin 2"  ,"M2",     M2,       58.060288,320,256,256,0x28  ,0.004862,0.000572,0.000572,0.000572,0.004862,0.000572,0.000572,0.000572,0.,1900,400 },
  {"Scottie 1" ,"S1",     S1,      109.624320,320,256,256,0x3C  ,0.00900,0.00000,0.00150,0.00150,0.00900,0.00000,0.00150,0.00150,0.,1900,400 },
  {"Scottie 2" ,"S2",     S2,       71.089152,320,256,256,0xB8  ,0.00900,0.00000,0.00150,0.00150,0.00900,0.00000,0.00150,0.00150,0.,1900,400 },
  {"Scottie DX","SDX",    SDX,     268.876800,320,256,256,0xCC  ,0.00900,0.00000,0.00150,0.00150,0.00900,0.00000,0.00150,0.00150,0.,1900,400 },
  {"SC2 60",    "SC2-60", SC2_60,   61.538458,320,256,256,0xBB  ,0.0055006,0.00000,0.00050,0.00000,0.0055006,0.00000,0.00050,0.00000,0.,1900,400 },
  {"SC2 120",   "SC2-120",SC2_120, 121.733755,320,256,256,0x3F  ,0.00552248,0.00000,0.00050,0.00000,0.00552248,0.00000,0.00050,0.00000,0.,1900,400 },
  {"SC2 180",   "SC2-180",SC2_180, 182.027187,320,256,256,0xB7  ,0.0055437,0.00000,0.00050,0.00000,0.0055437,0.00000,0.00050,0.00000,0.,1900,400 },
  {"Robot 24",  "R24",    R24,      24.000000,160,120,120,0x84  ,0.00600,0.00000,0.00200,0.00400,0.00600,0.00000,0.00200,0.00400,0.,1900,400 },
  {"Robot 36"  ,"R36",    R36,      36.000000,320,240,240,0x88  ,0.00900,0.00000,0.00300,0.00600,0.00900,0.00000,0.00300,0.00600,0.,1900,400 },
  {"Robot 72"  ,"R72",    R72,      72.000000,320,240,240,0x0C  ,0.00900,0.00000,0.00300,0.00600,0.00900,0.00000,0.00300,0.00600,0.,1900,400 },
  {"P3"        ,"P3" ,    P3,      203.050000,640,496,496,0x71  ,0.005208,0.001042,0.001042,0.001042,0.005208,0.001042,0.001042,0.001042,0.,1900,400 },
  {"P5"        ,"P5" ,    P5,      304.575000,640,496,496,0x72  ,0.007813,0.001562,0.001562,0.001562,0.007813,0.001562,0.001562,0.001562,0.,1900,400 },
  {"P7"        ,"P7" ,    P7,      406.100000,640,496,496,0xF3  ,0.010417,0.002083,0.002083,0.002083,0.010417,0.002083,0.002083,0.002083,0.,1900,400 },
  {"B/W 8"     ,"BW8" ,   BW8,       8.027651,160,120,120,0x82  ,0.00600,0.00000,0.00200,0.00000,0.00600,0.00000,0.00200,0.00000,0.,1900,400 },
  {"B/W 12"    ,"BW12" ,  BW12,     12.000000,160,120,120,0x86  ,0.00600,0.00000,0.00200,0.00000,0.00600,0.00000,0.00200,0.00000,0.,1900,400 },
  {"PD50"      ,"PD50",   PD50,     49.684480,320,256,128,0xDD  ,0.02000,0.00000,0.00208,0.00000,0.02000,0.00000,0.00208,0.00000,0.,1900,400 },
  {"PD90"      ,"PD90",   PD90,     89.989120,320,256,128,0x63  ,0.02000,0.00000,0.00208,0.00000,0.02000,0.00000,0.00208,0.00000,0.,1900,400 },
  {"PD120"     ,"PD120",  PD120,   126.103040,640,496,248,0x5F  ,0.02000,0.00000,0.00208,0.00000,0.02000,0.00000,0.00208,0.00000,0.,1900,400 },
  {"PD120W"    ,"PD120W", PD120W,  130.84420,768,432,216,0x65  ,0.02000,0.00000,0.00208,0.00000,0.02000,0.00000,0.00208,0.00000,0.,1900,400 },
  {"PD160"     ,"PD160",  PD160,   160.883200,512,400,200,0xE2  ,0.02000,0.00000,0.00208,0.00000,0.02000,0.00000,0.00208,0.00000,0.,1900,400 },
  {"PD180"     ,"PD180",  PD180,   187.051520,640,496,248,0x60  ,0.02000,0.00000,0.00208,0.00000,0.02000,0.00000,0.00208,0.00000,0.,1900,400 },
  {"PD240"     ,"PD240",  PD240,   248.000000,640,496,248,0xE1  ,0.02000,0.00000,0.00208,0.00000,0.02000,0.00000,0.00208,0.00000,0.,1900,400 },
  {"PD290"     ,"PD290",  PD290,   288.682240,800,616,308,0xDE  ,0.02000,0.00000,0.00208,0.00000,0.02000,0.00000,0.00208,0.00000,0.,1900,400 },
  {"MP73"      ,"MP73",   MP73,     72.960000,320,256,128,0x2523,0.00900,0.00000,0.00100,0.00000,0.00900,0.00000,0.00100,0.00000,0.,1900,400 },
  {"MP115"     ,"MP115",  MP115,   115.456000 ,320,256,128,0x2923,0.00900,0.00000,0.00100,0.00000,0.00900,0.00000,0.00100,0.00000,0.,1900,400 },
  {"MP140"     ,"MP140",  MP140,   139.520000,320,256,128,0x2A23,0.00900,0.00000,0.00100,0.00000,0.00900,0.00000,0.00100,0.00000,0.,1900,400 },
  {"MP175"     ,"MP175",  MP175,   175.360000,320,256,128,0x2C23,0.00900,0.00000,0.00100,0.00000,0.00900,0.00000,0.00100,0.00000,0.,1900,400 },
  {"MR73"      ,"MR73",   MR73,     73.292800 ,320,256,256,0x4523,0.00900,0.00000,0.00100,0.00000,0.00900,0.00000,0.00100,0.00000,0.,1900,400 },
  {"MR90"      ,"MR90",   MR90,     90.188800 ,320,256,256,0x4623,0.00900,0.00000,0.00100,0.00000,0.00900,0.00000,0.00100,0.00000,0.,1900,400 },
  {"MR115"     ,"MR115",  MR115,   115.276800 ,320,256,256,0x4923,0.00900,0.00000,0.00100,0.00000,0.00900,0.00000,0.00100,0.00000,0.,1900,400 },
  {"MR140"     ,"MR140",  MR140,   140.364800 ,320,256,256,0x4a23,0.00900,0.00000,0.00100,0.00000,0.00900,0.00000,0.00100,0.00000,0.,1900,400 },
  {"MR175"     ,"MR175",  MR175,   175.180800 ,320,256,256,0x4c23,0.00900,0.00000,0.00100,0.00000,0.00900,0.00000,0.00100,0.00000,0.,1900,400 },
  {"ML180"     ,"ML180",  ML180,   180.196800 ,640,496,496,0x8523,0.00900,0.00000,0.00100,0.00000,0.00900,0.00000,0.00100,0.00000,0.,1900,400 },
  {"ML240"     ,"ML240",  ML240,   239.716800 ,640,496,496,0x8623,0.00900,0.00000,0.00100,0.00000,0.00900,0.00000,0.00100,0.00000,0.,1900,400 },
  {"ML280"     ,"ML280",  ML280,   280.388800 ,640,496,496,0x8923,0.00900,0.00000,0.00100,0.00000,0.00900,0.00000,0.00100,0.00000,0.,1900,400 },
  {"ML320"     ,"ML320",  ML320,   320.068800 ,640,496,496,0x8A23,0.00900,0.00000,0.00100,0.00000,0.00900,0.00000,0.00100,0.00000,0.,1900,400 },
  // RX bp (0.00187) is deliberately shorter than TX bpt (0.00208): the sync detector and the video
  // demodulator are separate filter chains with different group delays, so a receiver that times pixels
  // purely from the detected sync position needs its own porch value to land on the right sample -- the
  // same reason PD's tables above use a longer TX bp than RX bp, just applied on the other side here since
  // JB60 has no other decoder to stay compatible with. Found and measured with tests/jb60_loopback and
  // tests/filedecode (see the "receive-timing regression" check and the loopback README's "the application
  // against this harness" section); 0.00208 both sides (the original value) cost about 0.6 dB and undid most
  // of the wide video filter's gain.
  {"JB60"      ,"JB60",   JB60,     61.26592,640,496,248,0x66  ,0.02000,0.00000,0.00187,0.00000,0.02000,0.00000,0.00208,0.00000,0.,1900,400 },
  {"FAX480"    ,"FAX480", FAX480,  133.63200,512,480,500,0x55  ,0.00512,0.00000,0.00000,0.00000,0.00512,0.00000,0.00000,0.00000,0.,1900,400 },
  {"AVT24"     ,"AVT24",  AVT24,    22.50000,128,120,120,0xc0  ,0.00500,0.00080,0.00050,0.00050,0.00500,0.00080,0.00000,0.00050,0.,1900,400 },
  {"AVT90"     ,"AVT90",  AVT90,    90.000000,320,240,240,0x44  ,0.00500,0.00080,0.00050,0.00050,0.00500,0.00080,0.00000,0.00050,0.,1900,400 },
  {"AVT94"     ,"AVT94",  AVT94,    93.75000,320,200,200,0x48  ,0.00500,0.00080,0.00050,0.00050,0.00500,0.00080,0.00000,0.00050,0.,1900,400 },
// narrowModes
  {"MP73-Narrow" ,"MP73-N",   MP73N,   72.960000,320,256,128, 0x5C256D,0.00900,0.00000,0.00100,0.00000,0.00900,0.00000,0.00100,0.00000,0.,2172,128 },
  {"MP110-Narrow" ,"MP110-N", MP110N, 109.824000,320,256,128, 0x44456D,0.00900,0.00000,0.00100,0.00000,0.00900,0.00000,0.00100,0.00000,0.,2172,128 },
  {"MP140-Narrow" ,"MP140-N", MP140N, 139.520000,320,256,128 ,0x40556D,0.00900,0.00000,0.00100,0.00000,0.00900,0.00000,0.00100,0.00000,0.,2172,128 },
  {"MC110-Narrow" ,"MC110-N",   MC110N,   109.696000, 320,256,256,   0x05456D,0.00800,0.00000,0.00050,0.00000,0.00800,0.00000,0.00050,0.00000,0.,2172,128 },
  {"MC140-Narrow" ,"MC140-N",   MC140N,   140.416000, 320,256,256,   0x01556D,0.00800,0.00000,0.00050,0.00000,0.00800,0.00000,0.00050,0.00000,0.,2172,128 },
  {"MC180-Narrow" ,"MC180-N",   MC180N,   180.352000, 320,256,256,   0x0D656D,0.00800,0.00000,0.00050,0.00000,0.00800,0.00000,0.00050,0.00000,0.,2172,128 },
// analog OFDM (src/analogofdm): the picture is sent as the values of transform coefficients on OFDM carriers, for as long as the operator
// wants; imageTime is the default length (686 symbols of 45 ms). No sync pulses: the table values of a line mode mean nothing here.
  {"JB31"      ,"JB31",   JB31,     30.87000,320,240,240,0x1923,0.00000,0.00000,0.00000,0.00000,0.00000,0.00000,0.00000,0.00000,0.,1900,400 },
  {"JB124"     ,"JB124",  JB124,   124.0000,640,496,496,0x1A23,0.00000,0.00000,0.00000,0.00000,0.00000,0.00000,0.00000,0.00000,0.,1900,400 },
  {"No Mode"   ,"NOTVALID",NOTVALID ,0.00000,0,0,0,0x0000,0.00000,0.00000,0.000000,0.0000,0.00000,0.00000,0.000000,0.0000,0.,0,0}
};


//sFAXParam FAXTable[NUMFAXMODES+1]=
//{
////  name      shortName     mode      modulation     lpm  ioc  lines  pixels carr dev  start sFreq stop sFreq  phL invert  colorM
	

//#ifndef QT_NO_DEBUG







// * \brief setup active parameters





/***
 		\brief setup the FAX lineTable 

	Setup a table containing the relative positions expressed in samples	
	\param clock the adjusted samplingrate
*/

//}

quint32 getMaxLineSamples()
{
  int i;
  DSPFLOAT maxTime=0;
  DSPFLOAT time;
  for(i=M1;i<=FAX480;i++)
  {
    time=SSTVTable[i].imageTime/(DSPFLOAT)SSTVTable[i].numberOfDataLines;
    if(time>maxTime) maxTime=time;
  }
  return rint(maxTime*SAMPLERATE);
}

