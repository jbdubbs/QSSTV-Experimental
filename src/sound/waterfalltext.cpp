#include "waterfalltext.h"
#include "appglobal.h"
#include "configparams.h"
#include "imageviewer.h"

#include "filters.h"
#include "supportfunctions.h"
#include "drm.h"

#include "math.h"

#include <QPainter>
#include <QDebug>

// Level of one frequency bin before the scaling in prepare(); the sent level is set by TXSINEPEAK, not by this.
#define FREQ_AMPLITUDE 6E3
#define FREQ_OFFSET 300.0
#define FREQ_MAX 2600.


waterfallText::waterfallText()
{
  out=NULL;
  outFiltered=NULL;
  dataBuffer=NULL;
  txFilter=NULL;
  phr=phi=NULL;
  peakScale=1.;
}

waterfallText::~waterfallText()
{
  fftw_destroy_plan(plan);
  if(out) fftw_free(out);
  if(outFiltered) delete outFiltered;
  if(dataBuffer) fftw_free(dataBuffer);
}

void waterfallText::init()
{
  int i;
  double ph;
  double binSize;
  if(phr!=NULL) delete phr;
  if(phi!=NULL) delete phi;
  fftLength=TXSTRIPE*SUBSAMPLINGFACTOR/2;
  samplingrate=BASESAMPLERATE;
  binSize=(double)(BASESAMPLERATE)/((double)fftLength);
  txFilter= new wfFilter(TXSTRIPE);
  out = (fftw_complex *) fftw_malloc(sizeof(fftw_complex)*fftLength);
  dataBuffer = (fftw_complex *) fftw_malloc(sizeof(fftw_complex)*fftLength);
  outFiltered = new DSPFLOAT [fftLength];
  audioBuf = new DSPFLOAT [fftLength];
  // create the fftw plan
  addToLog("fftw_plan waterfall start",LOGFFT);
  plan = fftw_plan_dft_1d(fftLength, dataBuffer, out, FFTW_BACKWARD, FFTW_ESTIMATE);
  addToLog("fftw_plan waterfall stop",LOGFFT);
  imageWidth=(FREQ_MAX-FREQ_OFFSET)/binSize;

  //  imageWidth=200;
  startFreqIndex=(int)round(FREQ_OFFSET/binSize);

  //Chirp
  phr=new double[imageWidth];
  phi=new double[imageWidth];
  amplitude=FREQ_AMPLITUDE/sqrt(imageWidth);
  for(i=0;i<imageWidth;i++)
  {
    ph=(-M_PI/imageWidth)*i*i;
    phr[i]=amplitude*cos(ph);
    phi[i]=amplitude*sin(ph);
  }



}

double waterfallText::getDuration(QString txt)
{
  if(!txt.isNull())
    {
      setupImage(convert(txt));
    }
  return ((double)(line*3*fftLength))/(double)samplingrate;
}

void waterfallText::setText(QString txt)
{
  QString t=convert(txt);
  setupImage(t);
}


// Inverse FFT of image line l into outFiltered (unscaled)
void waterfallText::renderLine(int l)
{
  QRgb *cPtr;
  int i,freqIndex;
  cPtr=(QRgb *)image.scanLine(l);
  for(i=0;i<fftLength;i++)
  {
    dataBuffer[i][0]=0.0;
    dataBuffer[i][1]=0.0;
  }
  for(i=0;i<imageWidth;i++)
  {
    freqIndex=i+startFreqIndex;
    if((cPtr[i]&0xffffff)!=0)
    {
      dataBuffer[freqIndex][0]= phr[i];
      dataBuffer[freqIndex][1]= phi[i];
    }
  }
  fftw_execute(plan);
  for(i=0;i<fftLength;i++)
  {
    outFiltered[i]=(DSPFLOAT) out[i][0];
  }
}

// The chirped text spreads its energy in time, so its peak is far below a tone's and depends on the text (about 10 dB
// under the tones, which VOX interfaces did not hear, #232). Find the peak of the whole text and scale it to the tone
// peak, keeping the lines' relative levels.
void waterfallText::prepare()
{
  int l,i;
  double mx=0.;
  for(l=0;l<image.height();l++)
  {
    renderLine(l);
    for(i=0;i<fftLength;i++)
    {
      if(fabs((double)outFiltered[i])>mx) mx=fabs((double)outFiltered[i]);
    }
  }
  peakScale=(mx>0.)?TXSINEPEAK/mx:1.;
  line=image.height();
  dLine=0;
}

DSPFLOAT * waterfallText::nextLine()
{
  int i;

  if(dLine%3==0)
  {
    line--;
    if(line<0)
    {
      return NULL;
    }

    addToLog(QString("sendingline %1").arg(line),LOGSYNTHES);
    renderLine(line);
    for(i=0;i<fftLength;i++) outFiltered[i]*=(DSPFLOAT)peakScale;
  }
  dLine++;
  return outFiltered;
}



void waterfallText::setupImage(QString txt)
{
  QRect rct;
  QPainter p;
  QPen pen;
  pen.setColor(Qt::white);
  dLine=0;
  image=QImage(QSize(imageWidth,80),QImage::Format_ARGB32_Premultiplied);
  image.fill(Qt::black);
  p.begin(&image);
  p.setPen(pen);
  if(wfBold) p.setFont(QFont(wfFont,wfFontSize,QFont::Bold));
  else p.setFont(QFont(wfFont,wfFontSize,QFont::Light));
  rct=p.boundingRect(QRect(0,0,imageWidth,30),Qt::AlignTop|Qt::AlignCenter,txt);
  p.end();
  height=rct.height();
  width=imageWidth;
  image=QImage(QSize(width,height),QImage::Format_ARGB32_Premultiplied);
  image.fill(Qt::black);
  p.begin(&image);
  p.setPen(pen);
  if(wfBold) p.setFont(QFont(wfFont,wfFontSize,QFont::Bold));
  else p.setFont(QFont(wfFont,wfFontSize,QFont::Light));
  p.drawText(QRectF(0,0,width,height),Qt::AlignCenter,txt);
  p.end();
  prepare();
}


QString  waterfallText::convert(QString txt)
{
  mexp.clear();
  mexp.addConversion('m',myCallsign);
  mexp.addConversion('s',QString::number(lastAvgMER,'g',2));
  mexp.addConversion('c',lastReceivedCall);

  QString t=mexp.convert(txt);
  return t;
}
