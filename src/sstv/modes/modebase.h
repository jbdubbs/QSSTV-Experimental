/***************************************************************************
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
#ifndef MODEBASE_H
#define MODEBASE_H
#include <vector>
#include "../sstvparam.h"
#include "imageviewer.h"
#include <math.h>

#define MODESTATESCALER 10

#define stHUNT			 (0*MODESTATESCALER)
#define stColorLine0 (10*MODESTATESCALER)
#define stColorLine1 (20*MODESTATESCALER)
#define stColorLine2 (30*MODESTATESCALER)
#define stColorLine3 (40*MODESTATESCALER)
#define stG1				 (60*MODESTATESCALER)
#define stG1a				 (65*MODESTATESCALER)
#define stG2				 (70*MODESTATESCALER)
#define stG2a				 (75*MODESTATESCALER)
#define stSync			 (80*MODESTATESCALER)
#define stFP				(120*MODESTATESCALER)
#define stBP				(130*MODESTATESCALER)
#define st1900B			(150*MODESTATESCALER)
#define st1900E     (160*MODESTATESCALER)
#define stWAIT      (170*MODESTATESCALER)
#define stHALF      (180*MODESTATESCALER)
#define stFULL      (190*MODESTATESCALER)
#define stBITS			(200*MODESTATESCALER)

#define AVGFRQOFFSET 20



class imageViewer;

class modeBase
{
public:
  enum embState {MBERROR,MBSETUPLINE,MBPIXELS,MBSYNC,MBENDOFLINE,MBEOIMAGE,MBRXWAIT,MB1500,MB2300,MBTXGAP,MBTXGAPROBOT};
  enum eModeBase {MBRUNNING,MBENDOFIMAGE,MBABORTED};
  modeBase(esstvMode m,unsigned int len,bool tx,bool narrowMode);
	virtual ~modeBase();
  /*!
    \brief initialize mode specific items
    This function is called by modeInit(), and can overwrite some or all of the local parameters. At least it should set the visible length.
    \param[in] clock  can be the rxClock or the txClock
*/
	virtual void setupParams(double clock)=0;

	virtual bool getPixels();
  virtual unsigned long adjustSyncPosition(unsigned long syncPos0,bool isRetrace)
		{
     if(isRetrace) return syncPos0;
     else return (syncPos0+10);
		}
  virtual void setStartPosition(unsigned int) {}   // where the picture starts, when it is known before its first process() (an AVT picture: the end of the VIS code)
	void redrawFast(bool r);
  virtual eModeBase process(quint16 *demod, unsigned int syncPos, bool goToSync, unsigned int rxPos);
  void init(DSPFLOAT clk);
  unsigned int *debugStatePtr;
  void abort();
  esstvMode getMode() { return mode;}
  eModeBase transmitImage(imageViewer *iv);
  void setRxSampleCounter(int sc) { rxSampleCounter=sc;}
  void saveImage();
  int receivedLines() {return displayLineCounter;}
  int imageLines() {return activeSSTVParam->numberOfDisplayLines;}
  int imagePixels() {return activeSSTVParam->numberOfPixels;}
  bool aborted() {return !abortRun;}
  bool isNarrow() {return narrow;}
  void setVideoWidthScale(double a) {videoWidthScale=a;}   //!< the width of the video filter the pixels are read through, in times the picture filter (sstvRx)
  void setNoiseDemod(quint16 *d) {noiseDemodPtr=d;}
  void setConfidenceDemod(quint16 *d) {confDemodPtr=d;}   //!< the confidence of each demodulated sample, 0..255 (sstvRx::bufferConfidence), same indices as the demod   //!< the demodulated signal of the narrow video filter, where the noise is measured whatever filter the pixels come from
  unsigned int syncNoiseMeasurements() const {return syncNoiseLines;}   //!< sync pulses measured so far (see syncNoise)
  double syncNoiseVarianceHz2() const {return syncNoiseVariance;}       //!< variance (Hz squared) of the demodulated tone in the last pulse measured
protected:
  bool robotLevels() const;
  QRgb *rxRow(); // the scan line of the picture row displayLineCounter, or NULL when that row is not in the picture (#221)
  //! number of sync pulses whose noise has been measured since the picture was set up, and the variance (Hz squared) of the last one (see syncNoise)
  unsigned int syncNoiseLines;
  double syncNoiseVariance;
  static void robotYRyBy(QRgb c,int &y,int &ry,int &by);
	DSPFLOAT visibleLineLength;
	esstvMode mode;
	bool transmit;
	bool fastRedraw;
	DSPFLOAT fp;
	DSPFLOAT bp;
	DSPFLOAT blank;
	DSPFLOAT syncDuration;
	DSPFLOAT localClock;

  quint16 sample;
  DSPFLOAT start;
  sSSTVParam *activeSSTVParam;


	unsigned int marker;
  DSPFLOAT markerFloat;
	unsigned int syncPosition;
	unsigned int syncEndPosition;
	unsigned int lineCounter;
	unsigned int displayLineCounter;
	unsigned int pixelCounter;
	unsigned int sampleCounter;
	embState state;
	unsigned int subLine;
	unsigned int length;

	unsigned char *greenArrayPtr;
	unsigned char *blueArrayPtr;
	unsigned char *redArrayPtr;
	unsigned char *yArrayPtr;
	unsigned char *pixelArrayPtr;
	unsigned int *pixelPositionTable;
  unsigned int segmentPixels; //!< pixels in the current sub line (defaults to numberOfPixels, modes with shorter segments override it)
  unsigned int debugState;
  uint avgFreqGap;
  uint avgFreqGapCounter;
  quint16 *noiseDemodPtr;
  // the confidence map of the picture (issue #218): each pixel the mode samples keeps the confidence of its sample, in an array beside its color
  // array (green, blue, red, y); a row of the picture gets, per pixel, the lowest of the arrays filled for it (rxRow)
  quint16 *confDemodPtr=nullptr;
  quint16 confSample=255;
  std::vector<unsigned char> confArr[4];
  unsigned int confCount[4]={0,0,0,0};
  void storeConfidence(unsigned int px);
  void writeConfidenceRow(unsigned int line);
  double videoWidthScale;
  void holdEdges(unsigned char *a,double pixelDuration);
  double syncNoiseSum,syncNoiseSumSq;  //!< the demodulated tone inside the sync pulse being received (it is one tone, so what moves is noise)
  unsigned int syncNoiseCount;
  void syncNoise(unsigned int syncEnd,quint16 noiseSample);
  void syncNoiseEnd();
  uint separatorFreq[2]; //!< Robot 36: the tone (Hz) measured in the first and the second separator of the line pair being received (0: not measured)

	DSPFLOAT txFreq;
	unsigned int txDur;
	void deleteBuffers();
	virtual void showLine();
	void combineColors();
	void yuvConversion(unsigned char *array);
  void yuvConversion(const unsigned char *array,const unsigned char *redArray,const unsigned char *blueArray);
  void grayConversion();
  /*!
      \brief setup the rx mode timing for one subline  at a time.

      Each line is subdivided in subLines. A subLine can be a pixel line, a delay or a sync. This function is called from the receive function in the modebase.
  */
  virtual embState rxSetupLine()=0;

/**
      \brief setup the tx mode timing for one subline  at a time.

      Each line is subdivided in subLines. A subLine can be a pixel line, a delay or a sync. This function is called from transmit function in the modebase.
  */
  virtual embState txSetupLine()=0;

  virtual void getLine();
  imageViewer *txImage() {return txImPtr;}
  void getLineY(bool evenodd);
  void getLineBW();
  int rxSampleCounter;
  DSPFLOAT syncFreq;
  DSPFLOAT lowerFreq;


private:
  void switchState(embState  newState);
  void sendPixelBuffer();
  bool abortRun;
  bool isRunning;
  imageViewer *txImPtr;
  int avgSample;
  int avgSampleCounter;
  bool narrow;


};

#endif
