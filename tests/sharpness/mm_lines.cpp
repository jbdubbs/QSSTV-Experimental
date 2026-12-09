// Dumps the lines MMSSTV's demodulator stores (CSSTVDEM::m_Buf, one page per picture line, 48 kHz samples) for a recording: the average of the pages
// first..last, as text (sample index, value). Used to measure the edge rise time MMSSTV really has on a picture (issue #235).
//   mm_lines file.wav first last > avg.txt
#include "sstv.h"
#include <vector>
double SampFreq = 48000;
double SampBase = 48000;
int SampType = 0;
SYSSET sys;
extern int g_ablate;
static std::vector<short> readWav(const char *fn,int &rate)
{
  FILE *f=fopen(fn,"rb"); if(!f){perror(fn);exit(1);}
  unsigned char h[12]; fread(h,1,12,f);
  std::vector<short> out; int ch=1; rate=48000;
  for(;;)
    {
      unsigned char ck[8]; if(fread(ck,1,8,f)!=8) break;
      unsigned sz=ck[4]|(ck[5]<<8)|(ck[6]<<16)|((unsigned)ck[7]<<24);
      if(!memcmp(ck,"fmt ",4)){std::vector<unsigned char> b(sz);fread(b.data(),1,sz,f);ch=b[2]|(b[3]<<8);rate=b[4]|(b[5]<<8)|(b[6]<<16)|(b[7]<<24);}
      else if(!memcmp(ck,"data",4)){std::vector<short> raw;short v[2048];size_t n;while((n=fread(v,2,2048,f))>0) raw.insert(raw.end(),v,v+n);
        for(size_t i=0;i+ch<=raw.size();i+=ch) out.push_back(raw[i]);break;}
      else fseek(f,sz+(sz&1),SEEK_CUR);
    }
  fclose(f); return out;
}
int main(int argc,char **argv)
{
  int rate; std::vector<short> s=readWav(argv[1],rate);
  int first=atoi(argv[2]),last=atoi(argv[3]);
  SampFreq=SampBase=rate; sys.m_SampFreq=rate; sys.m_UseRxBuff=1; sys.m_TestDem=0; sys.m_Repeater=0;
  SSTVSET.m_SampFreq=rate; SSTVSET.m_TxSampFreq=rate; SSTVSET.InitIntervalPara(); SSTVSET.SetSampFreq(); SSTVSET.SetMode(smSCT1);
  CSSTVDEM *d=new CSSTVDEM;
  d->m_SenseLvl=1; d->SetSenseLvl(); d->m_MSync=1; d->m_SyncRestart=1; d->m_afc=1; d->m_Type=2; d->m_fskdecode=0;
  d->SetBPF(1); d->CalcBPF(); d->m_wBgn=0; d->m_SyncMode=0;
  long fixEvery=(long)(rate*0.05); int lines=0; std::vector<double> sum; int cnt=0; bool was=false;
  for(size_t i=0;i<s.size();i++)
    {
      int prev=d->m_Sync; d->Do((double)s[i]);
      if((long)i%fixEvery==0) d->m_lvl.Fix();
      if(d->m_wBgn) d->m_wBgn=0;
      if(d->m_Sync && !prev) {lines=0; d->m_rPage=d->m_wPage=0; fprintf(stderr,"start %s t=%.2f WD=%d\n",SSTVModeList[SSTVSET.m_Mode],i/(double)rate,(int)SSTVSET.m_WD);}
      while(d->m_Sync && d->m_wPage!=d->m_rPage)
        {
          if(lines>=first && lines<=last)
            {
              short *p=&d->m_Buf[d->m_rPage*d->m_BWidth]; int wd=SSTVSET.m_WD;
              if((int)sum.size()<wd) sum.assign(wd,0.);
              for(int k=0;k<wd;k++) sum[k]+=p[k];
              cnt++;
            }
          lines++; d->m_rPage++; if(d->m_rPage>=SSTVDEMBUFMAX) d->m_rPage=0;
        }
      if(lines>last+1) break;
    }
  for(size_t k=0;k<sum.size();k++) printf("%zu\t%.2f\n",k,sum[k]/(cnt?cnt:1));
  return 0;
}
