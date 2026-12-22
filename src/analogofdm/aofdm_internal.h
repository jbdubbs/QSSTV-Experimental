// Internal helpers of the analog OFDM modes (not part of the interface).
#pragma once
#include "aofdm.h"

namespace aofdm
{
namespace detail
{
  void analyze(const uint8_t *rgb,std::vector<double> &coef);      //!< 320x240 RGB -> kNumCoef coefficients
  void synthesize(const std::vector<double> &coef,uint8_t *rgb);   //!< and back
  /** planes (luma 320x240, Cb and Cr 160x120, luma with 128 added back) -> 320x240 RGB */
  void planesToRgb(const std::vector<double> &y,const std::vector<double> &cb,const std::vector<double> &cr,uint8_t *rgb);
  /** the picture with the least total variation whose DCT coefficients all lie in [center - kappa sd, center + kappa sd] */
  void smoothDecode(const std::vector<double> &center,const std::vector<double> &sd,double kappa,int iters,uint8_t *rgb);
  int tileKey(int coef);          //!< group (5x5 blocks tile x frequency) of a coefficient
  int numTileKeys();
}
}
