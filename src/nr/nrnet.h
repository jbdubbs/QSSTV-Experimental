#ifndef NRNET_H
#define NRNET_H

/**
  \file nrnet.h
  \brief the noise reduction network of issue #218: a small two level U-Net (about 100 k weights) that cleans an SSTV picture

  Pure C++17, no Qt, so tests/nr can run it without the application. The weights are the file src/nr/weights.bin (tools/nr/export_weights.py
  writes it from the trained PyTorch model, tools/nr/tiny.py is the architecture):

    input  = RGB (0..1) and one more plane holding the noise level sigma of the picture; weight files of version 2 have a fifth plane, the
             receiver's confidence map (0..1, 1 = trusted or not known; issue #218)
    e0 = conv3x3(4 or 5,c0)+ReLU, conv3x3(c0,c0)+ReLU               full size
    d1 = conv3x3 stride 2 (c0,c1)+ReLU, conv3x3(c1,c1)+ReLU         1/2
    d2 = conv3x3 stride 2 (c1,c2)+ReLU, two conv3x3(c2,c2)+ReLU     1/4
    u1 = conv3x3(c2+c1,c1)+ReLU on [up(d2), d1]                     1/2   (up = nearest neighbor)
    u0 = conv3x3(c1+c0,c0)+ReLU, conv3x3(c0,3) on [up(u1), e0]      full size
    output = input + u0 (the network only learns the correction)

  The picture is cut into bands of rows with a halo, so the memory stays small (an 800 x 616 picture needs a few MB) and the bands can run on
  several threads; the halo is longer than the receptive field of the network (about 24 rows), so a band result is exactly the whole picture result.
*/

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace nr
{

/** runs body(0) .. body(count-1), in any order and possibly at the same time, and returns when all are done */
typedef std::function<void(int count,const std::function<void(int)> &body)> ParallelFor;

class Net
{
public:
  /** parse the weight file; false and a message in err if it is not one */
  bool load(const uint8_t *data,size_t size,std::string *err=0);
  bool isLoaded() const {return loaded;}

  /**
    \brief clean a picture
    \param in planar RGB, 3*h*w floats in 0..1 (all of R, then all of G, then B), h and w at least 4
    \param sigma the noise level of the picture (noiseLevel() of the same planes)
    \param out planar RGB, 3*h*w floats, may be clipped to 0..1 by the caller
    \param par how to run the bands; empty = one after the other in this thread
    \param bandRows rows of the picture of one band (a multiple of 4); tests use small ones
  */
  void run(const float *in,int w,int h,float sigma,float *out,const ParallelFor &par=ParallelFor(),int bandRows=64) const
  {run(in,nullptr,w,h,sigma,out,par,bandRows);}
  /** the same with the confidence map: h*w floats 0..1 (1 = trusted), null = not known (all 1); a network without that input ignores it */
  void run(const float *in,const float *conf,int w,int h,float sigma,float *out,const ParallelFor &par=ParallelFor(),int bandRows=64) const;
  /** the network takes the confidence map (weight file version 2) */
  bool takesConfidence() const {return nin==5;}

  static const int NCONV=10;
  int width(int i) const {return c[i];}
private:
  struct Layer
  {
    int cin,cout;
    std::vector<float> w;      // [cout][cin][3][3]
    std::vector<float> b;      // [cout]
  };
  bool loaded=false;
  int c[3]={0,0,0};
  int nin=4;                   // input planes: RGB, sigma (and the confidence)
  Layer L[NCONV];
  void runBand(const float *in,const float *conf,int w,int h,float sigma,float *out,int r0,int r1) const;
};

/**
  \brief the noise level of a picture: how far the lines differ from each other

  The noise of a received picture is correlated along a line (the receiver filter) but independent from one line to the next, so the median of
  the differences of neighboring lines, per plane of the luma/chroma (YCrCb) picture, divided by 0.6745*sqrt(2), is the standard deviation of the
  noise; the three planes are averaged. Same numbers as tools/nr/dn.py sigma_est.
  \param in planar RGB 0..1
*/
float noiseLevel(const float *in,int w,int h);

}

#endif
