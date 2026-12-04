#include "filter.h"
#include "nco.h"
#include <QDebug>
#include "arraydumper.h"

filter::filter(efilterType fType, uint dataLenght)
{
  filterType=fType;
  resetPointers();
  dataLen=dataLenght;
  coefZPtrNewed=false;
}


filter::~filter()
{
  deleteBuffers();
}


void filter::init()
{
  deleteBuffers();
  nZeroes=0;
  nPoles=0;
  gain=1;
//  avgVolume=0;
  volumeAttackIntegrator=1;
  volumeDecayIntegrator=1;
  prevTemp=0;
  angleToFc=SAMPLERATE/(2*M_PI);
  frCenter=0;
  fltrIndex=0;
  coefIndex=0;
  resIprev=0;
  resQprev=0;
  prevTempAvg=0;
  for(int j=0;j<16;j++) prodRe[j]=prodIm[j]=0;
}

void filter::resetPointers()
{
  coefZPtr=NULL;
  coefPPtr=NULL;
  sampleBufferIPtr=NULL;
  sampleBufferQPtr=NULL;
  sampleBufferYIPtr=NULL;
  filteredPtr=NULL;
  volumePtr=NULL;
  demodPtr=NULL;
}

void filter::deleteBuffers()
{
  if(coefZPtr!=NULL && coefZPtrNewed)
      {
//          qDebug() <<"delete coefZptr" << this << coefZPtr;
          delete [] coefZPtr;
          coefZPtr=NULL;
          coefZPtrNewed=false;
      }
  if(sampleBufferIPtr!=NULL)  delete [] sampleBufferIPtr;
  if(sampleBufferQPtr!=NULL)  delete [] sampleBufferQPtr;
  if(sampleBufferYIPtr!=NULL) delete [] sampleBufferYIPtr;
  if(filteredPtr!=NULL)       delete [] filteredPtr;
  if(volumePtr!=NULL)         delete [] volumePtr;
  if(demodPtr!=NULL)          delete [] demodPtr;
  resetPointers();
}




void filter::allocate()
{
  uint i;
  bufSize=nZeroes*sizeof(FILTERPARAMTYPE);
  // twice as long: processFIRDemod keeps a second copy of the ring behind the first, so that its taps are read without a wrap-around test
  sampleBufferIPtr=new FILTERPARAMTYPE[2*(nZeroes+1)];
  sampleBufferQPtr=new FILTERPARAMTYPE[2*(nZeroes+1)];

  for(i=0;i<2*(nZeroes+1);i++)
    {
      sampleBufferIPtr[i]=0;
      sampleBufferQPtr[i]=0;
    }

  if(nPoles>0)
    {
      sampleBufferYIPtr=new FILTERPARAMTYPE[nPoles+1];
      for(i=0;i<=nPoles;i++)  sampleBufferYIPtr[i] =0;
    }
  volumePtr=new FILTERPARAMTYPE[dataLen];
  demodPtr=new quint16[dataLen];
  filteredPtr=new FILTERPARAMTYPE[dataLen];
  for(i=0;i<dataLen;i++)
    {
      volumePtr[i]=0;
      demodPtr[i]=0;
      filteredPtr[i]=0;
    }
  if(frCenter>0)
    {
      nco.init(frCenter/SAMPLERATE);
    }
  fltrIndex=nZeroes;
  coefIndex = nZeroes+1;
}


void filter::processFIR(FILTERPARAMTYPE *dataPtr, double *dataOutputPtr)
{
   FILTERPARAMTYPE resI;
  const FILTERPARAMTYPE *cf1;
  unsigned int i,k;
  int fi;
  for (k=0;k<dataLen;k++)
    {
      sampleBufferIPtr[fltrIndex]=dataPtr[k];
      fi=fltrIndex--;
      if(fltrIndex<0)
        fltrIndex=nZeroes;
      resI=0;
      cf1 = coefZPtr;
      for(i=0;i<=nZeroes;i++,cf1++)
        {
          if ((fi+i) >nZeroes)
            {
              fi -=(nZeroes+1);
            }

          resI+=sampleBufferIPtr[fi+i]*(*cf1);
        }

      dataOutputPtr[k]=resI/gain;
    }

}

void filter::processFIRInt(FILTERPARAMTYPE *dataPtr, quint16 *dataOutputPtr)
{

  FILTERPARAMTYPE resI=0;
  const FILTERPARAMTYPE *cf1;
  unsigned int i,k;
  int fi;
  for (k=0;k<dataLen;k++)
    {
      sampleBufferIPtr[fltrIndex]=dataPtr[k];
      fi=fltrIndex--;
      if(fltrIndex<0)
        fltrIndex=nZeroes;
      resI=0;
      cf1 = coefZPtr;
      for(i=0;i<=nZeroes;i++,cf1++)
        {
          if ((fi+i) >nZeroes)
            {
              fi -=(nZeroes+1);
            }

          resI+=sampleBufferIPtr[fi+i]*(*cf1);
        }
      dataOutputPtr[k]=(quint16)rint(resI/gain);
    }
}


void filter::processFIRDemod(FILTERPARAMTYPE *dataPtr,FILTERPARAMTYPE *dataOutputPtr)
{
  FILTERPARAMTYPE resI,resQ;
  const FILTERPARAMTYPE *cf1;
  FILTERPARAMTYPE discRe,discIm;
  FILTERPARAMTYPE  temp;
  unsigned int i,k;
  const unsigned int ring=nZeroes+1;
  int fi;
  const bool avg=avgWindow>1 && avgOutputPtr;
  if(avg && stepRe.size()<dataLen) {stepRe.resize(dataLen); stepIm.resize(dataLen);}
  for (k=0;k<dataLen;k++)
    {
      nco.multiply(sampleBufferIPtr[fltrIndex],sampleBufferQPtr[fltrIndex],dataPtr[k]);
      // the second copy: the taps below read ring (the number of taps) samples from fi on, which is a window of the doubled ring
      sampleBufferIPtr[fltrIndex+ring]=sampleBufferIPtr[fltrIndex];
      sampleBufferQPtr[fltrIndex+ring]=sampleBufferQPtr[fltrIndex];
      fi=fltrIndex--;
      if(fltrIndex<0)
        fltrIndex=nZeroes;
      resI=0;
      resQ=0;
      cf1 = coefZPtr;
      const FILTERPARAMTYPE *bi=sampleBufferIPtr+fi;
      const FILTERPARAMTYPE *bq=sampleBufferQPtr+fi;
      for(i=0;i<ring;i++)
        {
          resI+=bi[i]*cf1[i];
          resQ+=bq[i]*cf1[i];
        }
      resI/=gain;
      resQ/=gain;
      if(powOutputPtr) powOutputPtr[k]=resI*resI+resQ*resQ;
      discRe=resI*resIprev+resQ*resQprev;
      discIm=-resQ*resIprev+resQprev*resI;
      resIprev=resI;
      resQprev=resQ;
      if(avg) {stepRe[k]=discRe; stepIm[k]=discIm;}
      if(discRe==0) discRe=0.0001;
      temp=frCenter-atan2(discIm,discRe)*angleToFc;
      if(temp<500) temp=prevTemp;
      if(temp>2600) temp=prevTemp;
      prevTemp=temp;
      dataOutputPtr[k]=temp;
//      double vol=sqrt(resI*resI+resQ*resQ);


//      if (vol>avgVolume) avgVolume=avgVolume*(1-volumeAttackIntegrator)+(volumeAttackIntegrator)*vol;
//      else if (vol<avgVolume) avgVolume=avgVolume*(1-volumeDecayIntegrator)+(volumeDecayIntegrator)*vol;
//      volumePtr[k]=avgVolume;
    }
  if(avg)
    {
      // the averaged output: the frequency of sample k from the sum of the phase-step products of the avgWindow samples centred on k (no delay;
      // the last avgWindow/2 of a stripe have no samples after them yet and use what there is). A strong sample counts more, and a phase slip
      // (a click: the strength collapses) adds a small vector instead of a large angle. On noisy pictures +1 to +1.3 dB of PSNR with 7 samples.
      const int h=avgWindow/2,n=(int)dataLen;
      for(int kk=0;kk<n;kk++)
        {
          double re=0,im=0;
          for(int j=kk-h;j<=kk+h && j<n;j++)
            {
              if(j<0) {re+=prodRe[h+j]; im+=prodIm[h+j];}
              else {re+=stepRe[j]; im+=stepIm[j];}
            }
          if(re==0) re=0.0001;
          FILTERPARAMTYPE t=frCenter-atan2(im,re)*angleToFc;
          if(t<500 || t>2600) t=prevTempAvg;
          prevTempAvg=t;
          avgOutputPtr[kk]=t;
        }
      for(int j=0;j<h;j++) {prodRe[j]=stepRe[n-h+j]; prodIm[j]=stepIm[n-h+j];}
    }
//  arrayDump("Volume",volumePtr,RXSTRIPE,true,false);
}






void filter::processIIRRectified(double *dataPtr)
{
  unsigned int i,j;
  double resx;
//  arrayDump("Inp",dataPtr,dataLen,true,true);
  for (i=0;i<dataLen;i++)
    {
      resx=0;
      memmove(sampleBufferIPtr,sampleBufferIPtr+1,bufSize);
      memmove(sampleBufferYIPtr,sampleBufferYIPtr+1,nPoles*sizeof(FILTERPARAMTYPE));
      sampleBufferIPtr[nZeroes]=dataPtr[i]/gain;
      if(!(nZeroes&1))
        {
          resx=sampleBufferIPtr[nZeroes/2]*coefZPtr[nZeroes/2];
        }
      for (j=0;j<((nZeroes+1)/2);j++)
        {
          resx+=(sampleBufferIPtr[j]+sampleBufferIPtr[nZeroes-j])*coefZPtr[j];
        }
      for (j=0;j<nPoles;j++)
        {
          resx+=sampleBufferYIPtr[j]*coefPPtr[j];
        }
      sampleBufferYIPtr[nPoles]=resx;
      filteredPtr[i]=abs(resx);
    }
//   arrayDump("SYNCFIL",filteredPtr,dataLen,true,true);
}

void filter::processIQ(FILTERPARAMTYPE *dataPtr, float *dataOutputPtr)
{
  FILTERPARAMTYPE resQ=0;
  const FILTERPARAMTYPE *cf1;
  FILTERPARAMTYPE *fp1;
  uint i,k;
  for (k=0;k<dataLen;k++)
    {
      resQ=0;
      cf1 = coefZPtr;
      fp1 = sampleBufferIPtr;
      memmove(sampleBufferIPtr+1, sampleBufferIPtr,bufSize); // newest at index 0
      sampleBufferIPtr[0]=dataPtr[k];
      for(i=0;i<=nZeroes;i++,fp1++,cf1++)
        {
          resQ+=(*fp1)*(*cf1);
        }
      dataOutputPtr[2*k+1]=sampleBufferIPtr[(nZeroes+1)/2]; // just delay
      dataOutputPtr[2*k]=resQ/gain;
    }
}


void filter::setupMatchedFilter(FILTERPARAMTYPE freq, uint numTaps)
{
  uint i;
  init();
  nZeroes=numTaps-1;
  if(coefZPtr!=NULL && coefZPtrNewed)
      {
          delete [] coefZPtr;
      }
  coefZPtr=new FILTERPARAMTYPE[nZeroes+1];
  coefZPtrNewed=true;
//  qDebug() <<"new coefZptr" << this << coefZPtr;

  for(i=0;i<=nZeroes;i++)
    {
      if(freq==0)
        {
          coefZPtr[i]=1;
        }
      else
        {
          coefZPtr[i]=sin(i*2*M_PI/(SAMPLERATE/freq));
        }
    }
  if(freq==0) gain=numTaps;
  else gain=numTaps/2;
  allocate();
}


