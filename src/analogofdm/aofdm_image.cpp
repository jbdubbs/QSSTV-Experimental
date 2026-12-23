// Picture <-> transform coefficients of the analog OFDM mode. See aofdm.h.
//
// w x h RGB (320x240 or 640x496) -> Y, Cb, Cr (Cb and Cr averaged 2x2) -> a lapped transform (MLT) with 8 coefficients per block per axis.
// The luma has 128 taken off. The coefficients are numbered plane by plane (Y, Cb, Cr), block by block (row by row), 64 per block
// (u*8+v, u vertical).
#include "aofdm_internal.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <mutex>

namespace aofdm
{
namespace detail
{
  namespace
  {
    struct PlaneGeom {int w,h,offset;};
    /** the three planes of a picture of w x h: luma, and the two chroma planes at half size */
    struct Planes
    {
      PlaneGeom p[3];
      Planes(int w,int h) {const int cw=w/2,ch=h/2,yc=w*h,cc=cw*ch; p[0]={w,h,0}; p[1]={cw,ch,yc}; p[2]={cw,ch,yc+cc};}
    };

    // ---- the lapped transform (MLT, sine window): rotate the 4+4 samples either side of every block boundary (none at the picture edge)
    // by the window angles, then a DCT-IV on each block of 8. Orthogonal, so noise keeps its power; the basis functions are 16 samples long
    // and fade out smoothly, so there are no block edges in what noise makes of them.
    struct Mlt
    {
      double c4[8][8],cs[4],sn[4];
      Mlt()
      {
        for(int k=0;k<8;k++) for(int n=0;n<8;n++) c4[k][n]=std::sqrt(2.0/8)*std::cos(M_PI/8*(n+0.5)*(k+0.5));
        for(int j=0;j<4;j++) {const double th=M_PI/4-M_PI*(j+0.5)/16; cs[j]=std::cos(th); sn[j]=std::sin(th);}
      }
    };
    const Mlt &mlt() {static const Mlt m; return m;}
    // n samples (a multiple of 8) at in[i*is] -> n coefficients at out[i*os]; block b gives out[(8b+u)*os]
    void mlt1(const double *in,int is,int n,double *out,int os)
    {
      const Mlt &m=mlt(); static thread_local std::vector<double> yv; if((int)yv.size()<n) yv.resize(n); double *y=yv.data();
      for(int i=0;i<n;i++) y[i]=in[(size_t)i*is];
      for(int k=1;k<n/8;k++)
        for(int j=0;j<4;j++)
        {
          const int a=k*8+j,b=k*8-1-j; const double xa=y[a],xb=y[b];
          y[a]=m.cs[j]*xa+m.sn[j]*xb; y[b]=-m.sn[j]*xa+m.cs[j]*xb;
        }
      for(int blk=0;blk<n/8;blk++)
        for(int u=0;u<8;u++) {double s=0; for(int i=0;i<8;i++) s+=m.c4[u][i]*y[blk*8+i]; out[(size_t)(blk*8+u)*os]=s;}
    }
    void imlt1(const double *in,int is,int n,double *out,int os)
    {
      const Mlt &m=mlt(); static thread_local std::vector<double> yv; if((int)yv.size()<n) yv.resize(n); double *y=yv.data();
      for(int blk=0;blk<n/8;blk++)
        for(int i=0;i<8;i++) {double s=0; for(int u=0;u<8;u++) s+=m.c4[u][i]*in[(size_t)(blk*8+u)*is]; y[blk*8+i]=s;}
      for(int k=1;k<n/8;k++)
        for(int j=0;j<4;j++)
        {
          const int a=k*8+j,b=k*8-1-j; const double ya=y[a],yb=y[b];
          y[a]=m.cs[j]*ya-m.sn[j]*yb; y[b]=m.sn[j]*ya+m.cs[j]*yb;
        }
      for(int i=0;i<n;i++) out[(size_t)i*os]=y[i];
    }
    void forward(const double *src,int w,int h,double mean,double *out)
    {
      std::vector<double> t(w*h),c(w*h),row(w);
      for(int r=0;r<h;r++) {for(int x=0;x<w;x++) row[x]=src[r*w+x]-mean; mlt1(row.data(),1,w,t.data()+(size_t)r*w,1);}
      for(int x=0;x<w;x++) mlt1(t.data()+x,w,h,c.data()+x,w);
      const int nbx=w/8,nby=h/8;
      for(int by=0;by<nby;by++) for(int bx=0;bx<nbx;bx++) for(int u=0;u<8;u++) for(int v=0;v<8;v++)
        out[(size_t)(by*nbx+bx)*64+u*8+v]=c[(size_t)(by*8+u)*w+bx*8+v];
    }
    void inverse(const double *coef,int w,int h,double mean,double *dst)
    {
      std::vector<double> c(w*h),t(w*h);
      const int nbx=w/8,nby=h/8;
      for(int by=0;by<nby;by++) for(int bx=0;bx<nbx;bx++) for(int u=0;u<8;u++) for(int v=0;v<8;v++)
        c[(size_t)(by*8+u)*w+bx*8+v]=coef[(size_t)(by*nbx+bx)*64+u*8+v];
      for(int x=0;x<w;x++) imlt1(c.data()+x,w,h,t.data()+x,w);
      for(int r=0;r<h;r++) {imlt1(t.data()+(size_t)r*w,1,w,dst+(size_t)r*w,1); for(int x=0;x<w;x++) dst[r*w+x]+=mean;}
    }
  }

  void analyze(int W,int H,const uint8_t *rgb,std::vector<double> &coef)
  {
    const Planes pl(W,H);
    const int CW=W/2,CH=H/2;
    std::vector<double> y((size_t)W*H),cb((size_t)CW*CH),cr((size_t)CW*CH);
    std::vector<double> fcb((size_t)W*H),fcr((size_t)W*H);
    for(int i=0;i<W*H;i++)
    {
      const double r=rgb[3*i],g=rgb[3*i+1],b=rgb[3*i+2];
      y[i]=0.299*r+0.587*g+0.114*b;
      fcb[i]=(b-y[i])*0.564;
      fcr[i]=(r-y[i])*0.713;
    }
    for(int j=0;j<CH;j++)
      for(int i=0;i<CW;i++)
      {
        const int p=(2*j)*W+2*i;
        cb[j*CW+i]=(fcb[p]+fcb[p+1]+fcb[p+W]+fcb[p+W+1])/4;
        cr[j*CW+i]=(fcr[p]+fcr[p+1]+fcr[p+W]+fcr[p+W+1])/4;
      }
    coef.assign((size_t)W*H+2*(size_t)CW*CH,0.0);
    forward(y.data(),W,H,128.0,coef.data()+pl.p[0].offset);
    forward(cb.data(),CW,CH,0.0,coef.data()+pl.p[1].offset);
    forward(cr.data(),CW,CH,0.0,coef.data()+pl.p[2].offset);
  }

  static void up2(int W,int H,const std::vector<double> &s,std::vector<double> &d)       // bilinear, corners aligned
  {
    const int CW=W/2,CH=H/2;
    d.resize((size_t)W*H);
    for(int y=0;y<H;y++)
    {
      const double fy=y*(CH-1.0)/(H-1.0);
      const int y0=std::min((int)fy,CH-2);
      const double ay=fy-y0;
      for(int x=0;x<W;x++)
      {
        const double fx=x*(CW-1.0)/(W-1.0);
        const int x0=std::min((int)fx,CW-2);
        const double ax=fx-x0;
        d[(size_t)y*W+x]=(1-ay)*((1-ax)*s[y0*CW+x0]+ax*s[y0*CW+x0+1])+ay*((1-ax)*s[(y0+1)*CW+x0]+ax*s[(y0+1)*CW+x0+1]);
      }
    }
  }

  void planesToRgb(int W,int H,const std::vector<double> &y,const std::vector<double> &cb,const std::vector<double> &cr,uint8_t *rgb)
  {
    std::vector<double> fcb,fcr;
    up2(W,H,cb,fcb); up2(W,H,cr,fcr);
    auto clamp=[](double v) {return (uint8_t)std::max(0.0,std::min(255.0,std::floor(v+0.5)));};
    for(size_t i=0;i<(size_t)W*H;i++)
    {
      const double r=y[i]+fcr[i]/0.713;
      const double b=y[i]+fcb[i]/0.564;
      const double g=(y[i]-0.299*r-0.114*b)/0.587;
      rgb[3*i]=clamp(r); rgb[3*i+1]=clamp(g); rgb[3*i+2]=clamp(b);
    }
  }

  void synthesize(int W,int H,const std::vector<double> &coef,uint8_t *rgb)
  {
    const Planes pl(W,H);
    const int CW=W/2,CH=H/2;
    std::vector<double> y((size_t)W*H),cb((size_t)CW*CH),cr((size_t)CW*CH);
    inverse(coef.data()+pl.p[0].offset,W,H,128.0,y.data());
    inverse(coef.data()+pl.p[1].offset,CW,CH,0.0,cb.data());
    inverse(coef.data()+pl.p[2].offset,CW,CH,0.0,cr.data());
    planesToRgb(W,H,y,cb,cr,rgb);
  }

  namespace
  {
    /** Chambolle-Pock: min TV(x) subject to lo <= DCT(x - mean) <= hi. The DCT is orthonormal, so the projection on the constraint
     *  is the inverse DCT of the clipped DCT. */
    void tvBox(std::vector<double> &x,int w,int h,double mean,const std::vector<double> &lo,const std::vector<double> &hi,int iters)
    {
      const size_t n=(size_t)w*h;
      std::vector<double> xb(x),px(n,0.0),py(n,0.0),z(n),xn(n),c(n);
      const double tau=0.35,sig=0.35;
      for(int it=0;it<iters;it++)
      {
        for(int j=0;j<h;j++)
          for(int i=0;i<w;i++)
          {
            const size_t k=(size_t)j*w+i;
            const double gx=(i+1<w)?xb[k+1]-xb[k]:0.0,gy=(j+1<h)?xb[k+w]-xb[k]:0.0;
            double a=px[k]+sig*gx,b=py[k]+sig*gy;
            const double m=std::max(1.0,std::hypot(a,b));
            px[k]=a/m; py[k]=b/m;
          }
        for(int j=0;j<h;j++)
          for(int i=0;i<w;i++)
          {
            const size_t k=(size_t)j*w+i;
            double dx=(i==0)?px[k]:((i==w-1)?-px[k-1]:px[k]-px[k-1]);
            double dy=(j==0)?py[k]:((j==h-1)?-py[k-w]:py[k]-py[k-w]);
            z[k]=x[k]+tau*(dx+dy);
          }
        forward(z.data(),w,h,mean,c.data());
        for(size_t k=0;k<n;k++) c[k]=std::max(lo[k],std::min(hi[k],c[k]));
        inverse(c.data(),w,h,mean,xn.data());
        for(size_t k=0;k<n;k++) {xb[k]=2*xn[k]-x[k]; x[k]=xn[k];}
      }
    }
  }

  void smoothDecode(int W,int H,const std::vector<double> &center,const std::vector<double> &sd,double kappa,int iters,uint8_t *rgb)
  {
    const Planes geo(W,H);
    std::vector<double> pl[3];
    for(int k=0;k<3;k++)
    {
      const int w=geo.p[k].w,h=geo.p[k].h,off=geo.p[k].offset;
      const double mean=(k==0)?128.0:0.0;
      const size_t n=(size_t)w*h;
      std::vector<double> lo(n),hi(n);
      for(size_t i=0;i<n;i++) {lo[i]=center[off+i]-kappa*sd[off+i]; hi[i]=center[off+i]+kappa*sd[off+i];}
      pl[k].resize(n);
      inverse(center.data()+off,w,h,mean,pl[k].data());
      tvBox(pl[k],w,h,mean,lo,hi,iters);
    }
    planesToRgb(W,H,pl[0],pl[1],pl[2],rgb);
  }

  // tiles of 5x5 blocks: the receiver measures the variance of every (tile, frequency) group from what it has received
  namespace
  {
    struct TileTable
    {
      std::vector<int> key;
      int count;
      TileTable(int W,int H)
      {
        const Planes geo(W,H);
        const int CW=W/2,CH=H/2;
        key.resize((size_t)W*H+2*(size_t)CW*CH);
        const int bnx[3]={W/8,CW/8,CW/8};
        const int tnx[3]={(bnx[0]+4)/5,(bnx[1]+4)/5,(bnx[2]+4)/5};
        const int bny[3]={H/8,CH/8,CH/8};
        const int tny[3]={(bny[0]+4)/5,(bny[1]+4)/5,(bny[2]+4)/5};
        int off=0;
        for(int p=0;p<3;p++)
        {
          const int n=bnx[p]*bny[p];
          for(int b=0;b<n;b++)
          {
            const int by=b/bnx[p],bx=b%bnx[p];
            const int tile=off+(by/5)*tnx[p]+(bx/5);
            for(int uv=0;uv<64;uv++) key[geo.p[p].offset+b*64+uv]=tile*64+uv;
          }
          off+=tnx[p]*tny[p];
        }
        count=off*64;
      }
    };
    /** one table for each picture size that has been asked for (the receiver, the preview and the program may all be at it at once) */
    const TileTable &tiles(int W,int H)
    {
      static std::mutex m;
      static std::map<int,std::unique_ptr<TileTable>> t;
      std::lock_guard<std::mutex> lock(m);
      std::unique_ptr<TileTable> &p=t[W*4096+H];
      if(!p) p.reset(new TileTable(W,H));
      return *p;
    }
  }
  const std::vector<int> &tileKeys(int W,int H) {return tiles(W,H).key;}
  int numTileKeys(int W,int H) {return tiles(W,H).count;}
}
}
