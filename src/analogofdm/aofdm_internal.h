// Internal helpers of the analog OFDM modes (not part of the interface).
#pragma once
#include "aofdm.h"

namespace aofdm
{
namespace detail
{
  void analyze(int w,int h,const uint8_t *rgb,std::vector<double> &coef);      //!< w x h RGB -> w*h*3/2 coefficients
  void synthesize(int w,int h,const std::vector<double> &coef,uint8_t *rgb);   //!< and back
  /** planes (luma w x h, Cb and Cr w/2 x h/2, luma with 128 added back) -> w x h RGB */
  void planesToRgb(int w,int h,const std::vector<double> &y,const std::vector<double> &cb,const std::vector<double> &cr,uint8_t *rgb);
  /** the picture with the least total variation whose DCT coefficients all lie in [center - kappa sd, center + kappa sd] */
  void smoothDecode(int w,int h,const std::vector<double> &center,const std::vector<double> &sd,double kappa,int iters,uint8_t *rgb);
  const std::vector<int> &tileKeys(int w,int h);          //!< for every coefficient its group (5x5 blocks tile x frequency)
  int numTileKeys(int w,int h);
}
}
