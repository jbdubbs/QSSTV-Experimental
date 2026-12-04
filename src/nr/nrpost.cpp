#include "nrpost.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <vector>

namespace nr
{

namespace
{

/** OpenCV's BORDER_REFLECT_101: gfedcb|abcdefgh|gfedcba */
inline int reflect101(int p,int len)
{
  if(len==1) return 0;
  while(p<0 || p>=len) p=p<0?-p:2*len-2-p;
  return p;
}

/** cv::getGaussianKernel(ksize, sigma, CV_32F) with ksize = round(8 sigma + 1) | 1, as cv::GaussianBlur picks it for float pictures */
std::vector<float> gaussKernel(double sigma)
{
  const int n=((int)std::lrint(sigma*8+1))|1;
  std::vector<float> k(n);
  const double s2=-0.5/(sigma*sigma);
  double sum=0;
  for(int i=0;i<n;i++)
    {
      const double x=i-(n-1)*0.5;
      k[i]=(float)std::exp(s2*x*x); sum+=k[i];
    }
  sum=1.0/sum;
  for(int i=0;i<n;i++) k[i]=(float)(k[i]*sum);
  return k;
}

/** separable filter, rows then columns, BORDER_REFLECT_101 (cv::sepFilter2D / GaussianBlur / Sobel on a float plane) */
void sepFilter(const float *in,int w,int h,const std::vector<float> &kx,const std::vector<float> &ky,float *out)
{
  const int rx=(int)kx.size()/2,ry=(int)ky.size()/2;
  std::vector<float> tmp((size_t)w*h);
  for(int y=0;y<h;y++)
    {
      const float *s=in+(size_t)y*w;
      float *t=tmp.data()+(size_t)y*w;
      for(int x=0;x<w;x++)
        {
          float a=0;
          for(int k=-rx;k<=rx;k++) a+=kx[k+rx]*s[reflect101(x+k,w)];
          t[x]=a;
        }
    }
  for(int y=0;y<h;y++)
    {
      float *o=out+(size_t)y*w;
      for(int x=0;x<w;x++)
        {
          float a=0;
          for(int k=-ry;k<=ry;k++) a+=ky[k+ry]*tmp[(size_t)reflect101(y+k,h)*w+x];
          o[x]=a;
        }
    }
}

void gaussBlur(const float *in,int w,int h,double sigma,float *out)
{
  const std::vector<float> k=gaussKernel(sigma);
  sepFilter(in,w,h,k,k,out);
}

float median(std::vector<float> v)
{
  const size_t n=v.size();
  if(n==0) return 0;
  std::nth_element(v.begin(),v.begin()+n/2,v.end());
  const float hi=v[n/2];
  if(n&1) return hi;
  const float lo=*std::max_element(v.begin(),v.begin()+n/2);
  return 0.5f*(lo+hi);
}

/** cv::blur (normalized box filter, kw x kh, centered, BORDER_REFLECT_101); sums in double as OpenCV's for float pictures */
void boxBlur(const float *in,int w,int h,int kw,int kh,float *out)
{
  const int rx=kw/2,ry=kh/2;
  std::vector<double> tmp((size_t)w*h);
  for(int y=0;y<h;y++)
    {
      const float *s=in+(size_t)y*w;
      double *t=tmp.data()+(size_t)y*w;
      double sum=0;
      for(int k=-rx;k<=rx;k++) sum+=s[reflect101(k,w)];
      for(int x=0;x<w;x++)
        {
          t[x]=sum;
          sum+=(double)s[reflect101(x+rx+1,w)]-s[reflect101(x-rx,w)];
        }
    }
  const double scale=1.0/((double)kw*kh);
  std::vector<double> col(w,0.0);
  for(int k=-ry;k<=ry;k++)
    {
      const double *t=tmp.data()+(size_t)reflect101(k,h)*w;
      for(int x=0;x<w;x++) col[x]+=t[x];
    }
  for(int y=0;y<h;y++)
    {
      float *o=out+(size_t)y*w;
      const double *ta=tmp.data()+(size_t)reflect101(y+ry+1,h)*w,*tb=tmp.data()+(size_t)reflect101(y-ry,h)*w;
      for(int x=0;x<w;x++)
        {
          o[x]=(float)(col[x]*scale);
          col[x]+=ta[x]-tb[x];
        }
    }
}

inline float clip01(float v) {return v<0.0f?0.0f:(v>1.0f?1.0f:v);}

/** cv::cvtColor(RGB2GRAY) of the picture clipped to 0..1 */
void grayClipped(const float *in,size_t n,float *y)
{
  for(size_t i=0;i<n;i++) y[i]=clip01(in[i])*0.299f+clip01(in[n+i])*0.587f+clip01(in[2*n+i])*0.114f;
}

/** rows with any confidence above 0 (rows never received are all 0) */
std::vector<char> receivedRows(const float *conf,int w,int h)
{
  std::vector<char> r(h);
  for(int y=0;y<h;y++)
    {
      bool any=false;
      for(int x=0;x<w && !any;x++) any=conf[(size_t)y*w+x]>0;
      r[y]=any;
    }
  return r;
}

/** how much each pixel looks like part of a horizontal line artifact, faded out near the upright strokes of letters (postfill.line_evidence) */
void lineEvidence(const float *in,int w,int h,float *e)
{
  const size_t n=(size_t)w*h;
  std::vector<float> s(n),bl(n);
  std::fill(e,e+n,0.0f);
  for(int k=1;k<=2;k++)
    {
      for(int y=0;y<h;y++)
        {
          const int ya=std::max(y-k,0),yb=std::min(y+k,h-1);
          for(int x=0;x<w;x++)
            {
              float m=0;
              for(int c=0;c<3;c++)
                {
                  const float *p=in+c*n;
                  const float a=p[(size_t)ya*w+x],b=p[(size_t)yb*w+x],d=p[(size_t)y*w+x];
                  m+=std::max(std::fabs(d-(a+b)/2)-0.5f*std::fabs(a-b),0.0f);
                }
              s[(size_t)y*w+x]=m/3;
            }
        }
      boxBlur(s.data(),w,h,15,1,bl.data());
      for(size_t i=0;i<n;i++) e[i]=std::max(e[i],bl[i]);
    }
  for(size_t i=0;i<n;i++) e[i]=clip01((e[i]-0.02f)/0.04f);
  // text protection: density of strong horizontal luma gradients (|Sobel x| / 4 > 0.20) over 15 x 9
  std::vector<float> y(n),gx(n);
  grayClipped(in,n,y.data());
  sepFilter(y.data(),w,h,{-1,0,1},{1,2,1},gx.data());
  for(size_t i=0;i<n;i++) gx[i]=std::fabs(gx[i])/4>0.20f?1.0f:0.0f;
  boxBlur(gx.data(),w,h,15,9,bl.data());
  for(size_t i=0;i<n;i++) e[i]*=clip01(1-bl[i]/0.15f);
}

}

float fillFades(const float *in,const float *conf,int w,int h,float *out,const ParallelFor &par)
{
  const size_t n=(size_t)w*h;
  memcpy(out,in,3*n*sizeof(float));
  if(!conf || w<1 || h<1) return 0;
  const int reach=24,R=16;
  std::vector<float> ev(n),c(n),ref(n),wr(n),wt(n),t(n);
  lineEvidence(in,w,h,ev.data());
  // thin lines: the confidence along the row against the median of the same column in rows y-16..y-2 and y+2..y+16
  boxBlur(conf,w,h,15,1,c.data());
  const int bandRows=16,nb=(h+bandRows-1)/bandRows;
  auto body=[&](int bi)
  {
    std::vector<float> v(2*(R-1));
    for(int y=bi*bandRows;y<std::min(h,(bi+1)*bandRows);y++)
      for(int x=0;x<w;x++)
        {
          int j=0;
          for(int k=-R;k<=R;k++) if(k<-1 || k>1) v[j++]=c[(size_t)reflect101(y+k,h)*w+x];
          ref[(size_t)y*w+x]=median(v);
        }
  };
  if(par) par(nb,body);
  else for(int i=0;i<nb;i++) body(i);
  for(size_t i=0;i<n;i++)
    {
      const float ratio=c[i]/std::max(ref[i],1e-3f);
      t[i]=(c[i]<0.70f)?clip01((0.75f-ratio)/0.30f)*ev[i]:0.0f;
    }
  sepFilter(t.data(),w,h,gaussKernel(2.0),gaussKernel(0.7),wr.data());
  // deep fades: the confidence over 31 x 3 pixels, 0.35 -> 0, 0.12 -> 1
  boxBlur(conf,w,h,31,3,c.data());
  for(size_t i=0;i<n;i++) t[i]=clip01((0.35f-c[i])/0.23f);
  gaussBlur(t.data(),w,h,1.5,wt.data());
  for(size_t i=0;i<n;i++) wt[i]=std::max(wt[i],wr[i]);
  const std::vector<char> received=receivedRows(conf,w,h);
  for(int y=0;y<h;y++) if(!received[y]) std::fill(wt.begin()+(size_t)y*w,wt.begin()+(size_t)(y+1)*w,0.0f);
  // nearest trusted row above and below, per column
  std::vector<int> up(n),dn(n);
  for(int x=0;x<w;x++)
    {
      int last=-1;
      for(int y=0;y<h;y++) {if(wt[(size_t)y*w+x]<0.02f) last=y; up[(size_t)y*w+x]=last;}
      last=h;
      for(int y=h-1;y>=0;y--) {if(wt[(size_t)y*w+x]<0.02f) last=y; dn[(size_t)y*w+x]=last;}
    }
  std::vector<char> both(n);
  std::vector<float> fill(3*n),soft(3*n);
  float filled=0;
  for(int y=0;y<h;y++)
    for(int x=0;x<w;x++)
      {
        const size_t i=(size_t)y*w+x;
        const int a=up[i],b=dn[i];
        const bool ha=a>=0 && y-a<=reach,hb=b<h && b-y<=reach;
        both[i]=ha && hb && received[y];
        const double tt=(ha && hb)?(double)(y-a)/std::max(b-a,1):0.0;
        const int ra=std::min(std::max(a,0),h-1),rb=std::min(std::max(b,0),h-1);
        for(int k=0;k<3;k++) fill[k*n+i]=(float)((1-tt)*in[k*n+(size_t)ra*w+x]+tt*in[k*n+(size_t)rb*w+x]);
        if(both[i] && wt[i]>0.5f) filled++;
      }
  for(int k=0;k<3;k++) boxBlur(fill.data()+k*n,w,h,3,1,soft.data()+k*n);
  for(size_t i=0;i<n;i++)
    if(both[i])
      for(int k=0;k<3;k++) out[k*n+i]=wt[i]*soft[k*n+i]+(1-wt[i])*in[k*n+i];
  return filled/n;
}

float flatClean(const float *in,const float *conf,int w,int h,float *out,const ParallelFor &par)
{
  const size_t n=(size_t)w*h;
  memcpy(out,in,3*n*sizeof(float));
  if(!conf || w<1 || h<1) return 0;
  std::vector<float> y(n),y2(n),m(n),m2(n),c(n),t(n),wgt(n);
  grayClipped(in,n,y.data());
  for(size_t i=0;i<n;i++) y2[i]=y[i]*y[i];
  boxBlur(y.data(),w,h,7,7,m.data());
  boxBlur(y2.data(),w,h,7,7,m2.data());
  boxBlur(conf,w,h,31,9,c.data());
  for(size_t i=0;i<n;i++)
    {
      const float sd=std::sqrt(std::max(m2[i]-m[i]*m[i],0.0f));
      t[i]=clip01((0.07f-sd)/0.04f)*clip01((0.75f-c[i])/0.40f);
    }
  gaussBlur(t.data(),w,h,2.0,wgt.data());
  const std::vector<char> received=receivedRows(conf,w,h);
  for(int yy=0;yy<h;yy++) if(!received[yy]) std::fill(wgt.begin()+(size_t)yy*w,wgt.begin()+(size_t)(yy+1)*w,0.0f);
  std::vector<float> b(3*n);
  bilateral(in,w,h,8.0f,0.25f,b.data(),par,wgt.data());
  float cleaned=0;
  for(size_t i=0;i<n;i++)
    {
      for(int k=0;k<3;k++) out[k*n+i]=wgt[i]*b[k*n+i]+(1-wgt[i])*in[k*n+i];
      cleaned+=wgt[i]>0.5f;
    }
  return cleaned/n;
}

float neutralFix(const float *in,const float *rx,int w,int h,float *out)
{
  const size_t n=(size_t)w*h;
  memcpy(out,in,3*n*sizeof(float));
  if(!rx || w<1 || h<1) return 0;
  const float n0=0.03f,n1=0.07f,k0=0.02f,k1=0.06f,y0=0.75f,y1=0.85f;
  std::vector<float> cbo(n),cro(n),cbx(n),crx(n),yo(n),lbo(n),lro(n),lbx(n),lrx(n),lyo(n);
  for(size_t i=0;i<n;i++)
    {
      float Y=in[i]*0.299f+in[n+i]*0.587f+in[2*n+i]*0.114f;
      yo[i]=Y; cbo[i]=(in[2*n+i]-Y)*0.564f; cro[i]=(in[i]-Y)*0.713f;
      Y=rx[i]*0.299f+rx[n+i]*0.587f+rx[2*n+i]*0.114f;
      cbx[i]=(rx[2*n+i]-Y)*0.564f; crx[i]=(rx[i]-Y)*0.713f;
    }
  boxBlur(cbo.data(),w,h,61,61,lbo.data()); boxBlur(cro.data(),w,h,61,61,lro.data());
  boxBlur(cbx.data(),w,h,61,61,lbx.data()); boxBlur(crx.data(),w,h,61,61,lrx.data());
  boxBlur(yo.data(),w,h,9,9,lyo.data());
  float fixed=0;
  for(size_t i=0;i<n;i++)
    {
      const float no=std::sqrt(lbo[i]*lbo[i]+lro[i]*lro[i]),nx=std::sqrt(lbx[i]*lbx[i]+lrx[i]*lrx[i]);
      const float wt=clip01((n1-no)/(n1-n0))*clip01((n1-nx)/(n1-n0))*clip01((lyo[i]-y0)/(y1-y0));
      if(wt<=0.0f) continue;
      fixed+=wt>0.5f;
      float cb=cbo[i]+wt*(lbx[i]-lbo[i]),cr=cro[i]+wt*(lrx[i]-lro[i]);
      const float c=std::sqrt(cb*cb+cr*cr),keep=1-wt*(1-clip01((c-k0)/(k1-k0)));
      cb*=keep; cr*=keep;
      const float dB=(cb-cbo[i])/0.564f,dR=(cr-cro[i])/0.713f,dG=-(0.299f*dR+0.114f*dB)/0.587f;
      out[i]=clip01(in[i]+dR); out[n+i]=clip01(in[n+i]+dG); out[2*n+i]=clip01(in[2*n+i]+dB);
    }
  return fixed/n;
}

void bilateral(const float *in,int w,int h,float sigmaSpace,float sigmaColor,float *out,const ParallelFor &par,const float *mask)
{
  const size_t n=(size_t)w*h;
  const float *pl[3]={in,in+n,in+2*n};
  const float mn=*std::min_element(in,in+3*n),mx=*std::max_element(in,in+3*n);
  if(std::fabs((double)mn-mx)<FLT_EPSILON) {memcpy(out,in,3*n*sizeof(float)); return;}
  const double gc=-0.5/((double)sigmaColor*sigmaColor),gs=-0.5/((double)sigmaSpace*sigmaSpace);
  const int radius=std::max(1,(int)std::lrint(sigmaSpace*1.5));
  // the color weight table of OpenCV: 4096 bins per channel over the value range of the picture, linear interpolation
  const int bins=4096*3;
  const float len=(float)((double)(mx-mn)*3);
  const float scale=bins/len;
  std::vector<float> lut(bins+2);
  float last=1.0f;
  for(int i=0;i<bins+2;i++)
    {
      if(last>0.0f) {const double v=i/scale; lut[i]=(float)std::exp(v*v*gc); last=lut[i];}
      else lut[i]=0.0f;
    }
  std::vector<int> dy,dx; std::vector<float> sw;
  for(int i=-radius;i<=radius;i++)
    for(int j=-radius;j<=radius;j++)
      {
        const double r=std::sqrt((double)i*i+(double)j*j);
        if(r>radius || (i==0 && j==0)) continue;
        dy.push_back(i); dx.push_back(j); sw.push_back((float)std::exp(r*r*gs));
      }
  const int maxk=(int)sw.size();
  const int bandRows=16,nb=(h+bandRows-1)/bandRows;
  auto body=[&](int bi)
  {
    std::vector<int> xo((size_t)w*maxk);           // reflected column of every pixel and offset
    for(int x=0;x<w;x++)
      for(int k=0;k<maxk;k++) xo[(size_t)x*maxk+k]=reflect101(x+dx[k],w);
    std::vector<int> yrow(maxk);
    for(int y=bi*bandRows;y<std::min(h,(bi+1)*bandRows);y++)
      {
        for(int k=0;k<maxk;k++) yrow[k]=reflect101(y+dy[k],h)*w;
        for(int x=0;x<w;x++)
          {
            const size_t i0=(size_t)y*w+x;
            const float r0=pl[0][i0],g0=pl[1][i0],b0=pl[2][i0];
            if(mask && !(mask[i0]>0.0f)) {out[i0]=r0; out[n+i0]=g0; out[2*n+i0]=b0; continue;}
            float sr=r0,sg=g0,sb=b0,ws=1.0f;          // the center pixel, weight 1
            const int *xk=&xo[(size_t)x*maxk];
            for(int k=0;k<maxk;k++)
              {
                const size_t j=(size_t)yrow[k]+xk[k];
                const float r=pl[0][j],g=pl[1][j],b=pl[2][j];
                float alpha=(std::fabs(r-r0)+std::fabs(g-g0)+std::fabs(b-b0))*scale;
                const int idx=(int)std::floor(alpha);
                alpha-=idx;
                const float wt=sw[k]*(lut[idx]+alpha*(lut[idx+1]-lut[idx]));
                sr+=r*wt; sg+=g*wt; sb+=b*wt; ws+=wt;
              }
            ws=1.0f/ws;
            out[i0]=sr*ws; out[n+i0]=sg*ws; out[2*n+i0]=sb*ws;
          }
      }
  };
  if(par) par(nb,body);
  else for(int i=0;i<nb;i++) body(i);
}

void edgeGate(const float *in,int w,int h,float *gate)
{
  const size_t n=(size_t)w*h;
  std::vector<float> y(n),ys(n),gx(n),gy(n),mag(n),t1(n),jxx(n),jyy(n),jxy(n);
  for(size_t i=0;i<n;i++) y[i]=0.299f*in[i]+0.587f*in[n+i]+0.114f*in[2*n+i];
  gaussBlur(y.data(),w,h,0.8,ys.data());
  const std::vector<float> d={-1,0,1},s={1,2,1};
  sepFilter(ys.data(),w,h,d,s,gx.data());              // cv::Sobel dx: derivative along x, smoothing along y
  sepFilter(ys.data(),w,h,s,d,gy.data());
  for(size_t i=0;i<n;i++) {gx[i]/=8; gy[i]/=8; mag[i]=std::sqrt(gx[i]*gx[i]+gy[i]*gy[i]);}
  for(size_t i=0;i<n;i++) t1[i]=gx[i]*gx[i];
  gaussBlur(t1.data(),w,h,1.5,jxx.data());
  for(size_t i=0;i<n;i++) t1[i]=gy[i]*gy[i];
  gaussBlur(t1.data(),w,h,1.5,jyy.data());
  for(size_t i=0;i<n;i++) t1[i]=gx[i]*gy[i];
  gaussBlur(t1.data(),w,h,1.5,jxy.data());
  const float nf=std::max(median(mag),0.015f/3.0f);   // the noise floor of this picture
  std::vector<uint8_t> weak(n),strong(n);
  for(size_t i=0;i<n;i++)
    {
      const float tr=jxx[i]+jyy[i],dt=std::sqrt((jxx[i]-jyy[i])*(jxx[i]-jyy[i])+4*jxy[i]*jxy[i]);
      const float q=dt/(tr+1e-9f),coh=q*q;               // 1 = one orientation (an edge), about 0 = no orientation (noise)
      weak[i]=mag[i]>3.0f*nf && coh>0.35f;
      strong[i]=mag[i]>6.0f*nf && coh>0.55f;
    }
  // 8-connected pieces of the weak edge pixels; keep a piece that has a strong pixel and at least 20 pixels
  std::vector<int> lab(n,-1),stack;
  std::vector<uint8_t> keep(n,0);
  std::vector<size_t> piece;
  for(size_t i0=0;i0<n;i0++)
    {
      if(!weak[i0] || lab[i0]>=0) continue;
      piece.clear(); bool hasStrong=false;
      stack.assign(1,(int)i0); lab[i0]=1;
      while(!stack.empty())
        {
          const int i=stack.back(); stack.pop_back();
          piece.push_back(i); hasStrong|=strong[i]!=0;
          const int py=i/w,px=i%w;
          for(int ddy=-1;ddy<=1;ddy++)
            for(int ddx=-1;ddx<=1;ddx++)
              {
                const int qy=py+ddy,qx=px+ddx;
                if(qy<0 || qy>=h || qx<0 || qx>=w) continue;
                const size_t q=(size_t)qy*w+qx;
                if(weak[q] && lab[q]<0) {lab[q]=1; stack.push_back((int)q);}
              }
        }
      if(hasStrong && piece.size()>=20) for(size_t i:piece) keep[i]=1;
    }
  // dilate with OpenCV's 5 x 5 ellipse (rows 0 and 4: center pixel only), then soften
  for(int yy=0;yy<h;yy++)
    for(int xx=0;xx<w;xx++)
      {
        uint8_t v=0;
        for(int ddy=-2;ddy<=2 && !v;ddy++)
          {
            const int qy=yy+ddy;
            if(qy<0 || qy>=h) continue;
            const int rx=(ddy==-2 || ddy==2)?0:2;
            for(int ddx=-rx;ddx<=rx;ddx++)
              {
                const int qx=xx+ddx;
                if(qx>=0 && qx<w && keep[(size_t)qy*w+qx]) {v=1; break;}
              }
          }
        t1[(size_t)yy*w+xx]=v;
      }
  gaussBlur(t1.data(),w,h,0.8,gate);
}

bool Pipeline::load(const uint8_t *first,size_t firstSize,const uint8_t *corr,size_t corrSize,std::string *err)
{
  if(!net.load(first,firstSize,err)) return false;
  return corrNet.load(corr,corrSize,err);
}

void Pipeline::run(const float *in,const float *conf,int w,int h,float *out,const ParallelFor &par,const Steps &steps) const
{
  const size_t n=(size_t)w*h;
  if(!isLoaded() || w<4 || h<4) {memcpy(out,in,3*n*sizeof(float)); return;}
  const float sigma=noiseLevel(in,w,h);
  std::vector<float> a(3*n),b,d(3*n);
  net.run(in,conf,w,h,sigma,a.data(),par);
  for(float &v:a) v=v<0.0f?0.0f:(v>1.0f?1.0f:v);
  if(steps.bilateral) {b.resize(3*n); bilateral(a.data(),w,h,bilateralSpace,bilateralColor,b.data(),par);}
  else b.swap(a);
  if(steps.correction)
    {
      std::vector<float> c(3*n),g(n);
      edgeGate(b.data(),w,h,g.data());
      corrNet.run(b.data(),w,h,sigma,c.data(),par);       // the noise level of the received picture, as in training
      for(int k=0;k<3;k++)
        for(size_t i=0;i<n;i++)
          {
            const float v=b[k*n+i]+g[i]*(c[k*n+i]-b[k*n+i]);
            d[k*n+i]=v<0.0f?0.0f:(v>1.0f?1.0f:v);
          }
    }
  else d=b;
  // d holds the picture so far; each step below writes into out and the result goes back to d
  if(conf && steps.fill) {fillFades(d.data(),conf,w,h,out,par); d.assign(out,out+3*n);}
  if(conf && steps.flatClean) {flatClean(d.data(),conf,w,h,out,par); d.assign(out,out+3*n);}
  if(steps.neutral) neutralFix(d.data(),in,w,h,out);
  else memcpy(out,d.data(),3*n*sizeof(float));
}

}
