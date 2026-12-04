#ifndef FILTER_H
#define FILTER_H
#include <vector>
#include "filterparam.h"
#include "nco.h"

class filter
{

public:
  enum efilterType {FTNONE,FTFIR,FTIIR,FTHILB};
  filter(efilterType fType,uint dataLenght);
  ~filter();
  void process();
  void init();
  void processFIR(FILTERPARAMTYPE *dataPtr,FILTERPARAMTYPE *dataOutputPtr);
  void processFIRInt(FILTERPARAMTYPE *dataPtr, quint16 *dataOutputPtr);
  void processFIRDemod(FILTERPARAMTYPE *dataPtr, FILTERPARAMTYPE *dataOutputPtr);
  void processIIRRectified(FILTERPARAMTYPE *dataPtr);
  void processIQ(FILTERPARAMTYPE *dataPtr,float *dataOutputPtr);
  void setupMatchedFilter(FILTERPARAMTYPE freq, uint numTaps);
  void allocate();
  FILTERPARAMTYPE *coefZPtr;
  FILTERPARAMTYPE *coefPPtr;
  FILTERPARAMTYPE *filteredPtr;
  FILTERPARAMTYPE *volumePtr;
  FILTERPARAMTYPE gain;
  quint16 *demodPtr;
  FILTERPARAMTYPE frCenter;
  FILTERPARAMTYPE volumeAttackIntegrator;
  FILTERPARAMTYPE volumeDecayIntegrator;
  /** processFIRDemod: with avgWindow > 1 (odd) and avgOutputPtr set, a second output: the frequency from the sum of the phase-step products of
      the avgWindow samples centred on each sample (issue #218) */
  int avgWindow=1;
  FILTERPARAMTYPE *avgOutputPtr=nullptr;
  /** processFIRDemod: when set, also the output power |z|^2 of each sample (signal and noise in the filter's band; cnrMeter, issue #218) */
  FILTERPARAMTYPE *powOutputPtr=nullptr;
  uint nZeroes;
  uint nPoles;
  uint dataLen;
  int fltrIndex;
  unsigned int coefIndex;
  bool coefZPtrNewed;

private:

  void resetPointers();
  void deleteBuffers();

  FILTERPARAMTYPE *sampleBufferIPtr;
  FILTERPARAMTYPE *sampleBufferQPtr;
  FILTERPARAMTYPE *sampleBufferYIPtr;



  FILTERPARAMTYPE resIprev;
  FILTERPARAMTYPE resQprev;

  FILTERPARAMTYPE angleToFc;
//  FILTERPARAMTYPE avgVolume;
  FILTERPARAMTYPE prevTemp;
  // the averaged output of processFIRDemod (issue #218), see avgWindow
  FILTERPARAMTYPE prevTempAvg;
  double prodRe[16],prodIm[16];     // the last avgWindow/2 phase-step products of the previous stripe
  std::vector<double> stepRe,stepIm;

  NCO nco;


  uint bufSize;
  efilterType filterType;
};




#endif // FILTER_H
