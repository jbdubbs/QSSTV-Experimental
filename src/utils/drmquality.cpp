#include "drmquality.h"
#include <QtGlobal>
#include <cmath>

// index 0 = Auto
static const int scaleDivisors[]={0,1,2,3,4,6,8};
static const char *scaleLabels[]={"Auto","1/1","1/2","1/3","1/4","1/6","1/8"};
static const int scaleEntries=sizeof(scaleDivisors)/sizeof(scaleDivisors[0]);

int drmScaleCount() {return scaleEntries;}
int drmScaleDivisor(int index) {return (index>=0 && index<scaleEntries) ? scaleDivisors[index] : 0;}
const char *drmScaleLabel(int index) {return scaleLabels[qBound(0,index,scaleEntries-1)];}

int drmScaleIndexOfDivisor(int divisor)
{
  for(int i=0;i<scaleEntries;i++) if(scaleDivisors[i]==divisor) return i;
  return -1;
}

int drmClampStep(int step) {return qBound(1,step,DRMQUALITYSTEPS);}
// 0.10 * 15^((step-1)/19): 0.10, 0.115, 0.133 ... 1.5
double drmBitsPerPixel(int step) {return 0.10*std::pow(15.0,(drmClampStep(step)-1)/double(DRMQUALITYSTEPS-1));}
int drmBudgetBytes(int step,int pixels) {return qMax(300,int(std::lround(drmBitsPerPixel(step)*pixels/8.0)));}

QSize drmAutoSize(const QSize &size)
{
  const double pixels=double(size.width())*size.height();
  if(pixels<=DRMAUTOPIXELS) return size;
  const double s=std::sqrt(DRMAUTOPIXELS/pixels);
  return QSize(qMax(1,qRound(size.width()*s)),qMax(1,qRound(size.height()*s)));
}

int drmAutoDivisor(int nominalRatio)
{
  if(nominalRatio>150) return 4;
  if(nominalRatio>100) return 3;
  if(nominalRatio>50) return 2;
  return 1;
}
