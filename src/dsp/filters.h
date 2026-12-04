#ifndef FILTERS_H
#define FILTERS_H
#include <vector>
#include "filter.h"


class syncFilter
{
public:
  syncFilter(uint maxLength);
  ~syncFilter();
  void process(FILTERPARAMTYPE *dataPtr);
  void init();
  FILTERPARAMTYPE *detect1200Ptr;
  FILTERPARAMTYPE *detect1900Ptr;
private:
  filter sync1200;
  filter sync1900;
  filter sync1200lp;
  filter sync1900lp;


};


/*!
  FM demodulator for the picture data (about +/-600 Hz).
*/
class videoFilter
{
public:
  /*!
    \param widthScale 1 is the filter of the pictures (-6 dB at 600 Hz); a larger value makes the same filter wider by that factor (-6 dB at
    600 Hz * widthScale), with the same number of taps and the same delay, so that the outputs of filters of different widths line up in time.
    A wider filter has sharper edges and more noise (issue #213, adaptive video filter in sstvRx).
  */
  videoFilter(uint maxLength,double widthScale=1.0,int avgWindow=1);
  ~videoFilter();
  void process(FILTERPARAMTYPE *dataPtr);
  void init();
  quint16 *demodPtr;
  /** with avgWindow > 1: the same picture demodulated from the phase steps averaged over avgWindow samples (filter::avgWindow), else null */
  quint16 *demodAvgPtr=nullptr;
  /** the output power |z|^2 of each sample of the picture filter (filter::powOutputPtr, issue #218) */
  const FILTERPARAMTYPE *demodPowPtr=nullptr;
private:
  int avgWindow;
  std::vector<FILTERPARAMTYPE> avgF,powF;
  std::vector<quint16> avgQ;
  void makeScaledCoefficients();
  filter videoFltr;
  filter lpFltr;
  double widthScale;
  double scaledCoef[VIDEOFIRNUMTAPS];
};

class wfFilter
{
public:
  wfFilter(uint maxLength);
  ~wfFilter();
  void process(FILTERPARAMTYPE *dataPtr, uint dataLength=RXSTRIPE);
  void init();
private:
  filter wfFltr;
};

class drmHilbertFilter
{
public:
  drmHilbertFilter(uint maxLength);
  ~drmHilbertFilter();
//  void process(FILTERPARAMTYPE *dataPtr, uint =RXSTRIPE);
  void process(FILTERPARAMTYPE *dataPtr, float *outputPtr,uint dataLength);
  void init();
private:
  filter drmFltr;
};


#endif // FILTERS_H
