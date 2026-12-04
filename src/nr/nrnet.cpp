#include "nrnet.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace nr
{

namespace
{

/** a feature map with a border of one zero pixel, so a 3 x 3 convolution has no edge cases */
struct Map
{
  int ch=0,h=0,w=0,stride=0,plane=0;
  std::vector<float> d;
  void init(int channels,int rows,int cols)
  {
    ch=channels; h=rows; w=cols; stride=cols+2; plane=(rows+2)*stride;
    d.assign((size_t)ch*plane,0.0f);
  }
  float *row(int c,int y) {return d.data()+(size_t)c*plane+(size_t)(y+1)*stride+1;}
  const float *row(int c,int y) const {return d.data()+(size_t)c*plane+(size_t)(y+1)*stride+1;}
};

/** the two inputs of a convolution (the second is the skip connection of the U-Net; its channels come after those of the first) */
struct Src
{
  const Map *m[2]={0,0};
};

const int OB=4;   // output channels computed together, so that every input value loaded is used 4 * 3 times

/**
  3 x 3 convolution, zero padding of 1, stride 1 or 2, optional ReLU. out has the size of the result.
  w is [cout][cin][3][3] with cin = channels of m[0] then m[1].
*/
void conv(const Src &s,const std::vector<float> &w,const std::vector<float> &bias,int cout,int stride,bool relu,Map &out)
{
  const int cin0=s.m[0]->ch,cin1=s.m[1]?s.m[1]->ch:0,cin=cin0+cin1;
  const int ih=s.m[0]->h,iw=s.m[0]->w;
  const int oh=stride==1?ih:(ih+1)/2,ow=stride==1?iw:(iw+1)/2;
  out.init(cout,oh,ow);
  std::vector<float> acc((size_t)OB*ow);
  for(int co0=0;co0<cout;co0+=OB)
    {
      const int nb=std::min(OB,cout-co0);
      for(int y=0;y<oh;y++)
        {
          for(int j=0;j<nb;j++)
            {
              float *a=acc.data()+(size_t)j*ow;
              const float bv=bias[co0+j];
              for(int x=0;x<ow;x++) a[x]=bv;
            }
          for(int ci=0;ci<cin;ci++)
            {
              const Map *m=ci<cin0?s.m[0]:s.m[1];
              const int cm=ci<cin0?ci:ci-cin0;
              for(int ky=0;ky<3;ky++)
                {
                  const int iy=y*stride+ky-1;       // row of the input, -1 and ih are the zero border
                  const float *r=m->row(cm,iy)-1;   // r[x] is the input pixel x-1
                  if(nb==OB && stride==1)
                    {
                      const float *w0=&w[(((size_t)(co0+0)*cin+ci)*3+ky)*3];
                      const float *w1=&w[(((size_t)(co0+1)*cin+ci)*3+ky)*3];
                      const float *w2=&w[(((size_t)(co0+2)*cin+ci)*3+ky)*3];
                      const float *w3=&w[(((size_t)(co0+3)*cin+ci)*3+ky)*3];
                      float *a0=acc.data(),*a1=a0+ow,*a2=a1+ow,*a3=a2+ow;
                      for(int x=0;x<ow;x++)
                        {
                          const float p0=r[x],p1=r[x+1],p2=r[x+2];
                          a0[x]+=w0[0]*p0+w0[1]*p1+w0[2]*p2;
                          a1[x]+=w1[0]*p0+w1[1]*p1+w1[2]*p2;
                          a2[x]+=w2[0]*p0+w2[1]*p1+w2[2]*p2;
                          a3[x]+=w3[0]*p0+w3[1]*p1+w3[2]*p2;
                        }
                    }
                  else
                    {
                      for(int j=0;j<nb;j++)
                        {
                          const float *wk=&w[(((size_t)(co0+j)*cin+ci)*3+ky)*3];
                          float *a=acc.data()+(size_t)j*ow;
                          if(stride==1)
                            for(int x=0;x<ow;x++) a[x]+=wk[0]*r[x]+wk[1]*r[x+1]+wk[2]*r[x+2];
                          else
                            for(int x=0;x<ow;x++) a[x]+=wk[0]*r[2*x]+wk[1]*r[2*x+1]+wk[2]*r[2*x+2];
                        }
                    }
                }
            }
          for(int j=0;j<nb;j++)
            {
              const float *a=acc.data()+(size_t)j*ow;
              float *o=out.row(co0+j,y);
              if(relu) for(int x=0;x<ow;x++) o[x]=a[x]>0.0f?a[x]:0.0f;
              else for(int x=0;x<ow;x++) o[x]=a[x];
            }
        }
    }
}

/** nearest neighbor upsampling to rows x cols (the size of the map it will be joined with) */
void upsample(const Map &in,int rows,int cols,Map &out)
{
  out.init(in.ch,rows,cols);
  for(int c=0;c<in.ch;c++)
    for(int y=0;y<rows;y++)
      {
        const float *s=in.row(c,y>>1);
        float *o=out.row(c,y);
        for(int x=0;x<cols;x++) o[x]=s[x>>1];
      }
}

float medianOf(std::vector<float> &v)
{
  const size_t n=v.size();
  if(n==0) return 0;
  std::nth_element(v.begin(),v.begin()+n/2,v.end());
  float hi=v[n/2];
  if(n&1) return hi;
  float lo=*std::max_element(v.begin(),v.begin()+n/2);
  return 0.5f*(lo+hi);
}

}

bool Net::load(const uint8_t *data,size_t size,std::string *err)
{
  loaded=false;
  auto fail=[&](const char *m){if(err) *err=m; return false;};
  if(size<20 || memcmp(data,"QNR1",4)!=0) return fail("not a noise reduction weight file");
  uint32_t v[4];
  memcpy(v,data+4,16);                     // the file is little endian, so are all the platforms we build for
  if(v[0]!=1 && v[0]!=2) return fail("unknown weight file version");
  nin=v[0]==2?5:4;
  for(int i=0;i<3;i++)
    {
      if(v[1+i]<1 || v[1+i]>256) return fail("bad layer width");
      c[i]=(int)v[1+i];
    }
  const int io[NCONV][2]={{nin,c[0]},{c[0],c[0]},{c[0],c[1]},{c[1],c[1]},{c[1],c[2]},{c[2],c[2]},{c[2],c[2]},{c[2]+c[1],c[1]},{c[1]+c[0],c[0]},{c[0],3}};
  size_t need=20;
  for(int i=0;i<NCONV;i++) need+=4*((size_t)io[i][0]*io[i][1]*9+io[i][1]);
  if(size!=need) return fail("weight file has the wrong size");
  const uint8_t *p=data+20;
  for(int i=0;i<NCONV;i++)
    {
      L[i].cin=io[i][0]; L[i].cout=io[i][1];
      L[i].w.resize((size_t)L[i].cin*L[i].cout*9); memcpy(L[i].w.data(),p,L[i].w.size()*4); p+=L[i].w.size()*4;
      L[i].b.resize(L[i].cout); memcpy(L[i].b.data(),p,L[i].b.size()*4); p+=L[i].b.size()*4;
    }
  loaded=true;
  return true;
}

/**
  rows r0..r1 of the (padded) picture, all columns; in/out are the whole picture. The band is computed from rows r0-HALO..r1+HALO of the
  input (as many as the picture has), so that its own rows do not see the artificial edge the band has otherwise. r0 is a multiple of 4,
  so the stride-2 layers see the same grid as in the whole picture.
*/
static const int HALO=32;

void Net::runBand(const float *in,const float *conf,int w,int h,float sigma,float *out,int r0,int r1) const
{
  const int a0=std::max(0,r0-HALO),a1=std::min(h,r1+HALO);   // rows of the input that are used
  const int bh=a1-a0;
  Map x;
  x.init(nin,bh,w);
  for(int c=0;c<3;c++)
    for(int y=0;y<bh;y++) memcpy(x.row(c,y),in+((size_t)c*h+a0+y)*w,w*4);
  for(int y=0;y<bh;y++) std::fill(x.row(3,y),x.row(3,y)+w,sigma);
  if(nin==5)
    for(int y=0;y<bh;y++)
      {
        if(conf) memcpy(x.row(4,y),conf+(size_t)(a0+y)*w,w*4);
        else std::fill(x.row(4,y),x.row(4,y)+w,1.0f);
      }
  Map e0a,e0,d1a,d1,d2a,d2b,d2,up2,u1,up1,u0a,u0;
  Src s;
  s.m[0]=&x;   conv(s,L[0].w,L[0].b,c[0],1,true,e0a);
  s.m[0]=&e0a; conv(s,L[1].w,L[1].b,c[0],1,true,e0);
  s.m[0]=&e0;  conv(s,L[2].w,L[2].b,c[1],2,true,d1a);
  s.m[0]=&d1a; conv(s,L[3].w,L[3].b,c[1],1,true,d1);
  s.m[0]=&d1;  conv(s,L[4].w,L[4].b,c[2],2,true,d2a);
  s.m[0]=&d2a; conv(s,L[5].w,L[5].b,c[2],1,true,d2b);
  s.m[0]=&d2b; conv(s,L[6].w,L[6].b,c[2],1,true,d2);
  upsample(d2,d1.h,d1.w,up2);
  s.m[0]=&up2; s.m[1]=&d1; conv(s,L[7].w,L[7].b,c[1],1,true,u1);
  upsample(u1,e0.h,e0.w,up1);
  s.m[0]=&up1; s.m[1]=&e0; conv(s,L[8].w,L[8].b,c[0],1,true,u0a);
  s.m[0]=&u0a; s.m[1]=0;   conv(s,L[9].w,L[9].b,3,1,false,u0);
  for(int c3=0;c3<3;c3++)
    for(int y=r0;y<r1;y++)
      {
        const float *res=u0.row(c3,y-a0);
        const float *src=in+((size_t)c3*h+y)*w;
        float *o=out+((size_t)c3*h+y)*w;
        for(int xx=0;xx<w;xx++) o[xx]=src[xx]+res[xx];
      }
}

void Net::run(const float *in,const float *conf,int w,int h,float sigma,float *out,const ParallelFor &par,int bandRows) const
{
  if(!loaded || w<4 || h<4) {memcpy(out,in,(size_t)3*w*h*4); return;}
  if(nin!=5) conf=nullptr;
  // pad right and bottom to a multiple of 4 by mirroring (without repeating the edge), as torch's reflect padding does
  const int pw=(w+3)&~3,ph=(h+3)&~3;
  std::vector<float> pin,pout,pconf;
  const float *src=in,*cf=conf; float *dst=out;
  if(pw!=w || ph!=h)
    {
      pin.resize((size_t)3*pw*ph); pout.resize((size_t)3*pw*ph);
      if(conf) pconf.resize((size_t)pw*ph);
      for(int y=0;y<ph;y++)
        {
          const int sy=y<h?y:h-2-(y-h);
          for(int x=0;x<pw;x++)
            {
              const int sx=x<w?x:w-2-(x-w);
              for(int c3=0;c3<3;c3++) pin[((size_t)c3*ph+y)*pw+x]=in[((size_t)c3*h+sy)*w+sx];
              if(conf) pconf[(size_t)y*pw+x]=conf[(size_t)sy*w+sx];
            }
        }
      src=pin.data(); dst=pout.data(); if(conf) cf=pconf.data();
    }
  bandRows=std::max(8,bandRows&~3);
  const int nb=(ph+bandRows-1)/bandRows;
  auto body=[&](int i)
  {
    const int r0=i*bandRows,r1=std::min(ph,r0+bandRows);
    runBand(src,cf,pw,ph,sigma,dst,r0,r1);
  };
  if(par) par(nb,body);
  else for(int i=0;i<nb;i++) body(i);
  if(dst!=out)
    for(int c3=0;c3<3;c3++)
      for(int y=0;y<h;y++) memcpy(out+((size_t)c3*h+y)*w,dst+((size_t)c3*ph+y)*pw,w*4);
}

float noiseLevel(const float *in,int w,int h)
{
  if(w<1 || h<2) return 0;
  const size_t n=(size_t)w*h;
  std::vector<float> y(n),cr(n),cb(n);
  for(size_t i=0;i<n;i++)
    {
      const float r=in[i],g=in[n+i],b=in[2*n+i];
      const float Y=0.299f*r+0.587f*g+0.114f*b;      // the same conversion as OpenCV's RGB2YCrCb, which the model was trained with
      y[i]=Y; cr[i]=(r-Y)*0.713f+0.5f; cb[i]=(b-Y)*0.564f+0.5f;
    }
  const std::vector<float> *pl[3]={&y,&cr,&cb};
  double sum=0;
  std::vector<float> d((size_t)w*(h-1));
  for(int k=0;k<3;k++)
    {
      const float *p=pl[k]->data();
      for(size_t i=0;i<d.size();i++) d[i]=std::fabs(p[i+w]-p[i]);
      sum+=medianOf(d)/0.6745/std::sqrt(2.0);
    }
  return (float)(sum/3);
}

}
