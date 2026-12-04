#include "filters.h"
#include <cmath>
#include "filter.h"
#include "appglobal.h"

#include <QDebug>



syncFilter:: syncFilter(uint maxLength):
  sync1200(filter::FTIIR,maxLength),sync1900(filter::FTIIR,maxLength),
  sync1200lp(filter::FTFIR,maxLength),sync1900lp(filter::FTFIR,maxLength)
{
  init();
}

syncFilter::~syncFilter()
{

}

void syncFilter:: init()
{
  // setup the syncFilters
  sync1200.init();
  sync1200.nZeroes=SYNCBPNUMZEROES;
  sync1200.nPoles=SYNCBPNUMPOLES;
  sync1200.gain=SYNCBP1200GAIN;
  sync1200.coefZPtr=(FILTERPARAMTYPE *)z_sync_bp1200;
  sync1200.coefPPtr=(FILTERPARAMTYPE *)p_sync_bp1200;
  sync1200.allocate();

  sync1900.init();
  sync1900.nZeroes=SYNCBPNUMZEROES;
  sync1900.nPoles=SYNCBPNUMPOLES;
  sync1900.gain=SYNCBP1900GAIN;
  sync1900.coefZPtr=(FILTERPARAMTYPE *)z_sync_bp1900;
  sync1900.coefPPtr=(FILTERPARAMTYPE *)p_sync_bp1900;
  sync1900.allocate();

  sync1200lp.init();
  sync1200lp.nZeroes=SYNCLPTAPS;
  sync1200lp.gain=SYNCLPGAIN;
  sync1200lp.coefZPtr=(FILTERPARAMTYPE *)z_sync_lp;
  sync1200lp.allocate();

  sync1900lp.init();
  sync1900lp.nZeroes=SYNCLPTAPS;
  sync1900lp.gain=SYNCLPGAIN;
  sync1900lp.coefZPtr=(FILTERPARAMTYPE *)z_sync_lp;
  sync1900lp.allocate();

  detect1200Ptr= sync1200lp.filteredPtr;
  detect1900Ptr= sync1900lp.filteredPtr;
}

void syncFilter::process(FILTERPARAMTYPE *dataPtr)
{
  sync1200.processIIRRectified(dataPtr);
  sync1200lp.processFIR(sync1200.filteredPtr,sync1200lp.filteredPtr);
  sync1900.processIIRRectified(dataPtr);
  sync1900lp.processFIR(sync1900.filteredPtr,sync1900lp.filteredPtr);
}






videoFilter::videoFilter(uint maxLength,double scale,int avgW):videoFltr(filter::FTFIR,maxLength),lpFltr(filter::FTFIR,maxLength),widthScale(scale),avgWindow(avgW|1)
{
  if(avgWindow>1) {avgF.resize(maxLength); avgQ.resize(maxLength); demodAvgPtr=avgQ.data();}
  powF.resize(maxLength); demodPowPtr=powF.data();
  makeScaledCoefficients();
  init();
}

/**
  \brief the coefficients of the picture filter with its response made wider by widthScale

  The impulse response is compressed in time (h'(n)=a*h(c+a*(n-c)), c the centre tap, cubic interpolation: the response is a low pass of
  about 1 kHz sampled at 12 kHz, so it is smooth), which scales its frequency response by a: the -6 dB point moves from 600 Hz to a*600 Hz.
  The centre tap stays where it is, so the delay is that of the original filter, and the sum of the taps (the gain at the tone the filter is
  centred on) is kept.
*/

void videoFilter::makeScaledCoefficients()
{
  const int n=VIDEOFIRNUMTAPS;
  const double c=(n-1)/2.;
  double sum=0,sum0=0;
  for(int i=0;i<n;i++) sum0+=videoFilterCoefFIR[i];
  for(int i=0;i<n;i++)
    {
      double x=c+widthScale*(i-c);                      // position in the original response
      double v=0;
      if(x>=1 && x<=n-3)
        {
          int k=(int)floor(x);
          double t=x-k;
          double p0=videoFilterCoefFIR[k-1],p1=videoFilterCoefFIR[k],p2=videoFilterCoefFIR[k+1],p3=videoFilterCoefFIR[k+2];
          v=p1+0.5*t*(p2-p0+t*(2*p0-5*p1+4*p2-p3+t*(3*(p1-p2)+p3-p0)));
        }
      scaledCoef[i]=widthScale*v;
      sum+=scaledCoef[i];
    }
  if(sum!=0) for(int i=0;i<n;i++) scaledCoef[i]*=sum0/sum;
}

videoFilter::~videoFilter()
{
}

void videoFilter::init()
{
  videoFltr.init();
  lpFltr.init();
  videoFltr.volumeAttackIntegrator=0.07;
  videoFltr.volumeDecayIntegrator=0.01;
  videoFltr.nZeroes=VIDEOFIRNUMTAPS-1;
  videoFltr.frCenter=VIDEOFIRCENTER;
  videoFltr.gain=VIDEOFIRGAIN;
  videoFltr.coefZPtr=(widthScale==1.0) ? (FILTERPARAMTYPE *)videoFilterCoefFIR : (FILTERPARAMTYPE *)scaledCoef;
  videoFltr.allocate();
  demodPtr=videoFltr.demodPtr;
  lpFltr.setupMatchedFilter(0,1);
  videoFltr.avgWindow=avgWindow;
  videoFltr.avgOutputPtr=avgWindow>1?avgF.data():nullptr;
  videoFltr.powOutputPtr=powF.data();
}

void videoFilter::process(FILTERPARAMTYPE *dataPtr)
{

  videoFltr.processFIRDemod(dataPtr,videoFltr.filteredPtr);
  lpFltr.processFIRInt(videoFltr.filteredPtr,videoFltr.demodPtr);
  if(avgWindow>1) for(size_t i=0;i<avgF.size();i++) avgQ[i]=(quint16)rint(avgF[i]);
}



wfFilter::wfFilter(uint maxLength):wfFltr(filter::FTFIR,maxLength)
{
  init();
}

wfFilter::~wfFilter()
{

}

void wfFilter::init()
{
  wfFltr.init();
  wfFltr.nZeroes=TXWFNUMTAPS-1;
  wfFltr.gain=1;
  wfFltr.coefZPtr=(FILTERPARAMTYPE *)wfFilterCoef;
  wfFltr.volumeAttackIntegrator=0.07;
  wfFltr.volumeDecayIntegrator=0.01;
  wfFltr.allocate();
}

void  wfFilter::process(double *dataPtr, uint dataLength)
{
  wfFltr.dataLen=dataLength;
  wfFltr.processFIR(dataPtr,dataPtr);
}



drmHilbertFilter::drmHilbertFilter(uint maxLength):drmFltr(filter::FTFIR,maxLength)
{
  init();
}

drmHilbertFilter::~drmHilbertFilter()
{
}

void drmHilbertFilter::init()
{
  drmFltr.init();
  drmFltr.nZeroes=DRMHILBERTTAPS-1;
  drmFltr.nPoles=0;
  drmFltr.coefZPtr=(FILTERPARAMTYPE *)drmHilbertCoef;
  drmFltr.gain=DRMHILBERTGAIN;
  drmFltr.allocate();
}

//void drmHilbertFilter::process(float *dataPtr,uint dataLength)
//{

//  process(dataPtr,dataPtr,dataLength);
//}

void drmHilbertFilter::process(FILTERPARAMTYPE *dataPtr, float *outputPtr,uint dataLength)
{
  drmFltr.dataLen=dataLength;
  drmFltr.processIQ(dataPtr,outputPtr);
}



