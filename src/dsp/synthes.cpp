/***************************************************************************
 *   Copyright (C) 2004 by Johan Maes - ON4QZ                              *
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
#include "synthes.h"
#include "appglobal.h"
#include "soundbase.h"
#include "soundconfig.h"

#include "supportfunctions.h"
#include <unistd.h>

/*
  To generate the frequency, we have to calculate the instant phase jump of the signal
  by dividing the frequency by the SR.
  We multiply this by the number of entries in the sine lookup table.
//  This value is added to the old index  of the sine table.
*/

// Peak amplitude of the classic engine's TX tones (TXSINEPEAK, waterfalltext.h). Upstream QSSTV used 8000 (-12 dBFS);
// 24578 (-2.5 dBFS) matches MMSSTV's output level, so QSSTV-Experimental and MMSSTV
// transmit at the same level and the OS playback volume has enough range.

synthesizer *synthesPtr;

synthesizer::synthesizer(double txSmpClock)
{
	// generate the table
	int i;
	txSamplingClock=txSmpClock;
  addToLog(QString("synthes: tx sampling clock=%1").arg(txSamplingClock),LOGSOUND);
  for (i=0;i<SINTABLEN;i++)
    {
      sineTable[i]=(sin(((double)i*M_PI*2.)/SINTABLEN)*TXSINEPEAK);
    }

//  waterfallPtr= new waterfallText;
  for(i=0;i<TONEBUFLEN;i++)
  {
    toneBuffer[i]=sin((i*2*M_PI)*1200./BASESAMPLERATE)*8000.;
  }
  oldAngle=0.;
  adjust=0.;
  pttToneCounter=0;
}

synthesizer::~synthesizer()
{
}

void synthesizer::sendTone(double duration,double lowerFrequency,double upperFrequency,bool concat)
{
//  fillBuffer();
  if(upperFrequency!=0)
  {
    sendSweep(duration,lowerFrequency,upperFrequency);
    return;
  }
  if(!concat) adjust=0.;
// convert duration to number of samples
  unsigned int ns=(unsigned int)((duration+adjust)*txSamplingClock+0.5);
  adjust+=duration-((double)ns)/txSamplingClock;
  // send in 1 s chunks so a user stop (abortTone) ends a long test tone promptly
  while(ns>0)
    {
      unsigned int chunk=(ns>(unsigned int)txSamplingClock)?(unsigned int)txSamplingClock:ns;
      sendSamples(chunk,lowerFrequency);
      ns-=chunk;
      if(abortTone) break;
    }
}

void synthesizer::sendWFText()
{
  DSPFLOAT *dataPtr;
  int len;
  int i;
  len=waterfallPtr->getLength();
  while ((dataPtr=waterfallPtr->nextLine())!=NULL)
    {
      addToLog(QString("sending id len=%1").arg(len),LOGSYNTHES);
      for (i=0;i<len;i++)
        {
          write((double)dataPtr[i]);
        }
//       arrayDump(QString("wf"),dataPtr,32,true);
    }
  addToLog("end of id",LOGSYNTHES);
}

void synthesizer::sendSamples(unsigned int numSamples,double frequency)
{
	unsigned int i;
	for(i=0;i<numSamples;i++)
		{
			sendSample(frequency);
		}
}

void synthesizer::sendSweep(unsigned int duration,double lowerFrequency, double upperFrequency)
{
	unsigned int i;
	unsigned int numSamples=duration*txSamplingClock;
	double deltaFreq=(upperFrequency-lowerFrequency)/numSamples;
	for(i=0;i<numSamples;i++)
	{
		sendSample(lowerFrequency+deltaFreq*i);
	}
}

void synthesizer::sendSilence(double duration)
{
	unsigned int i;
	// convert duration to number of samples
	unsigned int ns=(uint)(duration*txSamplingClock+0.5);
	for(i=0;i<ns;i++)
		{
      write(0);
		}
}

void synthesizer::sendSample(double freq)
{
	sample=nextSample(freq);
	write(sample);
}


SOUNDFRAME synthesizer::filter(double sample)
{
 quint32 tst;
 quint32 ptt;
 // through qint32: the sample swings below zero, and a negative double converted straight to an unsigned type is 0 on ARM
 // (x86 happens to wrap it), which sent only the upper half of every wave
 tst=(quint32)(qint32) round(sample);
// if(outputStereo)
//   {
//      tst+=tst<<16;
//   }
 if(duplicateChannel)
   {
     tst=(tst&0xFFFF)|(tst<<16);
   }
 else
   {
     if(pttToneOtherChannel)
       {
         ptt=((quint32)(qint32)toneBuffer[(pttToneCounter++)%TONEBUFLEN])<< 16;   // through qint32, as above
         tst+=ptt;
       }
     if(swapChannel)
       {
         tst=((tst>>16) & 0xFFFF)+(tst<<16);
       }
   }
 return tst;
}

void synthesizer::write(double sample)
{
  quint32 smp=filter(sample);
  bool queued;
  while((!(queued=soundIOPtr->txBuffer.put(smp))) && (soundIOPtr->isPlaying()) && !abortTone)
    {
      usleep(2000);
    }
  if(!queued && !abortTone) soundIOPtr->txFramesDropped++;   // playback had already ended: this sample is never heard (#229)
}



// buffer must already contain correct stereo information
void synthesizer::writeBuffer(quint32 *buffer, int len)
{
  int i;
   if(duplicateChannel)
     {
       for(i=0;i<len;i++) buffer[i]=(buffer[i]&0xFFFF)|(buffer[i]<<16);
     }
   else if(swapChannel)
     {
       for(i=0;i<len;i++)
        {
           buffer[i]=((buffer[i]>>16) & 0xFFFF)+(buffer[i]<<16);

        }
     }
  // txBuffer::put(ptr,len) is all-or-nothing, so a block bigger than the
  // ring (2^16 frames) could never be accepted and this loop would spin
  // forever (TX thread hung, no audio, app unable to exit). Feed it in
  // chunks that always fit.
  const int chunk=4096;
  int pos=0;
  if(len>chunk) addToLog(QString("writeBuffer: splitting %1 frames into %2-frame chunks").arg(len).arg(chunk),LOGSYNTHES);
  while(pos<len)
    {
      int n=((len-pos)>chunk)?chunk:(len-pos);
      int waits=0;
      bool queued;
      while((!(queued=soundIOPtr->txBuffer.put(buffer+pos,n))) && (soundIOPtr->isPlaying()))
        {
          usleep(2000);
          if(++waits==2500) addToLog(QString("writeBuffer: blocked 5s, %1 frames pending, buffer count %2").arg(len-pos).arg(soundIOPtr->txBuffer.count()),LOGSYNTHES);
        }
      if(!queued)
        {
          // playback has ended (the device failed, the buffer ran dry, or the user pressed Stop): these frames are never heard (#229)
          if(soundIOPtr->txFramesDropped.fetch_add(n)==0) addToLog("writeBuffer: playback is no longer running, the audio is dropped",LOGSYNTHES);
        }
      pos+=n;
    }
}




void synthesizer::setFilter(efilterType txFilterType)
{

//  filterLength=TXNUMTAPS;
  switch (txFilterType)
    {
      default:
      break;
    }
}










































































