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
#include <algorithm>
#include "applog.h"
#include "modebase.h"
#include "appglobal.h"
#include "configparams.h"
#include "dispatcher.h"
#include "synthes.h"
#include "rxwidget.h"
#include "txwidget.h"
#include <QApplication>
#include "logging.h"

const QString stateStr[modeBase::MBTXGAPROBOT+1]=
{
  "ERROR",
  "SETUPLINE",
  "PIXELS",
  "SYNC",
  "ENDOFLINE",
  "EOIMAGE",
  "RXWAIT",
  "MB1500",
  "MB2300",
  "TXGAP",
  "TXGAPROBOT"
};



modeBase::modeBase(esstvMode m, unsigned int len, bool tx, bool narrowMode)
{
  noiseDemodPtr=NULL;
  videoWidthScale=1.0;
  syncNoiseLines=0;
  syncNoiseVariance=0;
  syncNoiseSum=syncNoiseSumSq=0;
  syncNoiseCount=0;
  mode=m;
  narrow=narrowMode;
  if(narrow)
    {
     lowerFreq=2044;
     syncFreq=1900;
    }
  else
    {
      lowerFreq=1500;
      syncFreq=1200;
    }


  transmit=tx;
  length=len;
  greenArrayPtr=NULL;
  blueArrayPtr=NULL;
  redArrayPtr=NULL;
  yArrayPtr=NULL;
  pixelArrayPtr=NULL;
  pixelPositionTable=NULL;
  debugStatePtr=NULL;
  separatorFreq[0]=separatorFreq[1]=0;
  addToLog(QString("mb constructor mode=%1").arg((int) m),LOGMODES);
  if(transmit)
    {
      localClock=txClock;
      activeSSTVParam=&txSSTVParam;
    }
  else
    {
      localClock=rxClock;
      activeSSTVParam=&rxSSTVParam;
    }
}

modeBase::~modeBase()
{
  deleteBuffers();
}


/**
    \brief delete existing buffers

    Deletes all buffers, and sets the pointers to NULL;
 */
void modeBase::deleteBuffers()
{
  if(pixelPositionTable) delete [] pixelPositionTable;
  if(greenArrayPtr) delete [] greenArrayPtr;
  if(blueArrayPtr) delete [] blueArrayPtr;
  if(redArrayPtr) delete [] redArrayPtr;
  if(yArrayPtr) delete [] yArrayPtr;
  if(debugStatePtr) delete [] debugStatePtr;
  greenArrayPtr=blueArrayPtr=redArrayPtr=yArrayPtr=NULL;
  debugStatePtr=NULL;
  pixelPositionTable=NULL;
}

/**
  \brief initialize the selected mode

  This function initializes all buffers and mode parameters. The localClock will be set to rxClk if rxClk is not zero in receive mode, else the rxClock of the configuration will be used. The localClock is always equal to the txClock from the configuration while in transmit mode;
  \param[in] clk adjusted receive clock
*/

void modeBase::init(DSPFLOAT clk)
{
  localClock=clk;
  lineCounter=0;
  displayLineCounter=0;
  subLine=0;
  sampleCounter=0;
  setupSSTVLineTimeTable(mode,localClock,transmit);
  state=MBSETUPLINE;
  debugState=stHUNT;
  deleteBuffers();
  pixelPositionTable=new unsigned int[activeSSTVParam->numberOfPixels];
  greenArrayPtr=new unsigned char[activeSSTVParam->numberOfPixels];
  blueArrayPtr=new unsigned char[activeSSTVParam->numberOfPixels];
  redArrayPtr=new unsigned char[activeSSTVParam->numberOfPixels];
  yArrayPtr=new unsigned char[activeSSTVParam->numberOfPixels];
  for(int k=0;k<4;k++) {confArr[k].assign(activeSSTVParam->numberOfPixels,0); confCount[k]=0;}
  segmentPixels=activeSSTVParam->numberOfPixels;
  debugStatePtr=new unsigned int [length];
  for(unsigned int i=0;i<length;i++)
    {
      debugStatePtr[i]=stHUNT;
    }
  if(transmit)
    {
      fp=activeSSTVParam->fpt*localClock;
      bp=activeSSTVParam->bpt*localClock;
      blank=activeSSTVParam->blankt*localClock;
    }
  else
    {
      fp=activeSSTVParam->fp*localClock;
      bp=activeSSTVParam->bp*localClock;
      blank=activeSSTVParam->blank*localClock;
    }
  syncDuration=(transmit ? activeSSTVParam->synct : activeSSTVParam->sync)*localClock;
  setupParams(localClock);
  activeSSTVParam->pixelDuration=visibleLineLength/(double)activeSSTVParam->numberOfPixels;
  avgSample=0;
  avgSampleCounter=0;
  syncNoiseLines=0;
  syncNoiseSum=syncNoiseSumSq=0;
  syncNoiseCount=0;
  isRunning=false;
  //  if(transmit)
  //    {
  //      txWidgetPtr->getImageViewerPtr()->createImage(QSize(activeSSTVParam->numberOfPixels,activeSSTVParam->numberOfDisplayLines),QColor(128,128,128));
  //    }
  //  else
  //    {
  //     rxWidgetPtr->getImageViewerPtr()->createImage(QSize(activeSSTVParam->numberOfPixels,activeSSTVParam->numberOfDisplayLines),QColor(128,128,128));
  //    }
}


void modeBase::redrawFast(bool r)
{
  fastRedraw=r;
  if (!fastRedraw)
    {
      lineDisplayEvent *ce= new lineDisplayEvent(displayLineCounter);
      QApplication::postEvent( dispatcherPtr, ce );  // Qt will delete it when done
    }
}

/**
  \brief the pixels at the two ends of a line of the picture are what the video filter makes of the tone of the picture and the tones round it

  The video filter takes about a millisecond to rise (less, in a wider filter), and what is before and after the part of a line that holds the
  picture is the porch, the sync pulse or a separator, at 1200 to 1500 Hz, which is black or blacker than black. The first and last pixels of
  a line are therefore pulled toward black, and where the chroma of Robot ends, both chroma values toward zero: the last pixels are green
  (a column of pure green and a ramp over six pixels in Robot 36, issue #213). The pixels the filter has reached into (EDGEHOLDMS, shorter the
  wider the filter) are replaced by the pixels next to them that it has not, mirrored about the end of the zone. A line end in a simulation of the
  filter comes out within 4 levels of 255 of the truth (26 for what comes out of the filter, 3 for one pixel repeated over the zone), and does not
  depend on knowing the end of the line to better than the timing of the picture allows; the alternatives (undoing the known step to the porch, the
  filter truncated at the end, a short filter for the last pixels) were less accurate, or much worse when the end is a few samples off.

  One pixel repeated over the zone was the first version: it drew a streak in every row of a noisy picture, four pixels wide in luma and up to eight in
  chroma, on both sides; the mirror has the grain of the picture in it. Fitting the ramp of the filter and keeping the residual did not work
  (the ramp is clipped at 0, and is not a polynomial).
  \param a the n pixels of a line
  \param pixelDuration the duration of a pixel (samples)
*/

#define EDGEHOLDMS 1.0

void modeBase::holdEdges(unsigned char *a,double pixelDuration)
{
  unsigned int n=activeSSTVParam->numberOfPixels;
  if(pixelDuration<=0 || n<24) return;
  unsigned int k=(unsigned int)ceil(EDGEHOLDMS*SAMPLERATE/1000./(videoWidthScale*pixelDuration));
  if(k<1) k=1;
  if(k>8) k=8;
  if(k>n/8) k=n/8;
  for(unsigned int j=0;j<k;j++)
    {
      a[k-1-j]=a[k+j];                 // left end: the pixel just inside the zone is the first one of the zone, and so on
      a[n-k+j]=a[n-k-1-j];             // right end
    }
}

/**
  \brief noise of the demodulated signal, measured on the sync pulses

  A sync pulse is one tone (1200 Hz) for several milliseconds, so what the demodulator output does inside it is noise (the filter's own
  rise and fall at the two ends are left out: SYNCNOISETRIMMS, which also covers the delay between the mode's time line and the signal).
  The variance of the samples says how noisy the signal is in the units of the picture (Hz), whatever the cause (noise, QRN, fading); the
  receiver chooses the bandwidth of its video filter by it (sstvRx).
  \param syncEnd the sample counter where the pulse ends
*/

#define SYNCNOISETRIMMS 2.0
#define SYNCNOISEMINSAMPLES 16

void modeBase::syncNoise(unsigned int syncEnd,quint16 noiseSample)
{
  double trim=SYNCNOISETRIMMS*SAMPLERATE/1000.;
  double first=(double)syncEnd-syncDuration+trim;
  double last=(double)syncEnd-trim;
  if((double)sampleCounter<first || (double)sampleCounter>=last) return;
  syncNoiseSum+=noiseSample;
  syncNoiseSumSq+=(double)noiseSample*noiseSample;
  syncNoiseCount++;
}

void modeBase::syncNoiseEnd()
{
  if(syncNoiseCount>=SYNCNOISEMINSAMPLES)
    {
      double n=syncNoiseCount;
      double var=(syncNoiseSumSq-syncNoiseSum*syncNoiseSum/n)/(n-1.);
      syncNoiseVariance=var<0?0:var;
      syncNoiseLines++;
    }
  syncNoiseSum=syncNoiseSumSq=0;
  syncNoiseCount=0;
}

modeBase::eModeBase modeBase::process(quint16 *demod,unsigned int syncPos,bool goToSync,unsigned int rxPos)
{
  Q_UNUSED (rxPos);
  unsigned int i=0;
  if(goToSync)
    {
      if(syncPos >=length)
        {
          addToLog(QString("modebase:process: syncPos: %1 > length %2").arg(syncPos).arg(length),LOGMODES);
          return MBENDOFIMAGE;
        }
      else
        {
          for(i=0;i<syncPos;i++)  ;//debugStatePtr[i]=debugState;
        }
      rxSampleCounter+=syncPos;
    }
  for(;i<length;i++)
    {
      if(state==MBSETUPLINE)
        {
          switchState(rxSetupLine());
          if(state==MBENDOFLINE)
            {
              showLine();
              if (!fastRedraw)
                {
                  lineDisplayEvent *ce= new lineDisplayEvent(displayLineCounter);
                  QApplication::postEvent( dispatcherPtr, ce );  // Qt will delete it when done
                }
              lineCounter++;
              if (displayLineCounter>=activeSSTVParam->numberOfDisplayLines)
                {
                  switchState(MBEOIMAGE);
                }
              else
                {
                  subLine=0;
                  switchState(rxSetupLine());
                }
            }
          pixelCounter=0;
          subLine++;
        }
      sample=demod[i];
      confSample=confDemodPtr?confDemodPtr[i]:255;
      debugStatePtr[i]=debugState;

      switch(state)
        {
        case MBPIXELS:
          if(getPixels())
            {
              switchState(MBSETUPLINE);
            }
          break;
        case MBEOIMAGE:
          return  MBENDOFIMAGE;
          break;
        case MBRXWAIT:
          if(sampleCounter>=marker)
            {
              switchState(MBSETUPLINE);
            }
          break;
        case MBSYNC:
          syncNoise(syncPosition,noiseDemodPtr?noiseDemodPtr[i]:sample);
          if(sampleCounter>=syncPosition)
            {
              //    addToLog(QString("modebase:mbsync =%1").arg(sampleCounter+rxSampleCounter),LOGMODES);
              syncNoiseEnd();
              switchState(MBSETUPLINE);
            }
          break;
        case MB1500:
          {
            // check ODD/EVEN Line for Robot 12/36
            if(sampleCounter>=marker)
              {
                logFilePtr->addToAux(QString("m15avg\t%1\t%2\t%3").arg(avgFreqGap).arg(avgFreqGapCounter-AVGFRQOFFSET).arg(avgFreqGap/(avgFreqGapCounter-AVGFRQOFFSET)));
                avgFreqGap/=(avgFreqGapCounter-AVGFRQOFFSET);
                addToLog(QString("GapCounter1 %1 at %2").arg(avgFreqGap).arg(sampleCounter),LOGMODES);
                separatorFreq[0]=avgFreqGap;
                separatorFreq[1]=0; // the second one of this line pair is not measured yet
                switchState(MBSETUPLINE);
              }
            else
              {
                if(avgFreqGapCounter>=AVGFRQOFFSET) avgFreqGap+=demod[i];
                avgFreqGapCounter++;
                logFilePtr->addToAux(QString("m15\t%1\t%2\t%3").arg(demod[i]).arg(avgFreqGapCounter).arg(avgFreqGap));
              }
          }
          break;
        case MB2300:
          {
            // check ODD/EVEN Line for Robot 12/36
            if(sampleCounter>=marker)
              {
                logFilePtr->addToAux(QString("m23avg\t%1\t%2\t%3").arg(avgFreqGap).arg(avgFreqGapCounter-AVGFRQOFFSET).arg(avgFreqGap/(avgFreqGapCounter-AVGFRQOFFSET)));
                avgFreqGap/=(avgFreqGapCounter-AVGFRQOFFSET);
                addToLog(QString("GapCounter2 %1 at %2").arg(avgFreqGap).arg(sampleCounter),LOGMODES);
                separatorFreq[1]=avgFreqGap;
                switchState(MBSETUPLINE);
              }
            else
              {
                if(avgFreqGapCounter>=AVGFRQOFFSET) avgFreqGap+=demod[i];
                avgFreqGapCounter++;
                logFilePtr->addToAux(QString("m23\t%1\t%2\t%3").arg(demod[i]).arg(avgFreqGapCounter).arg(avgFreqGap));
              }
          }
          break;
        default:
          addToLog(QString("unknown state in modeBase: %1 receive").arg((int)state),LOGMODES);
          break;
        }
      sampleCounter++;
    }
  return MBRUNNING;
}

/**
  \brief transfer pixels to pixelArrayPtr

  This function checks the sampleCounter and stores the pixel in the pixelArray
  \return true if end of line (all pixels stored)
*/

bool modeBase::getPixels()
{
  int color;
  double dev=activeSSTVParam->deviation*2;
  double fc=activeSSTVParam->subcarrier;
  avgSample+=sample;
  avgSampleCounter++;
  if(sampleCounter>=pixelPositionTable[pixelCounter]+(activeSSTVParam->pixelDuration/2))
    {
      //      addToLog(QString("modebase:getPixels[0] =%1").arg(sampleCounter+rxSampleCounter),LOGMODES);
      //      color=128+lround(((double)avgSample/(double)avgSampleCounter-fc)*255./dev);
      color=128+lround(((double)sample-fc)*255./dev);
      if(color<0) color=0;
      if (color>255) color=255;
      pixelArrayPtr[pixelCounter]=(unsigned char)color;
      storeConfidence(pixelCounter);
      pixelCounter++;
      avgSample=0;
      avgSampleCounter=0;
      if(pixelCounter>=activeSSTVParam->numberOfPixels) return true;
    }
  return false; // indicate, it's not the end of the line
}	

/**
  \brief transfer data to rxImage (mode depended)

  This function is the default behaviour. it calls combineColors(). This function must be reimplemented in the derived classes for all other colour modes.
*/

void modeBase::showLine()
{
  combineColors();
}
/**
  \brief transfer data to rxImage in RGB mode

  Combine  R, G and B arrays (like in Martin mode) into the rxImage and advances the displayCounter
*/

/**
  \brief the scan line the next received row is written to

  A mode counts its rows itself, and a noisy or hostile transmission can make it count more than the picture has: the row is only
  handed out when it is inside the picture and as wide as the mode says (a write past the image is memory corruption, #221).
  The caller still counts the row, so the end of the picture is found as before.
*/

QRgb *modeBase::rxRow()
{
  QImage *im=rxWidgetPtr->getImageViewerPtr()->getDisplayedImage();
  if(im==NULL || im->isNull()) return NULL;
  if(displayLineCounter>=activeSSTVParam->numberOfDisplayLines) return NULL;
  if((int)displayLineCounter>=im->height() || (int)activeSSTVParam->numberOfPixels>im->width()) return NULL;
  writeConfidenceRow(displayLineCounter);
  return rxWidgetPtr->getImageViewerPtr()->getScanLineAddress(displayLineCounter);
}

/// the confidence of the sample of pixel px of the color array being filled (pixelArrayPtr)
void modeBase::storeConfidence(unsigned int px)
{
  int k=pixelArrayPtr==greenArrayPtr?0:pixelArrayPtr==blueArrayPtr?1:pixelArrayPtr==redArrayPtr?2:pixelArrayPtr==yArrayPtr?3:-1;
  if(k<0 || px>=confArr[k].size()) return;
  confArr[k][px]=(unsigned char)(confSample>255?255:confSample);
  if(px+1>confCount[k]) confCount[k]=px+1;
}

/**
  \brief the confidence row of the picture row about to be written: per pixel the lowest confidence of the color arrays that have been filled
  (an array that holds fewer pixels than the row, the chroma of Robot and PD, is spread over the row)
*/
void modeBase::writeConfidenceRow(unsigned int line)
{
  uchar *row=rxWidgetPtr->getImageViewerPtr()->confidenceRow(line);
  if(!row) return;
  const unsigned int w=activeSSTVParam->numberOfPixels;
  for(unsigned int x=0;x<w;x++)
    {
      unsigned int v=255;
      bool any=false;
      for(int k=0;k<4;k++)
        {
          if(confCount[k]==0) continue;
          const unsigned int c=confArr[k][(unsigned long)x*confCount[k]/w];
          if(c<v) v=c;
          any=true;
        }
      row[x]=any?(uchar)v:0;
    }
}

void modeBase::combineColors()
{
  unsigned int i;
  QRgb *pixelArray=rxRow();
  if(pixelArray==NULL)
    {
      displayLineCounter++;
      return;
    }
  for(i=0;i<activeSSTVParam->numberOfPixels;i++)
    {
      pixelArray[i]=qRgb(redArrayPtr[i],greenArrayPtr[i],blueArrayPtr[i]);
      //      pixelArray[i]=qRgb(greenArrayPtr[i],greenArrayPtr[i],greenArrayPtr[i]);

      //        pixelArray[i]=qRgb(255,0,0);
    }
  displayLineCounter++;
}



/**
  \brief transfer data to rxImage in grayscale

  Black and White image transfer. greenArray contains the luminance info.
*/


/**
  \brief the Robot modes (Robot 24, 36, 72 and the B/W modes 8 and 12) use the levels of MMSSTV and the other programs (issue #207)

  Y is sent in studio swing (black is level 16, white 235), R-Y and B-Y are centered on 128 (see robotYRyBy() and robotLevel()). The
  other modes, which share the code with them, keep the full range levels.
*/

bool modeBase::robotLevels() const
{
  return mode==R24 || mode==R36 || mode==R72 || mode==BW8 || mode==BW12;
}

/**
  \brief Y, R-Y and B-Y of a pixel the way MMSSTV sends them (GetRY of the MMSSTV sources): Y 16 to 235, the chroma 16 to 240
*/

void modeBase::robotYRyBy(QRgb c,int &y,int &ry,int &by)
{
  double r=qRed(c),g=qGreen(c),b=qBlue(c);
  y=(int)(16.0+0.256773*r+0.504097*g+0.097900*b);
  ry=(int)(128.0+0.439187*r-0.367766*g-0.071421*b);
  by=(int)(128.0-0.148213*r-0.290974*g+0.439187*b);
  y=qBound(0,y,255);
  ry=qBound(0,ry,255);
  by=qBound(0,by,255);
}

void modeBase::grayConversion()
{
  unsigned int i;
  QRgb *pixelArray=rxRow();
  if(pixelArray==NULL)
    {
      displayLineCounter++;
      return;
    }
  bool robot=robotLevels();
  for(i=0;i<activeSSTVParam->numberOfPixels;i++)
    {
      int v=greenArrayPtr[i];
      if(robot) v=qBound(0,(int)(1.164457*(v-16)),255);   // studio swing: 16 is black, 235 is white
      pixelArray[i]=qRgb(v,v,v);
    }
  displayLineCounter++;
}

/**
  \brief transfer data to rxImage in YUV mode

  Combine  Y, U  and V arrays (like in PD modes) into the rxImage and advances the displayCounter
*/

void modeBase::yuvConversion(unsigned char *array)
{
  yuvConversion(array,redArrayPtr,blueArrayPtr);
}

/**
  \brief the same with the chroma given, for a row whose chroma is not in redArray and blueArray
*/

void modeBase::yuvConversion(const unsigned char *array,const unsigned char *redArray,const unsigned char *blueArray)
{
  unsigned int i;
  int r,g,b;
  QRgb *pixelArray=rxRow();
  if(pixelArray==NULL)
    {
      displayLineCounter++;
      return;
    }
  bool robot=robotLevels();
  for (i=0;i<activeSSTVParam->numberOfPixels;i++)
    {
      if(robot) // YCtoRGB of the MMSSTV sources
        {
          double y=1.164457*(array[i]-16),ry=redArray[i]-128,by=blueArray[i]-128;
          r=(int)(y+1.596128*ry);
          g=(int)(y-0.813022*ry-0.391786*by);
          b=(int)(y+2.017364*by);
        }
      else
        {
          r=(100*array[i]+140*redArray[i]-17850)/100;
          b=(100*array[i]+178*blueArray[i]-22695)/100;
          g=(100*array[i]- 71*redArray[i]-33*blueArray[i]+13260)/100;
        }
//      r=b=g=array[i]; //test
      r=(r>255 ? 255 : r); r=(r<0 ? 0 : r);
      b=(b>255 ? 255 : b); b=(b<0 ? 0 : b);
      g=(g>255 ? 255 : g); g=(g<0 ? 0 : g);
      pixelArray[i]=qRgb(r,g,b);
    }
  displayLineCounter++;
}

modeBase::eModeBase modeBase::transmitImage(imageViewer *iv)
{
  txImPtr=iv;
  APPLOG("qsstv-tx","transmitImage: valid image %d, %d data lines",int(iv->hasValidImage()),int(activeSSTVParam->numberOfDataLines));
  if(!iv->hasValidImage()) return MBENDOFIMAGE;
  addToLog(QString("Starting Transmit Image"),LOGMODES);
  displayLineCounter=0;
  lineCounter=0;
  sampleCounter=0;
  if(txLeadingSync(mode))
    {
      // the sync pulse of the first line comes right after the stop bit of the VIS code; the pixel positions count from the start of
      // the picture (where the porch is: sendPixelBuffer sends it), so these samples are not counted
      synthesPtr->sendSamples((unsigned int)rint(syncDuration),syncFreq);
    }
  getLine();
  state=MBSETUPLINE;
  start=0;
  subLine=0;
  abortRun=false;
  while(!abortRun)
    {
      isRunning=true;
      if(state==MBSETUPLINE)
        {
          switchState(txSetupLine());
          subLine++;
          pixelCounter=0;
        }
      switch (state)
        {
        case MBPIXELS:
          {
            addToLog(QString("MBPIXELS: samplcntr=%1").arg(sampleCounter),LOGMODES);
            sendPixelBuffer();
            switchState(MBSETUPLINE); // check for end of subline
          }
          break;
        case MBTXGAP:
          {
            //       addToLog(QString("MBTXGAP: samplcntr=%1").arg(sampleCounter),LOGMODES);
            synthesPtr->sendSamples(txDur,txFreq); //expressed in samples;
            sampleCounter+=txDur;

            switchState(MBSETUPLINE);
          }
          break;
        case MBENDOFLINE:
          {
            //     addToLog(QString("MBENDOFLINE samplcntr=%1 line: %2").arg(sampleCounter).arg(lineCounter),LOGMODES);
            if(++lineCounter>=activeSSTVParam->numberOfDataLines) state=MBEOIMAGE;
            else
              {
                getLine();
                switchState(MBSETUPLINE);
                subLine=0;
              }

          }
          break;
        default:
          //   addToLog(QString("default: samplcntr=%1").arg(sampleCounter),LOGMODES);
          sampleCounter=0;
          APPLOG("qsstv-tx","transmitImage: end of image after %d lines",int(lineCounter));
          return MBENDOFIMAGE;
        }
    }
  isRunning=false;
  abortRun=false;
  addToLog("abortrun detected",LOGMODES);
  APPLOG("qsstv-tx","transmitImage: aborted at line %d",int(lineCounter));
  return MBABORTED;
}

/**
  \brief abort tx

  Only used for aborting a transmission
*/

void  modeBase::abort()
{
  abortRun=true;
  addToLog("modebase: abort received",LOGMODES);
}

/**
  \brief send pixels in the pixelArray

  This function sends one subLine of colour information contained in the pixelArray.

*/

void modeBase::sendPixelBuffer()
{
  double f;
  // addToLog (QString(" sendPixelBuffer: pixelBuffer: %1").arg(QString::number((ulong)pixelArrayPtr,16)),LOGMODES);
  if(lineCounter==0 && pixelCounter==0 && sampleCounter==0 && transmit && txLeadingSync(mode))
    {
      // the porch between the sync pulse and the first pixel of the picture (it used to be sent as the colour of that pixel)
      unsigned int end=(unsigned int)round(pixelPositionTable[0]-visibleLineLength/(double)activeSSTVParam->numberOfPixels);
      while(sampleCounter<end)
        {
          synthesPtr->sendSample(lowerFreq);
          sampleCounter++;
        }
    }
  do
    {
      f=lowerFreq+((double)pixelArrayPtr[pixelCounter]*(2300-lowerFreq)/255.);

      while(sampleCounter<pixelPositionTable[pixelCounter])
        {
          if(f>2300) f=2300;
          if (f<lowerFreq) f=lowerFreq;
          synthesPtr->sendSample(f);
          sampleCounter++;
        }
      pixelCounter++;
    }
  while(pixelCounter<segmentPixels);
  //  addToLog(QString("modebase: lpw=%1").arg(sampleCounter),LOGMODES);
}

/**
  \brief get YUV information

  Get the YUV information from the image and setup the colour arrays. The displayCounter is incremented by 1 or 2, depending on the mode (e.g. 1 if Robot24 and 2 if Robot36).

*/

void modeBase::getLineY(bool evenodd)
{
  // we will process 2 lines at a time
  //	QColor c;
  int tO,tE;
  int r,yo,ye,b;
  if ((displayLineCounter&1) && (evenodd)) return; // only even lines accepted
  //  txImPtr->createImage(QSize(activeSSTVParam->numberOfPixels,activeSSTVParam->numberOfDisplayLines),QColor(128,128,128),imageStretch);
  unsigned int *pixelArrayE=txImPtr->getScanLineAddress(displayLineCounter);
  if (robotLevels()) // levels of MMSSTV (issue #207); a pair of lines shares the average chroma of its two rows
    {
      unsigned int *pixelArrayO=evenodd ? txImPtr->getScanLineAddress(displayLineCounter+1) : 0;
      for (unsigned int i=0;i<activeSSTVParam->numberOfPixels;i++)
        {
          int yE,ryE,byE,yO,ryO,byO;
          robotYRyBy(pixelArrayE[i],yE,ryE,byE);
          yArrayPtr[i]=yE;
          if(evenodd)
            {
              robotYRyBy(pixelArrayO[i],yO,ryO,byO);
              greenArrayPtr[i]=yO;
              redArrayPtr[i]=(ryE+ryO)/2;
              blueArrayPtr[i]=(byE+byO)/2;
            }
          else
            {
              redArrayPtr[i]=ryE;
              blueArrayPtr[i]=byE;
            }
        }
      if(evenodd) displayLineCounter++;
    }
  else if (evenodd)
    {
      unsigned int *pixelArrayO=txImPtr->getScanLineAddress(displayLineCounter+1);
      for (unsigned int i=0;i<activeSSTVParam->numberOfPixels;i++)
        {
          tE=pixelArrayE[i];
          ye=(59*qGreen(tE)+30*qRed(tE)+11*qBlue(tE))/100;
          tO=pixelArrayO[i];
          yo=(59*qGreen(tO)+30*qRed(tO)+11*qBlue(tO))/100;
          r=(qRed(tO)+qRed(tE))/2;
          b=(qBlue(tO)+qBlue(tE))/2;
          r=(10*r-5*(yo+ye)+7*255)/14;
          b=(100*b-50*(yo+ye)+89*255)/178;
          redArrayPtr[i]=(r>255 ? 255 : r<0 ? 0 : r);
          blueArrayPtr[i]=(b>255 ? 255 : b<0 ? 0 : b);
          yArrayPtr[i]=(ye>255 ? 255 : ye<0 ? 0 : ye);
          greenArrayPtr[i]=(yo>255 ? 255 : yo<0 ? 0 : yo);
        }
      displayLineCounter++;
    }
  else
    {
      //			addToLog(QString("getline=%1").arg(lineCounter),LOGMODES);
      for (unsigned int i=0;i<activeSSTVParam->numberOfPixels;i++)
        {
          tE=pixelArrayE[i];
          ye=(59*qGreen(tE)+30*qRed(tE)+11*qBlue(tE))/100;
          r=qRed(tE);
          b=qBlue(tE);
          r=(10*r-10*(ye)+7*255)/14;
          b=(100*b-100*(ye)+89*255)/178;
          redArrayPtr[i]=(r>255 ? 255 : r<0 ? 0 : r);
          blueArrayPtr[i]=(b>255 ? 255 : b<0 ? 0 : b);
          yArrayPtr[i]=(ye>255 ? 255 : ye<0 ? 0 : ye);
        }
    }
  displayLineCounter++;
}

/**
  \brief get luminance (B&W) information

  Get the luminance information from the image and setup the colour array. The displayCounter is incremented

*/

void modeBase::getLineBW()
{

  unsigned int t;
  if(mode==FAX480 && lineCounter<FAX480PHASINGLINES)
    {
      // the phasing lines that come before the picture: white
      for (unsigned int i=0;i<activeSSTVParam->numberOfPixels;i++) greenArrayPtr[i]=255;
      return;
    }
  //  txImPtr->createImage(QSize(activeSSTVParam->numberOfPixels,activeSSTVParam->numberOfDisplayLines),QColor(128,128,128),imageStretch);
  unsigned int *pixelArray=txImPtr->getScanLineAddress(displayLineCounter);
  for (unsigned int i=0;i<activeSSTVParam->numberOfPixels;i++)
    {
      t=pixelArray[i];
      if(robotLevels()) // Robot B/W 8 and 12: Y of MMSSTV, black is level 16 (issue #207)
        {
          int y,ry,by;
          robotYRyBy(t,y,ry,by);
          greenArrayPtr[i]=y;
        }
      else greenArrayPtr[i]=qGray(t);
    }
  displayLineCounter++;
}


/**
  \brief get RGB information

  Get the RGB information from the image and setup the colour arrays. The displayCounter is incremented

*/

void modeBase::getLine()
{
  unsigned int t;

  //  txImPtr->createImage(QSize(activeSSTVParam->numberOfPixels,activeSSTVParam->numberOfDisplayLines),QColor(128,128,128));
  //  addToLog (QString(" Bufferpointers: green: %1 red %2, blue %3")
  //      .arg(QString::number((ulong)greenArrayPtr,16))
  //      .arg(QString::number((ulong)redArrayPtr,16))
  //      .arg(QString::number((ulong)blueArrayPtr,16)),LOGMODES);
  unsigned int *pixelArray=txImPtr->getScanLineAddress(displayLineCounter);


  for (unsigned int i=0;i<activeSSTVParam->numberOfPixels;i++)
    {
      t=pixelArray[i];
      greenArrayPtr[i]=qGreen(t);
      redArrayPtr[i]=qRed(t);
      blueArrayPtr[i]=qBlue(t);
      //            greenArrayPtr[i]=255;
      //            redArrayPtr[i]=0;
      //            blueArrayPtr[i]=0;
    }
  displayLineCounter++;
}

void modeBase::switchState(embState  newState)
{
//  addToLog(QString("%1 to %2").arg(stateStr[state]).arg(stateStr[newState]),LOGMODES);
  state=newState;
}
