#ifndef WATERFALLTEXT_H
#define WATERFALLTEXT_H
#include "appdefs.h"
#include "fftw3.h"
#include "macroexpansion.h"
#include <QString>
#include <QImage>


// Peak amplitude of the classic engine's TX tones (24578 = -2.5 dBFS, MMSSTV's level, see synthes.cpp); the waterfall text is
// scaled to the same peak so a VOX interface hears it as it hears the tones (#232).
#define TXSINEPEAK 24578.

class imageViewer;
class wfFilter;


class waterfallText
{
public:
  waterfallText();
  ~waterfallText();
  void init();
  void setText(QString txt);
  QImage *getImagePtr() {return &image;}
 DSPFLOAT *nextLine();
 int getLength() {return fftLength;}
 double getDuration(QString txt=QString());
private:
  int fftLength;
  int samplingrate;
  fftw_complex *out;
  fftw_complex *dataBuffer;

  DSPFLOAT *outFiltered;
  DSPFLOAT *audioBuf;
  fftw_plan plan;
  void setupImage(QString txt);
  void renderLine(int l);
  void prepare();
  QString convert(QString txt);
  int imageWidth;
  int width;
  int height;
  int line;
  wfFilter *txFilter;
  QImage image;
  int dLine;
  int startFreqIndex;
  double *phr;
  double *phi;
  double amplitude;
  double peakScale;
  macroExpansion mexp;
};

#endif // WATERFALLTEXT_H
