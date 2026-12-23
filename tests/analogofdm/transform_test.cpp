// the transform alone (uses the internal interface)
#include "aofdm_internal.h"
#include <cmath>
void selfTransform(int w,int h,const std::vector<uint8_t> &rgb,double *db,double *parseval)
{
  std::vector<double> c; aofdm::detail::analyze(w,h,rgb.data(),c);
  std::vector<uint8_t> out(rgb.size()); aofdm::detail::synthesize(w,h,c,out.data());
  double e=0; for(size_t i=0;i<rgb.size();i++) {double d=(double)rgb[i]-out[i]; e+=d*d;}
  e/=rgb.size(); *db=e<=0?99:10*log10(255.*255./e);
  // an orthogonal transform keeps the energy: luma coefficients against luma pixels (grey picture: chroma is zero)
  double ec=0,ep=0; for(size_t i=0;i<(size_t)w*h;i++) ec+=c[i]*c[i];
  for(size_t i=0;i<rgb.size();i+=3) {double y=0.299*rgb[i]+0.587*rgb[i+1]+0.114*rgb[i+2]-128.0; ep+=y*y;}
  *parseval=ec/ep;
}
