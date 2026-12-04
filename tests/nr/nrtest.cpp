// Golden and consistency test of the noise reduction (src/nr/nrnet.cpp, nrpost.cpp), pure C++ (no Qt).
//   nrtest weights.bin golden_dir corr.bin
// 1. the weights load
// 2. for each golden pair (made by tools/nr/export_weights.py from the PyTorch model): the C++ result equals the PyTorch one (max error 1e-4)
//    and noiseLevel() equals the sigma the model was given
// 3. the result does not depend on how the picture is cut into bands (bit for bit) or on the number of threads
// 4. a clean flat picture comes out flat, a size that is no multiple of 4 works
// 5. the chain after the first network (tools/nr/export_golden.py wrote the Python results of every stage): the bilateral filter equals
//    OpenCV's, the edge gate equals tools/nr/gate2.py (pixels near a threshold may flip: at most 1 % differ), the whole chain equals
//    tools/nr/pipeline.py (mean error under 2e-4, 99.5 % of the values within 2e-3), and does not depend on the threads
// 6. timing of a 320 x 256 and an 800 x 616 picture, first network and whole chain, printed
// With a first network that takes the receiver's confidence map (weight file version 2, issue #218) the golden pairs carry the map
// (<golden>.conf): the network and the chain get it; a map of all 1 gives the same picture as no map, and the map changes the result;
// the chain then also fills the deep fades (fillFades, part of pipeline.py), not with a map of all 1 and not in rows never received.
// 7. the stages after the chain on a crop of a real faded picture (tools/nr/export_post_golden.py, golden p160x128): fillFades, flatClean and
//    neutralFix each equal tools/nr/postfill.py from the Python input of that stage (mean error under 2e-4, 99.5 % within 2e-3), and each
//    changes the picture; flatClean changes nothing with a map of all 1 or in rows never received; neutralFix takes a pink tint out of white
//    that was received neutral and leaves a red area and a clear pink that was received pink alone.
#include "nrnet.h"
#include "nrpost.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <thread>
#include <vector>

static int fails=0;
static void check(const char *name,bool ok,const char *extra=""){printf("  %s %s %s\n",ok?"ok  ":"FAIL",name,extra);if(!ok)fails++;}
static std::vector<uint8_t> readFile(const std::string &fn)
{
  std::ifstream f(fn,std::ios::binary);
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)),std::istreambuf_iterator<char>());
}
static nr::ParallelFor threads(int n)
{
  return [n](int count,const std::function<void(int)> &body)
  {
    std::vector<std::thread> t;
    for(int k=0;k<n;k++) t.emplace_back([=,&body]{for(int i=k;i<count;i+=n) body(i);});
    for(auto &x:t) x.join();
  };
}

int main(int argc,char **argv)
{
  if(argc<4){printf("usage: nrtest weights.bin golden_dir corr.bin\n");return 2;}
  nr::Net net;
  auto wb=readFile(argv[1]);
  std::string err;
  check("weights load",net.load(wb.data(),wb.size(),&err),err.c_str());
  if(!net.isLoaded()) return 1;
  auto cb=readFile(argv[3]);
  nr::Pipeline chain;
  check("both weight files load into the chain",chain.load(wb.data(),wb.size(),cb.data(),cb.size(),&err),err.c_str());
  nr::Net bad; std::vector<uint8_t> trunc(wb.begin(),wb.begin()+1000);
  check("a truncated weight file is refused",!bad.load(trunc.data(),trunc.size(),&err));

  const char *golden[]={"g120x96","g117x93"};
  for(const char *g:golden)
    {
      const std::string base=std::string(argv[2])+"/"+g;
      int w,h; float sigma;
      FILE *t=fopen((base+".txt").c_str(),"r");
      if(!t||fscanf(t,"%d %d %f",&w,&h,&sigma)!=3){check("golden description",false,g);continue;}
      fclose(t);
      auto rgb=readFile(base+".rgb"); auto outb=readFile(base+".out");
      std::vector<float> in((size_t)3*w*h),want((size_t)3*w*h),got((size_t)3*w*h);
      for(int c=0;c<3;c++)
        for(int i=0;i<w*h;i++) in[(size_t)c*w*h+i]=rgb[(size_t)i*3+c]/255.0f;           // golden files are interleaved
      std::vector<float> conf;                       // the confidence map, if the golden pair has one
      {
        auto cf=readFile(base+".conf");
        if(cf.size()==(size_t)w*h) {conf.resize(cf.size()); for(size_t i=0;i<cf.size();i++) conf[i]=cf[i]/255.0f;}
      }
      const float *cp=conf.empty()?nullptr:conf.data();
      if(net.takesConfidence()) check("the golden pair has a confidence map",cp!=nullptr,g);
      const float *o=(const float*)outb.data();
      for(int c=0;c<3;c++)
        for(int i=0;i<w*h;i++) want[(size_t)c*w*h+i]=o[(size_t)i*3+c];
      char msg[100];
      float s=nr::noiseLevel(in.data(),w,h);
      snprintf(msg,sizeof msg,"%s: C++ %.6f, numpy %.6f",g,s,sigma);
      check("noise level equals the Python one",std::fabs(s-sigma)<1e-4*std::max(1.0f,sigma)*10,msg);
      net.run(in.data(),cp,w,h,sigma,got.data());
      double mx=0; for(size_t i=0;i<got.size();i++) mx=std::max(mx,(double)std::fabs(got[i]-want[i]));
      snprintf(msg,sizeof msg,"%s: max error %.2e",g,mx);
      check("result equals the PyTorch result",mx<1e-4,msg);
      std::vector<float> a((size_t)3*w*h),b((size_t)3*w*h);
      net.run(in.data(),cp,w,h,sigma,a.data(),nr::ParallelFor(),8);      // bands of 8 rows
      net.run(in.data(),cp,w,h,sigma,b.data(),threads(3),1000);          // one band
      check("bands of 8 rows give the same picture as one band",memcmp(a.data(),b.data(),a.size()*4)==0);
      net.run(in.data(),cp,w,h,sigma,b.data(),threads(4),16);
      check("threads give the same picture",memcmp(a.data(),b.data(),a.size()*4)==0);
      if(net.takesConfidence())
        {
          std::vector<float> ones((size_t)w*h,1.0f),c1((size_t)3*w*h),c0((size_t)3*w*h);
          net.run(in.data(),ones.data(),w,h,sigma,c1.data());
          net.run(in.data(),nullptr,w,h,sigma,c0.data());
          check("a map of all 1 gives the same picture as no map",memcmp(c1.data(),c0.data(),c1.size()*4)==0);
          double d=0; for(size_t i=0;i<c0.size();i++) d=std::max(d,(double)std::fabs(c0[i]-got[i]));
          snprintf(msg,sizeof msg,"%s: max change %.3f",g,d);
          check("the confidence map changes the result",d>1e-3,msg);
        }
      // the stages after the first network, each from the Python input of that stage
      const size_t n=(size_t)w*h;
      auto planar=[&](const std::vector<uint8_t> &f,int ch)
      {
        std::vector<float> v((size_t)ch*n);
        const float *q=(const float*)f.data();
        for(int c=0;c<ch;c++)
          for(size_t i=0;i<n;i++) v[c*n+i]=q[i*ch+c];
        return v;
      };
      auto bilP=planar(readFile(base+".bil"),3),gateP=planar(readFile(base+".gate"),1),finP=planar(readFile(base+".final"),3);
      std::vector<float> aclip=want; for(float &v:aclip) v=v<0?0:(v>1?1:v);
      std::vector<float> bil(3*n),gate(n),fin(3*n),fin2(3*n);
      nr::bilateral(aclip.data(),w,h,nr::Pipeline::bilateralSpace,nr::Pipeline::bilateralColor,bil.data());
      mx=0; for(size_t i=0;i<bil.size();i++) mx=std::max(mx,(double)std::fabs(bil[i]-bilP[i]));
      snprintf(msg,sizeof msg,"%s: max error %.2e",g,mx);
      check("bilateral filter equals OpenCV",mx<2e-4,msg);
      nr::edgeGate(bilP.data(),w,h,gate.data());
      size_t diff=0; for(size_t i=0;i<n;i++) diff+=std::fabs(gate[i]-gateP[i])>0.01f;
      double open=0; for(size_t i=0;i<n;i++) open+=gateP[i];
      snprintf(msg,sizeof msg,"%s: %.2f %% of the pixels differ, gate open %.1f %%",g,100.0*diff/n,100*open/n);
      check("edge gate equals gate2.py",diff<=n/100,msg);
      chain.run(in.data(),cp,w,h,fin.data());
      double sum=0; size_t far=0; mx=0;
      for(size_t i=0;i<fin.size();i++) {const double e=std::fabs(fin[i]-finP[i]); sum+=e; far+=e>2e-3; mx=std::max(mx,e);}
      snprintf(msg,sizeof msg,"%s: mean error %.2e, %.2f %% over 2e-3, max %.3f",g,sum/fin.size(),100.0*far/fin.size(),mx);
      check("whole chain equals pipeline.py",sum/fin.size()<2e-4 && far*200<=fin.size(),msg);
      chain.run(in.data(),cp,w,h,fin2.data(),threads(3));
      check("the chain on threads gives the same picture",memcmp(fin.data(),fin2.data(),fin.size()*4)==0);
      {
        // the steps of the chain (the Receive tab's (exp) boxes): all off = the first network alone, each one off changes the picture
        nr::Steps none; none.bilateral=none.correction=none.fill=none.flatClean=none.neutral=false;
        chain.run(in.data(),cp,w,h,fin2.data(),nr::ParallelFor(),none);
        double e=0; for(size_t i=0;i<fin2.size();i++) e=std::max(e,(double)std::fabs(fin2[i]-aclip[i]));
        snprintf(msg,sizeof msg,"%s: max error %.2e",g,e);
        check("all steps off: the first network alone",e<1e-4,msg);
        chain.run(in.data(),cp,w,h,fin2.data(),nr::ParallelFor(),nr::Steps());
        check("all steps on is the default",memcmp(fin.data(),fin2.data(),fin.size()*4)==0);
        const char *names[]={"Smoothing","Edge Sharpen","Line Fill","Flat Clean","Tint Fix"};
        for(int k=0;k<5;k++)
          {
            nr::Steps st; bool *b[]={&st.bilateral,&st.correction,&st.fill,&st.flatClean,&st.neutral}; *b[k]=false;
            chain.run(in.data(),cp,w,h,fin2.data(),nr::ParallelFor(),st);
            double d=0; for(size_t i=0;i<fin2.size();i++) d+=std::fabs(fin2[i]-fin[i]);
            snprintf(msg,sizeof msg,"%s: %s off, mean change %.5f",g,names[k],d/fin2.size());
            if(k<3) check("one step off changes the picture",d/fin2.size()>1e-4,msg);
            else printf("  info %s\n",msg);                   // these act only where the picture has flat or white areas (checked on p160x128)
          }
      }
      if(cp)
        {
          std::vector<float> filled(3*n);
          const float frac=nr::fillFades(fin.data(),cp,w,h,filled.data());   // on an already filled picture: only shows how much it fills
          snprintf(msg,sizeof msg,"%s: %.1f %% of the pixels filled",g,100*frac);
          check("the golden map has deep fades for the fill",frac>0.02f,msg);
          std::vector<float> ones(n,1.0f),same(3*n);
          nr::fillFades(fin.data(),ones.data(),w,h,same.data());
          check("a map of all 1 fills nothing",memcmp(same.data(),fin.data(),fin.size()*4)==0);
          std::vector<float> none(n,0.0f);
          nr::fillFades(fin.data(),none.data(),w,h,same.data());
          check("rows that were not received are not filled",memcmp(same.data(),fin.data(),fin.size()*4)==0);
        }
    }
  {
    const int w=64,h=48; std::vector<float> in((size_t)3*w*h,0.5f),out(in.size());
    net.run(in.data(),w,h,0.0f,out.data());
    double mx=0; for(size_t i=0;i<in.size();i++) mx=std::max(mx,(double)std::fabs(out[i]-0.5f));
    char msg[60]; snprintf(msg,sizeof msg,"max deviation %.3f",mx);
    check("a flat picture stays about flat",mx<0.1,msg);
    std::vector<float> tiny4((size_t)3*4*4,0.3f),o4(tiny4.size());
    net.run(tiny4.data(),4,4,0.0f,o4.data());
    check("a 4 x 4 picture runs",std::isfinite(o4[0]));
  }
  {
    const std::string base=std::string(argv[2])+"/p160x128";
    int w=0,h=0;
    FILE *t=fopen((base+".txt").c_str(),"r");
    if(!t || fscanf(t,"%d %d",&w,&h)!=2) check("post golden description",false);
    else
      {
        fclose(t);
        const size_t n=(size_t)w*h;
        auto pre8=readFile(base+".pre"),rx8=readFile(base+".rgb"),cf=readFile(base+".conf");
        auto planar8=[&](const std::vector<uint8_t> &f)
        {
          std::vector<float> v(3*n);
          for(int c=0;c<3;c++) for(size_t i=0;i<n;i++) v[c*n+i]=f[i*3+c]/255.0f;
          return v;
        };
        auto planar16=[&](const std::string &fn)
        {
          auto f=readFile(fn); std::vector<float> v(3*n); const uint16_t *q=(const uint16_t*)f.data();
          for(int c=0;c<3;c++) for(size_t i=0;i<n;i++) v[c*n+i]=q[i*3+c]/65535.0f;
          return v;
        };
        std::vector<float> pre=planar8(pre8),rx=planar8(rx8),conf(n),fillP=planar16(base+".fill"),flatP=planar16(base+".flat"),finP=planar16(base+".final");
        for(size_t i=0;i<n;i++) conf[i]=cf[i]/255.0f;
        auto compare=[&](const char *name,const std::vector<float> &got,const std::vector<float> &want,const std::vector<float> &input,float frac)
        {
          double sum=0,mx=0,chg=0; size_t far=0;
          for(size_t i=0;i<got.size();i++) {const double e=std::fabs(got[i]-want[i]); sum+=e; far+=e>2e-3; mx=std::max(mx,e); chg+=std::fabs(want[i]-input[i]);}
          char msg[160];
          snprintf(msg,sizeof msg,"mean error %.2e, %.2f %% over 2e-3, max %.3f; %.1f %% of the pixels, mean change %.4f",sum/got.size(),100.0*far/got.size(),mx,100*frac,chg/got.size());
          check(name,sum/got.size()<2e-4 && far*200<=got.size(),msg);
          check((std::string(name)+": the stage changes the picture").c_str(),chg/got.size()>1e-3 && frac>0.01f);
        };
        std::vector<float> a(3*n),b(3*n),c(3*n),d(3*n);
        float fr=nr::fillFades(pre.data(),conf.data(),w,h,a.data(),threads(3));
        compare("fillFades equals postfill.fill",a,fillP,pre,fr);
        fr=nr::flatClean(fillP.data(),conf.data(),w,h,b.data(),threads(3));
        compare("flatClean equals postfill.flat_clean",b,flatP,fillP,fr);
        nr::flatClean(fillP.data(),conf.data(),w,h,d.data());
        check("flatClean on threads gives the same picture",memcmp(b.data(),d.data(),b.size()*4)==0);
        fr=nr::neutralFix(flatP.data(),rx.data(),w,h,c.data());
        compare("neutralFix equals postfill.neutral",c,finP,flatP,fr);
        std::vector<float> ones(n,1.0f),none(n,0.0f);
        nr::flatClean(fillP.data(),ones.data(),w,h,d.data());
        check("flatClean: a map of all 1 changes nothing",memcmp(d.data(),fillP.data(),d.size()*4)==0);
        nr::flatClean(fillP.data(),none.data(),w,h,d.data());
        check("flatClean: rows that were not received are not changed",memcmp(d.data(),fillP.data(),d.size()*4)==0);
      }
  }
  {
    // a white area tinted pink by the network: taken out where the received picture is neutral, kept where it was received tinted; red stays
    const int w=128,h=96; const size_t n=(size_t)w*h;
    std::vector<float> o(3*n),rxN(3*n),rxP(3*n),res(3*n);
    for(int y=0;y<h;y++)
      for(int x=0;x<w;x++)
        {
          const size_t i=(size_t)y*w+x; const bool red=x>=96;
          o[i]=red?0.85f:0.93f; o[n+i]=red?0.10f:0.90f; o[2*n+i]=red?0.10f:0.93f;
          const float nz=((x*7+y*13)%11-5)*0.01f;            // a little noise on the received picture
          rxN[i]=(red?0.85f:0.92f)+nz; rxN[n+i]=(red?0.10f:0.92f)+nz; rxN[2*n+i]=(red?0.10f:0.92f)+nz;
          rxP[i]=o[i]+nz; rxP[n+i]=o[n+i]+nz; rxP[2*n+i]=o[2*n+i]+nz;
        }
    auto tint=[&](const std::vector<float> &v,int x,int y){const size_t i=(size_t)y*w+x; return std::fabs(v[i]-v[n+i])+std::fabs(v[2*n+i]-v[n+i]);};
    nr::neutralFix(o.data(),rxN.data(),w,h,res.data());
    char msg[120]; snprintf(msg,sizeof msg,"tint %.3f -> %.3f",tint(o,30,48),tint(res,30,48));
    check("neutralFix takes a pink tint out of white received neutral",tint(res,30,48)<0.25f*tint(o,30,48),msg);
    double luma=0; for(size_t i=0;i<n;i++) luma=std::max(luma,(double)std::fabs((0.299f*res[i]+0.587f*res[n+i]+0.114f*res[2*n+i])-(0.299f*o[i]+0.587f*o[n+i]+0.114f*o[2*n+i])));
    snprintf(msg,sizeof msg,"max luma change %.4f",luma);
    check("neutralFix keeps the luma",luma<2e-3,msg);
    check("neutralFix leaves a saturated red alone",std::fabs(res[48*w+120]-o[48*w+120])<1e-6f && std::fabs(res[n+48*w+120]-o[n+48*w+120])<1e-6f);
    for(int y=0;y<h;y++)                                   // a clear pink (chroma 0.064), received like that: not a tint of the network
      for(int x=0;x<96;x++)
        {
          const size_t i=(size_t)y*w+x; const float nz=((x*7+y*13)%11-5)*0.01f;
          o[i]=0.98f; o[n+i]=0.86f; o[2*n+i]=0.98f; rxP[i]=o[i]+nz; rxP[n+i]=o[n+i]+nz; rxP[2*n+i]=o[2*n+i]+nz;
        }
    nr::neutralFix(o.data(),rxP.data(),w,h,res.data());
    snprintf(msg,sizeof msg,"tint %.3f -> %.3f",tint(o,30,48),tint(res,30,48));
    check("neutralFix keeps a pink that was received",tint(res,30,48)>0.8f*tint(o,30,48),msg);
  }
  const int sizes[2][2]={{320,256},{800,616}};
  for(auto &sz:sizes)
    {
      const int w=sz[0],h=sz[1]; std::vector<float> in((size_t)3*w*h),out(in.size());
      srand(1); for(auto &v:in) v=rand()/(float)RAND_MAX;
      for(int th:{1,4})
        {
          auto t0=std::chrono::steady_clock::now();
          net.run(in.data(),w,h,0.1f,out.data(),th>1?threads(th):nr::ParallelFor());
          double s=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
          printf("  time %dx%d, %d thread%s: %.2f s\n",w,h,th,th>1?"s":"",s);
          t0=std::chrono::steady_clock::now();
          chain.run(in.data(),w,h,out.data(),th>1?threads(th):nr::ParallelFor());
          s=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
          printf("  time %dx%d, %d thread%s, whole chain: %.2f s\n",w,h,th,th>1?"s":"",s);
        }
    }
  printf(fails?"FAILED %d\n":"all passed\n",fails);
  return fails?1:0;
}
