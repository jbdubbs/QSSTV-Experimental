#ifndef DRMQUALITY_H
#define DRMQUALITY_H

// The DRM "Quality" slider (#219): 20 steps from the least to the greatest quality, the same steps for both codecs.
// A step is a number of bits per pixel, spaced evenly on a logarithmic scale (about 15 % more bytes per step) from 0.10 to 1.5, so
// that more of the steps are in the range that goes out in under two minutes (a 640x480 picture takes about 15 s plus 5 ms per byte)
// and few are in the range that takes many minutes. The picture is compressed to that many bytes (the bits per pixel times its pixels,
// after the resolution box has had its say): JPEG 2000 by its compression ratio, AVIF by a search for the highest quality that fits.
// So a step takes the same time with either codec, whatever the picture; AVIF looks better in those bytes.

#include <QSize>

#define DRMQUALITYSTEPS 20
#define DRMQUALITYDEFAULT 10   // the step a new installation starts on

// the entries of the resolution box: Auto, then the divisor of the picture width and height (1 = full size)
#define DRMSCALEAUTO 0
int drmScaleCount();
int drmScaleDivisor(int index);   // index 0 (Auto) gives 0, then 1,2,3,4,6,8; out of range gives 0
int drmScaleIndexOfDivisor(int divisor);   // -1 if there is no such entry
const char *drmScaleLabel(int index);   // "Auto", "1/1", "1/2" ...

int drmClampStep(int step);   // into 1..DRMQUALITYSTEPS
double drmBitsPerPixel(int step);   // 0.10 ... 1.5
int drmBudgetBytes(int step,int pixels);   // what a picture of that many pixels is compressed to at that step
int drmAutoDivisor(int ratio);   // the byte target mode: 1 (full size), 2, 3 or 4 from the compression ratio the byte size asks for

// Auto Resolution: a picture with more than this many pixels is made smaller (same shape) to this many, a smaller one is left alone
#define DRMAUTOPIXELS (640*480)
QSize drmAutoSize(const QSize &size);

#endif
