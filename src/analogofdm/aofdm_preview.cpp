// The preview of a transmission: the real transmitter and receiver with white noise in between. See aofdm.h.
#include "aofdm.h"
#include <cmath>
#include <algorithm>
#include <cstdint>
#include <vector>

namespace aofdm
{
  namespace
  {
    /** white noise with the same values on every machine (the standard library's normal distribution is not the same everywhere) */
    class Noise
    {
    public:
      explicit Noise(uint32_t seed):s_(seed) {}
      double next()
      {
        const double u1=(uniform()+1e-12),u2=uniform();
        return std::sqrt(-2.0*std::log(u1))*std::cos(2.0*3.14159265358979323846*u2);
      }
    private:
      double uniform() {s_^=s_<<13; s_^=s_>>17; s_^=s_<<5; return (double)(s_>>8)/16777216.0;}
      uint32_t s_;
    };
  }

  bool simulateReception(const Config &cfg,const uint8_t *rgb,int nsym,double snrDb,uint8_t *out,double *psnr,const volatile bool *cancel,bool smooth)
  {
    auto stop=[&]() {return cancel && *cancel;};
    std::vector<float> audio=makeVisHeader(cfg);
    {
      const std::vector<float> body=makeBody(cfg,rgb,nsym);
      audio.insert(audio.end(),body.begin(),body.end());
    }
    if(stop()) return false;
    // white noise over 0 to 6 kHz with the power in 2.7 kHz that snrDb says, under a full scale tone (power 0.5)
    const double sigma=std::sqrt(0.5*std::pow(10.0,-snrDb/10.0)*6.0/2.7);
    Noise noise(3);
    for(float &v:audio) v+=(float)(sigma*noise.next());
    Receiver r;
    const int piece=kFs;
    for(size_t p=0;p<audio.size();p+=piece)
      {
        if(stop()) return false;
        r.feed(audio.data()+p,(int)std::min((size_t)piece,audio.size()-p));
      }
    r.finish();
    if(r.state()==Receiver::Failed) return false;
    for(int n=100;n<nsym+200;n+=100)
      {
        if(stop()) return false;
        r.decode(n);
      }
    r.decode(0,0x3fffffff);
    r.decode(r.signalSymbols());
    renderImage(r.snapshot(),out,smooth,-1);
    if(psnr)
      {
        double m=0;
        const int n=cfg.w*cfg.h*3;
        for(int i=0;i<n;i++) {const double e=(double)rgb[i]-out[i]; m+=e*e;}
        m/=n;
        *psnr=m>0 ? 10*std::log10(255.0*255.0/m) : 99.0;
      }
    return true;
  }
}
