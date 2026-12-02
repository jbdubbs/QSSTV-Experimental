// Golden and consistency test of the noise reduction network (src/nr/nrnet.cpp), pure C++ (no Qt).
//   nrtest weights.bin golden_dir
// 1. the weights load
// 2. for each golden pair (made by tools/nr/export_weights.py from the PyTorch model): the C++ result equals the PyTorch one (max error 1e-4)
//    and noiseLevel() equals the sigma the model was given
// 3. the result does not depend on how the picture is cut into bands (bit for bit) or on the number of threads
// 4. a clean flat picture comes out flat, a size that is no multiple of 4 works
// 5. timing of a 320 x 256 and an 800 x 616 picture, printed
#include "nrnet.h"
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
  if(argc<3){printf("usage: nrtest weights.bin golden_dir\n");return 2;}
  nr::Net net;
  auto wb=readFile(argv[1]);
  std::string err;
  check("weights load",net.load(wb.data(),wb.size(),&err),err.c_str());
  if(!net.isLoaded()) return 1;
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
      const float *o=(const float*)outb.data();
      for(int c=0;c<3;c++)
        for(int i=0;i<w*h;i++) want[(size_t)c*w*h+i]=o[(size_t)i*3+c];
      char msg[100];
      float s=nr::noiseLevel(in.data(),w,h);
      snprintf(msg,sizeof msg,"%s: C++ %.6f, numpy %.6f",g,s,sigma);
      check("noise level equals the Python one",std::fabs(s-sigma)<1e-4*std::max(1.0f,sigma)*10,msg);
      net.run(in.data(),w,h,sigma,got.data());
      double mx=0; for(size_t i=0;i<got.size();i++) mx=std::max(mx,(double)std::fabs(got[i]-want[i]));
      snprintf(msg,sizeof msg,"%s: max error %.2e",g,mx);
      check("result equals the PyTorch result",mx<1e-4,msg);
      std::vector<float> a((size_t)3*w*h),b((size_t)3*w*h);
      net.run(in.data(),w,h,sigma,a.data(),nr::ParallelFor(),8);      // bands of 8 rows
      net.run(in.data(),w,h,sigma,b.data(),threads(3),1000);          // one band
      check("bands of 8 rows give the same picture as one band",memcmp(a.data(),b.data(),a.size()*4)==0);
      net.run(in.data(),w,h,sigma,b.data(),threads(4),16);
      check("threads give the same picture",memcmp(a.data(),b.data(),a.size()*4)==0);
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
        }
    }
  printf(fails?"FAILED %d\n":"all passed\n",fails);
  return fails?1:0;
}
