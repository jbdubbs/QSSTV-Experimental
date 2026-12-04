#pragma once
#include <QImage>
#include <QRgb>
class imageViewer {
public:
  QImage img;
  bool hasValidImage(){return !img.isNull();}
  QImage *getDisplayedImage(){return &img;}
  unsigned int *getScanLineAddress(int l){return (unsigned int*)img.scanLine(l);}
  QImage confidence;   // the confidence map of the received picture (issue #218); the harness does not use it
  uchar *confidenceRow(int l){return (l>=0 && l<confidence.height())?confidence.scanLine(l):nullptr;}
  const QImage &confidenceMap() const {return confidence;}
};
