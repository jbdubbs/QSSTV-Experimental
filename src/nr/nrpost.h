#ifndef NRPOST_H
#define NRPOST_H

/**
  \file nrpost.h
  \brief the stages after the first network of the noise reduction (issue #218), and the whole chain

  Pure C++17, no Qt (tests/nr runs it without the application). All pictures are planar RGB floats 0..1 (all of R, then G, then B).

    a = first network (Net, src/nr/weights.bin), clipped to 0..1     removes the noise; trained with the outputs of SCUNet as targets
    b = bilateral(a)                                                   smooths what is left in flat areas (the blotches), keeps edges
    g = edgeGate(b)                                                    1 on real edges and text strokes, 0 elsewhere
    c = correction network (Net, src/nr/corr.bin) on b                 trained to reproduce the transmitted picture on edges
    out = b + g * (c - b)                                              sharper edges and text, flat areas exactly as the bilateral left them

  tools/nr (README there) trains both networks; gate2.py and corr.py are the Python versions of the stages here.
*/

#include "nrnet.h"

namespace nr
{

/**
  \brief the bilateral filter of OpenCV (cv::bilateralFilter with d = -1, float, 3 channels, BORDER_REFLECT_101), the same numbers
  \param sigmaSpace radius = round(1.5 * sigmaSpace), round window
  \param sigmaColor color difference = |dR| + |dG| + |dB|, looked up in the same 4096-bins-per-channel table OpenCV uses
*/
void bilateral(const float *in,int w,int h,float sigmaSpace,float sigmaColor,float *out,const ParallelFor &par=ParallelFor());

/**
  \brief where the correction may act: real edges only (Python: tools/nr/gate2.py)

  On the luma, slightly blurred: the gradient must be 3 times (6 times for a strong edge) the noise floor of the picture (the median gradient)
  and coherent (one orientation over a few pixels, which a noise blob is not); weak edge pixels count only when connected to a strong one,
  pieces under 20 pixels are dropped; the result is widened by 2 pixels and softened. Out: h*w floats 0..1.
*/
void edgeGate(const float *in,int w,int h,float *gate);

/**
  \brief after the chain: fill the rows the receiver did not trust at all (deep fades, issue #218) from the denoised rows above and below
  The confidence (h*w, 0..1) is averaged along the row (a box 31 pixels wide and 3 rows high), w = 1 below 0.12, 0 above 0.35, smoothed
  (Gaussian 1.5). Per column the value is interpolated between the nearest pixels with w < 0.02 above and below, both within 24 rows, softened
  over 3 pixels along the row; out = w*fill + (1-w)*in. Never at the top or bottom of the picture (one side only) and never in rows that were
  not received (confidence 0 all along). Same as tools/nr/postfill.py. Returns the fraction of pixels that were mostly filled.
*/
float fillFades(const float *in,const float *conf,int w,int h,float *out);

class Pipeline
{
public:
  /** the two weight files; false and a message in err if one is not right */
  bool load(const uint8_t *first,size_t firstSize,const uint8_t *corr,size_t corrSize,std::string *err=0);
  bool isLoaded() const {return net.isLoaded() && corrNet.isLoaded();}
  /** the whole chain; out = 3*h*w floats, clipped to 0..1; w and h at least 4 */
  void run(const float *in,int w,int h,float *out,const ParallelFor &par=ParallelFor()) const {run(in,nullptr,w,h,out,par);}
  /** with the receiver's confidence map of the picture (h*w floats 0..1, null = not known), for a first network that takes it (issue #218);
      with a map, deep fades are filled after the chain (fillFades) */
  void run(const float *in,const float *conf,int w,int h,float *out,const ParallelFor &par=ParallelFor()) const;
  static constexpr float bilateralSpace=6.0f,bilateralColor=0.10f;
private:
  Net net,corrNet;
};

}

#endif
