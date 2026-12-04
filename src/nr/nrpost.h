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
    with the receiver's confidence map: fillFades, then flatClean      lines and fades the receiver did not trust filled from the rows around
    neutralFix                                                         a faint tint of nearly white areas taken out

  tools/nr (README there) trains both networks; gate2.py, corr.py and postfill.py are the Python versions of the stages here.
*/

#include "nrnet.h"

namespace nr
{

/**
  \brief the bilateral filter of OpenCV (cv::bilateralFilter with d = -1, float, 3 channels, BORDER_REFLECT_101), the same numbers
  \param sigmaSpace radius = round(1.5 * sigmaSpace), round window
  \param sigmaColor color difference = |dR| + |dG| + |dB|, looked up in the same 4096-bins-per-channel table OpenCV uses
  \param mask null, or h*w floats: only pixels with mask > 0 are filtered, the others are copied (the table still from the whole picture)
*/
void bilateral(const float *in,int w,int h,float sigmaSpace,float sigmaColor,float *out,const ParallelFor &par=ParallelFor(),const float *mask=nullptr);

/**
  \brief where the correction may act: real edges only (Python: tools/nr/gate2.py)

  On the luma, slightly blurred: the gradient must be 3 times (6 times for a strong edge) the noise floor of the picture (the median gradient)
  and coherent (one orientation over a few pixels, which a noise blob is not); weak edge pixels count only when connected to a strong one,
  pieces under 20 pixels are dropped; the result is widened by 2 pixels and softened. Out: h*w floats 0..1.
*/
void edgeGate(const float *in,int w,int h,float *gate);

/**
  \brief after the chain, with the receiver's confidence map (h*w, 0..1): fill the rows it trusted much less than the rows around them (issue #218)
  Two weights, w = the larger:
  - thin lines: the confidence averaged along the row (15 pixels) against the median of the same column in rows y-16..y-2 and y+2..y+16;
    ratio 0.75 -> 0, 0.45 -> 1, only where the confidence is under 0.70 and where the picture itself shows a line (the row differs from the
    rows 1 or 2 above and below while those agree), not near the upright strokes of letters; smoothed (Gaussian 2.0 along the row, 0.7 across)
  - deep fades: the confidence over 31 x 3 pixels, 0.35 -> 0, 0.12 -> 1, smoothed (Gaussian 1.5)
  Per column the value is interpolated between the nearest pixels with w < 0.02 above and below, both within 24 rows, softened over 3 pixels
  along the row; out = w*fill + (1-w)*in. Never at the top or bottom of the picture (one side only) and never in rows that were not received
  (confidence 0 all along). Same as tools/nr/postfill.py fill(). Returns the fraction of pixels that were mostly filled.
*/
float fillFades(const float *in,const float *conf,int w,int h,float *out,const ParallelFor &par=ParallelFor());

/**
  \brief after fillFades: where the receiver had little confidence (31 x 9 average, 0.75 -> 0, 0.35 -> 1) and the picture is flat (luma std over
  7 x 7, 0.07 -> 0, 0.03 -> 1), a bilateral filter with a wide color tolerance (0.25, space 8) takes away the specks; edges stay.
  Not in rows that were not received. Same as postfill.flat_clean(). Returns the fraction of pixels mostly cleaned.
*/
float flatClean(const float *in,const float *conf,int w,int h,float *out,const ParallelFor &par=ParallelFor());

/**
  \brief the first network can tint white a faint pink: where the received picture rx and the result are both nearly neutral (chroma of the
  61 x 61 average 0.03 -> 1, 0.07 -> 0) and bright (luma over 9 x 9, 0.75 -> 0, 0.85 -> 1), the result's average chroma is moved to the
  received picture's and weak chroma (0.02 -> 0 kept, 0.06 -> all kept) fades out; luma is unchanged. Same as postfill.neutral().
  Returns the fraction of pixels mostly changed.
*/
float neutralFix(const float *in,const float *rx,int w,int h,float *out);

/** which steps of the chain run after the first network (the Receive tab's (exp) check boxes); all on here (the whole chain, as tools/nr/pipeline.py);
    the program's own default comes from noiseReduce::stepsFromSettings (Smoothing off) */
struct Steps
{
  bool bilateral=true;      //!< the bilateral filter after the first network
  bool correction=true;     //!< the edge gate and the correction network
  bool fill=true;           //!< fillFades (needs the confidence map)
  bool flatClean=true;      //!< flatClean (needs the confidence map)
  bool neutral=true;        //!< neutralFix
  bool operator==(const Steps &o) const {return bilateral==o.bilateral && correction==o.correction && fill==o.fill && flatClean==o.flatClean && neutral==o.neutral;}
};

class Pipeline
{
public:
  /** the two weight files; false and a message in err if one is not right */
  bool load(const uint8_t *first,size_t firstSize,const uint8_t *corr,size_t corrSize,std::string *err=0);
  bool isLoaded() const {return net.isLoaded() && corrNet.isLoaded();}
  /** the whole chain; out = 3*h*w floats, clipped to 0..1; w and h at least 4 */
  void run(const float *in,int w,int h,float *out,const ParallelFor &par=ParallelFor()) const {run(in,nullptr,w,h,out,par);}
  /** with the receiver's confidence map of the picture (h*w floats 0..1, null = not known), for a first network that takes it (issue #218);
      with a map, lines and fades are filled after the chain (fillFades, flatClean); neutralFix always. steps: which steps run (all by default) */
  void run(const float *in,const float *conf,int w,int h,float *out,const ParallelFor &par=ParallelFor(),const Steps &steps=Steps()) const;
  static constexpr float bilateralSpace=6.0f,bilateralColor=0.10f;
private:
  Net net,corrNet;
};

}

#endif
