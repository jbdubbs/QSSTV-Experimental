// qsstv-scunet: the SCUNet "High Quality" denoise module of QSSTV-Experimental (issue #236).
//
//   qsstv-scunet in.ppm out.ppm [--threads N] [--model file.onnx]
//   qsstv-scunet --version
//
// Reads a binary PPM (P6, 8 bit), runs the SCUNet blind color denoiser (scunet256.onnx next to the program, a 256x256 tile model) over overlapping
// tiles with ONNX Runtime, blends the tiles with a linear ramp and writes a binary PPM of the same size. Progress goes to stdout as
// "PROGRESS done total" lines, errors to stderr (exit code 1). The model is "scunet_color_real_psnr" by Kai Zhang et al. (Apache 2.0).
#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#ifndef _WIN32
#include <unistd.h>
#endif

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#ifdef _MSC_VER
#pragma comment(lib,"shell32.lib")
#endif
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#include <limits.h>
#endif

static const char *MODULE_VERSION="1";
static const int TILE=256;
static const int OVERLAP=32;

#ifdef _WIN32
// Windows hands a program its arguments in the ANSI code page; the program works in UTF-8 and opens files by wide name, so a user name with
// accents in the temporary folder works
static std::wstring widen(const std::string &s)
{
  int n=MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,nullptr,0);
  std::wstring w(n>0?n:1,L'\0');
  if(n>0) MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,&w[0],n);
  w.resize(n>0?n-1:0);
  return w;
}
static std::vector<std::string> utf8Args()
{
  int n=0;
  LPWSTR *a=CommandLineToArgvW(GetCommandLineW(),&n);
  std::vector<std::string> v;
  for(int i=0;i<n;i++)
    {
      int len=WideCharToMultiByte(CP_UTF8,0,a[i],-1,nullptr,0,nullptr,nullptr);
      std::string s(len,0);
      WideCharToMultiByte(CP_UTF8,0,a[i],-1,&s[0],len,nullptr,nullptr);
      s.resize(len-1);
      v.push_back(s);
    }
  LocalFree(a);
  return v;
}
#define OPEN_PATH(x) widen(x)
#else
#define OPEN_PATH(x) (x)
#endif

static std::string exeDir(const char *argv0)
{
#ifdef _WIN32
  wchar_t buf[MAX_PATH*4];
  DWORD n=GetModuleFileNameW(nullptr,buf,sizeof(buf)/sizeof(buf[0]));
  std::wstring w(buf,n);
  size_t p=w.find_last_of(L"\\/");
  std::wstring d=(p==std::wstring::npos)?L".":w.substr(0,p);
  int len=WideCharToMultiByte(CP_UTF8,0,d.c_str(),-1,nullptr,0,nullptr,nullptr);
  std::string s(len,0);
  WideCharToMultiByte(CP_UTF8,0,d.c_str(),-1,&s[0],len,nullptr,nullptr);
  s.resize(len-1);
  return s;
#else
  char buf[4096];
  std::string p(argv0);
#ifdef __APPLE__
  uint32_t size=sizeof(buf);
  if(_NSGetExecutablePath(buf,&size)==0) p=buf;
#else
  ssize_t n=readlink("/proc/self/exe",buf,sizeof(buf)-1);
  if(n>0) p=std::string(buf,n);
#endif
  size_t q=p.find_last_of('/');
  return (q==std::string::npos)?std::string("."):p.substr(0,q);
#endif
}

static bool readPpm(const std::string &file,int &w,int &h,std::vector<unsigned char> &rgb)
{
  std::ifstream f(OPEN_PATH(file),std::ios::binary);
  if(!f) return false;
  std::string magic;
  int maxv=0;
  f>>magic>>w>>h>>maxv;
  if(magic!="P6" || w<=0 || h<=0 || maxv!=255 || (long long)w*h>100000000LL) return false;
  f.get();   // the single whitespace after the header
  rgb.resize((size_t)w*h*3);
  f.read(reinterpret_cast<char*>(rgb.data()),rgb.size());
  return (size_t)f.gcount()==rgb.size();
}

static bool writePpm(const std::string &file,int w,int h,const std::vector<unsigned char> &rgb)
{
  std::ofstream f(OPEN_PATH(file),std::ios::binary);
  if(!f) return false;
  f<<"P6\n"<<w<<" "<<h<<"\n255\n";
  f.write(reinterpret_cast<const char*>(rgb.data()),rgb.size());
  return (bool)f;
}

// mirror an index into 0..n-1 (reflect without repeating the edge sample, any distance)
static int mirror(int i,int n)
{
  if(n==1) return 0;
  const int period=2*(n-1);
  i%=period;
  if(i<0) i+=period;
  return i<n?i:period-i;
}

static std::vector<int> starts(int n)
{
  std::vector<int> s;
  if(n<=TILE) {s.push_back(0); return s;}
  const int step=TILE-2*OVERLAP;
  for(int x=0;x+TILE<n;x+=step) s.push_back(x);
  s.push_back(n-TILE);
  return s;
}

int main(int argc,char **argv)
{
  std::string in,out,model;
  int threads=0;
  std::vector<std::string> args(argv,argv+argc);
#ifdef _WIN32
  args=utf8Args();
#endif
  argc=(int)args.size();
  for(int i=1;i<argc;i++)
    {
      std::string a=args[i];
      if(a=="--version") {std::printf("%s\n",MODULE_VERSION); return 0;}
      else if(a=="--threads" && i+1<argc) threads=std::atoi(args[++i].c_str());
      else if(a=="--model" && i+1<argc) model=args[++i];
      else if(in.empty()) in=a;
      else if(out.empty()) out=a;
    }
  if(in.empty() || out.empty()) {std::fprintf(stderr,"usage: qsstv-scunet in.ppm out.ppm [--threads N] [--model file.onnx]\n"); return 1;}
  if(model.empty()) model=exeDir(argv[0])+"/scunet256.onnx";
  int w=0,h=0;
  std::vector<unsigned char> rgb;
  if(!readPpm(in,w,h,rgb)) {std::fprintf(stderr,"cannot read %s (binary 8 bit PPM expected)\n",in.c_str()); return 1;}
  try
    {
      Ort::Env env(ORT_LOGGING_LEVEL_ERROR,"qsstv-scunet");
      Ort::SessionOptions so;
      if(threads>0) so.SetIntraOpNumThreads(threads);
      so.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
#ifdef _WIN32
      Ort::Session session(env,widen(model).c_str(),so);
#else
      Ort::Session session(env,model.c_str(),so);
#endif
      Ort::MemoryInfo mem=Ort::MemoryInfo::CreateCpu(OrtArenaAllocator,OrtMemTypeDefault);
      const char *inNames[]={"x"};
      const char *outNames[]={"y"};
      const std::vector<int> xs=starts(w),ys=starts(h);
      const int total=(int)(xs.size()*ys.size());
      std::vector<float> acc((size_t)w*h*3,0.f),wsum((size_t)w*h,0.f);
      std::vector<float> tin((size_t)3*TILE*TILE);
      // ramp weight for a position inside a tile: rises over OVERLAP pixels from each side
      std::vector<float> ramp(TILE);
      for(int i=0;i<TILE;i++)
        {
          const int d=std::min(i,TILE-1-i);
          ramp[i]=std::min(1.f,(d+1.f)/OVERLAP);
        }
      int done=0;
      const int64_t shape[4]={1,3,TILE,TILE};
      for(int ty:ys) for(int tx:xs)
        {
          for(int y=0;y<TILE;y++)
            {
              const int sy=mirror(ty+y,h);
              for(int x=0;x<TILE;x++)
                {
                  const int sx=mirror(tx+x,w);
                  const unsigned char *p=&rgb[((size_t)sy*w+sx)*3];
                  for(int c=0;c<3;c++) tin[((size_t)c*TILE+y)*TILE+x]=p[c]/255.f;
                }
            }
          Ort::Value iv=Ort::Value::CreateTensor<float>(mem,tin.data(),tin.size(),shape,4);
          auto res=session.Run(Ort::RunOptions{nullptr},inNames,&iv,1,outNames,1);
          const float *o=res[0].GetTensorData<float>();
          for(int y=0;y<TILE;y++)
            {
              const int oy=ty+y;
              if(oy>=h) break;
              for(int x=0;x<TILE;x++)
                {
                  const int ox=tx+x;
                  if(ox>=w) break;
                  const float wt=ramp[y]*ramp[x];
                  wsum[(size_t)oy*w+ox]+=wt;
                  for(int c=0;c<3;c++) acc[((size_t)oy*w+ox)*3+c]+=wt*o[((size_t)c*TILE+y)*TILE+x];
                }
            }
          done++;
          std::printf("PROGRESS %d %d\n",done,total);
          std::fflush(stdout);
        }
      std::vector<unsigned char> res((size_t)w*h*3);
      for(size_t i=0;i<(size_t)w*h;i++)
        for(int c=0;c<3;c++)
          {
            float v=acc[i*3+c]/wsum[i];
            v=v<0.f?0.f:(v>1.f?1.f:v);
            res[i*3+c]=(unsigned char)std::lround(v*255.f);
          }
      if(!writePpm(out,w,h,res)) {std::fprintf(stderr,"cannot write %s\n",out.c_str()); return 1;}
    }
  catch(const std::exception &e)
    {
      std::fprintf(stderr,"%s\n",e.what());
      return 1;
    }
  return 0;
}
