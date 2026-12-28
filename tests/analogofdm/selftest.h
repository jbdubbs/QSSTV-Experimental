// Checks of the modules of the analog OFDM modes that do not need a radio channel (included by ofdmloop.cpp).
#pragma once
namespace
{
  int selfTest()
  {
    int fail=0;
    auto check=[&](bool ok,const char *what,double v) {printf("  %s %s (%.3f)\n",ok?"ok  ":"FAIL",what,v); if(!ok) fail++;};
    const aofdm::Config &cfg=cfgFor("");
    QImage src=loadImage("card");
    std::vector<uint8_t> rgb; toRgb(src,rgb);

    // the transform alone: only the chroma averaging loses anything
    {
      std::vector<uint8_t> gray(rgb.size());              // grey picture: no chroma to lose, so the transform itself has to be exact
      for(size_t i=0;i<rgb.size();i+=3) gray[i]=gray[i+1]=gray[i+2]=(uint8_t)(0.299*rgb[i]+0.587*rgb[i+1]+0.114*rgb[i+2]);
      double db=0,pv=0; selfTransform(gW,gH,gray,&db,&pv);
      check(db>45.0,"transform analysis/synthesis round trip of a grey picture, dB",db);
      check(std::fabs(pv-1.0)<1e-6,"transform keeps the energy (orthogonal): coefficient energy / pixel energy",pv);
    }
    // the schedule is deterministic, and its checksum is the same in every build and on every machine
    {
      const uint32_t a=aofdm::scheduleChecksum(cfg,30),b=aofdm::scheduleChecksum(cfg,30);
      check(a==b,"schedule checksum repeatable",(double)a);
      printf("       JB31 schedule checksum (30 symbols) 0x%08X\n",a);
      check(aofdm::configForVis(aofdm::jb31Config().visCode)==&aofdm::jb31Config() && aofdm::configForVis(aofdm::jb124Config().visCode)==&aofdm::jb124Config() && aofdm::configForVis(0x1B23)==nullptr,"VIS codes name their configurations",0);
    }
    // clean loop: no channel at all
    {
      Options o; o.nsym=686; o.taus="0.1,1.0";
      Run r=runOnce(o,src);
      check(r.info.ok,"clean loop: leader, VIS code and training found",0);
      if(r.info.ok)
      {
        check(r.info.visCode==cfg.visCode,"VIS code read back",r.info.visCode);
        check(std::fabs(r.info.freqOffsetHz)<0.3,"no offset found when there is none (Hz)",r.info.freqOffsetHz);
        check(r.psnrAll.back()>19.0,"clean loop, whole transmission: PSNR all (dB; the card is a hard picture)",r.psnrAll.back());
        check(r.psnrAll.front()<r.psnrAll.back()-3,"quality rises with time",r.psnrAll.back()-r.psnrAll.front());
      }
    }
    // streaming: audio that arrives in pieces of any size
    {
      const int nsym=300;
      std::vector<float> body=aofdm::makeBody(cfg,rgb.data(),nsym),head=aofdm::makeVisHeader(cfg);
      std::mt19937 rng(7);
      std::normal_distribution<double> gauss(0.0,1.0);
      double pw=0; for(float v:body) pw+=(double)v*v;
      const double sigma=std::sqrt(pw/body.size())*std::pow(10.0,-25.0/20.0);      // noise 25 dB under the signal
      auto noise=[&](std::vector<float> &a,double seconds) {for(int i=0;i<(int)(seconds*aofdm::kFs);i++) a.push_back((float)(sigma*gauss(rng)));};
      auto add=[&](std::vector<float> &a,const std::vector<float> &x) {for(float v:x) a.push_back(v+(float)(sigma*gauss(rng)));};
      std::vector<float> audio; noise(audio,3.0); add(audio,head); add(audio,body); noise(audio,1.0);
      auto run=[&](const std::vector<float> &a,int chunk,aofdm::Snapshot *snap,std::vector<uint8_t> *img)
      {
        aofdm::Receiver r;
        for(size_t p=0;p<a.size();p+=chunk) {r.feed(a.data()+p,(int)std::min((size_t)chunk,a.size()-p)); r.decode();}
        r.finish(); r.decode();
        if(snap) *snap=r.snapshot();
        if(img) {img->assign(gW*gH*3,0); aofdm::renderImage(r.snapshot(),img->data(),false);}
        return r.info();
      };
      aofdm::Snapshot whole;
      std::vector<uint8_t> wholeImg;
      const aofdm::AcqInfo iw=run(audio,(int)audio.size(),&whole,&wholeImg);
      check(iw.ok && iw.visCode==cfg.visCode,"whole recording: found after 3 s of noise",iw.trainStartSec);
      check(whole.symbols>=nsym-1,"whole recording: every symbol decoded",whole.symbols);
      {
        QImage im=fromRgb(wholeImg);
        check(metrics::psnr(src,im,4)>19.0,"whole recording: picture quality, dB (25 dB SNR, 300 symbols)",metrics::psnr(src,im,4));
      }
      for(int chunk:{4096,997,61,1})
      {
        aofdm::Snapshot sn; std::vector<uint8_t> img;
        const aofdm::AcqInfo ic=run(audio,chunk,&sn,&img);
        const bool same=ic.ok && sn.num==whole.num && sn.prec==whole.prec && img==wholeImg && ic.trainStartSec==iw.trainStartSec && ic.freqOffsetHz==iw.freqOffsetHz;
        char what[96]; snprintf(what,sizeof what,"pieces of %d samples give exactly the same result as the whole recording",chunk);
        check(same,what,chunk);
      }
      // the decoding keeps up with the audio: what has arrived (but the last 0.3 s) is decoded
      {
        aofdm::Receiver r;
        int worst=0;
        const int step=aofdm::kFs;                              // one second at a time
        for(size_t p=0;p<audio.size();p+=step)
        {
          r.feed(audio.data()+p,(int)std::min((size_t)step,audio.size()-p)); r.decode();
          if(r.state()==aofdm::Receiver::Receiving)
          {
            const double got=(double)std::min(audio.size(),p+step)/aofdm::kFs-r.info().trainStartSec-2*aofdm::kSymLen/(double)aofdm::kFs;          // seconds of data symbols that have arrived
            const double lag=got-r.symbolsDecoded()*aofdm::kSymLen/(double)aofdm::kFs;
            worst=std::max(worst,(int)std::lround(lag*1000));
          }
        }
        // (a symbol is decoded when the two after it have arrived, the test for a step in the timing needs them, and a symbol whose pilots
        // look odd waits for the one after it before the search for a jump is decided on)
        check(worst<=200,"decoding keeps up with the audio: worst lag in ms",worst);
      }
      // steps in the timing of the sound (a sound card that drops a millisecond): the symbols that hold them are left out, and how the
      // audio is cut into pieces makes no difference
      {
        std::vector<float> st=audio;
        const int ms=aofdm::kFs/1000;
        // 12 samples = 1 ms at 12 kHz, dropped at 7 s, 13 s and 17 s into the audio (later ones first)
        for(int sec:{17,13,7}) st.erase(st.begin()+sec*aofdm::kFs,st.begin()+sec*aofdm::kFs+ms);
        auto erasedOf=[&](int chunk,aofdm::Snapshot *snap)
        {
          aofdm::Receiver r;
          for(size_t p=0;p<st.size();p+=chunk) {r.feed(st.data()+p,(int)std::min((size_t)chunk,st.size()-p)); r.decode();}
          r.finish(); r.decode();
          if(snap) *snap=r.snapshot();
          return r.symbolsErased();
        };
        aofdm::Snapshot s1,s2;
        const int e1=erasedOf((int)st.size(),&s1),e2=erasedOf(61,&s2);
        check(e1>=2 && e1<=8,"3 steps in the timing of the sound: the symbols that hold them are left out",e1);
        check(e1==e2 && s1.num==s2.num && s1.prec==s2.prec,"... and the same in pieces of 61 samples as in the whole recording",e2);
        aofdm::Receiver clean;
        clean.feed(audio.data(),(int)audio.size()); clean.finish(); clean.decode();
        check(clean.symbolsErased()==0,"no symbol is left out in noise without steps",clean.symbolsErased());
      }
      // jumps in time (audio dropped or repeated on the way, a linked repeater or a jitter buffer): found and followed, and nothing is lost
      {
        auto decode=[&](const std::vector<float> &a,int chunk,aofdm::Snapshot *snap,int *jumps)
        {
          aofdm::Receiver r;
          for(size_t p=0;p<a.size();p+=chunk) {r.feed(a.data()+p,(int)std::min((size_t)chunk,a.size()-p)); r.decode();}
          r.finish(); r.decode();
          if(snap) *snap=r.snapshot();
          if(jumps) *jumps=r.jumpsFound();
          std::vector<uint8_t> out(gW*gH*3); aofdm::renderImage(r.snapshot(),out.data(),false);
          return metrics::psnr(src,fromRgb(out),4);
        };
        int none=0;
        const double ref=decode(audio,4096,nullptr,&none);
        check(none==0,"no jump is found where there is none",none);
        struct Jump {const char *what; int samples; bool repeat; std::vector<double> at;};
        const Jump cases[]={{"3 ms dropped",36,false,{11.0}},{"5 ms dropped",60,false,{11.0}},{"20 ms dropped",240,false,{11.0}},
                            {"20 ms repeated",240,true,{11.0}},{"200 ms dropped",2400,false,{11.0}},{"20 ms dropped 3 times",240,false,{8.0,11.0,14.0}}};
        for(const Jump &c:cases)
        {
          std::vector<float> a=audio;
          for(int i=(int)c.at.size()-1;i>=0;i--)          // later ones first, so that every time is where it says
          {
            const size_t p=(size_t)(c.at[i]*aofdm::kFs);
            if(c.repeat) {const std::vector<float> piece(a.begin()+p,a.begin()+p+c.samples); a.insert(a.begin()+p,piece.begin(),piece.end());}
            else a.erase(a.begin()+p,a.begin()+p+c.samples);
          }
          aofdm::Snapshot s1,s2;
          int j1=0,j2=0;
          const double q=decode(a,(int)a.size(),&s1,&j1);
          decode(a,61,&s2,&j2);
          char what[160];
          // (200 ms takes the audio of four symbols with it)
          snprintf(what,sizeof what,"%s: found (%d), and the picture is as good as without (%.2f dB, without %.2f)",c.what,j1,q,ref);
          check(j1==(int)c.at.size() && q>ref-(c.samples>1000?0.8:0.4),what,q-ref);
          snprintf(what,sizeof what,"... and the same in pieces of 61 samples as in the whole recording");
          check(j1==j2 && s1.num==s2.num && s1.prec==s2.prec,what,j2);
        }
      }
      // a burst of noise over the signal (someone else keys up, a crash): the symbols under it count for less, by their own pilots
      {
        std::vector<float> a=audio;
        std::mt19937 burst(11);
        for(int i=11*aofdm::kFs;i<12*aofdm::kFs;i++) a[i]+=(float)(4*std::sqrt(pw/body.size())*gauss(burst));     // 1 s, 12 dB over the signal
        aofdm::Receiver r;
        r.feed(a.data(),(int)a.size()); r.finish(); r.decode();
        std::vector<uint8_t> out(gW*gH*3); aofdm::renderImage(r.snapshot(),out.data(),false);
        const double q=metrics::psnr(src,fromRgb(out),4);
        check(q>18.2 && r.jumpsFound()==0,"1 s of noise 12 dB over the signal costs little, and is no jump (dB)",q);    // (16.9 dB when every symbol is believed alike)
      }
      // the carrier goes away
      {
        aofdm::Receiver r;
        r.feed(audio.data(),(int)audio.size()-(int)(0.9*aofdm::kFs)); r.decode();
        const bool during=r.carrierLost();
        r.feed(audio.data()+audio.size()-(int)(0.9*aofdm::kFs),(int)(0.9*aofdm::kFs));
        std::vector<float> more; noise(more,4.0); r.feed(more.data(),(int)more.size()); r.decode();
        check(!during && r.carrierLost(),"carrier lost is reported 1.35 s after the signal ends, not before",r.carrierLost());
      }
      // a leader that is not ours first: the search goes on behind it
      {
        aofdm::Config other=cfg; other.visCode=0x2A23;
        std::vector<float> a; noise(a,2.0); add(a,aofdm::makeVisHeader(other)); noise(a,3.0); add(a,head); add(a,body); noise(a,1.0);
        aofdm::Snapshot sn; std::vector<uint8_t> img;
        const aofdm::AcqInfo i2=run(a,2048,&sn,&img);
        QImage im=fromRgb(img);
        check(i2.ok && i2.visCode==cfg.visCode && metrics::psnr(src,im,4)>19.0,"a header of another mode first: the search goes on and finds ours",i2.ok?metrics::psnr(src,im,4):0.0);
      }
      // nothing but noise
      {
        std::vector<float> a; noise(a,12.0);
        aofdm::Receiver r; r.feed(a.data(),(int)a.size()); r.finish();
        check(!r.info().ok && r.state()==aofdm::Receiver::Failed,"noise only: nothing found",0);
      }
      // what follows a transmission in a file made without noise (the program's own --encode: a constant, the 0 Hz tone of waitEnd(), or
      // exact zeros): a noise estimate of next to nothing must not turn it into observations
      // (fed in stripes the way the program does, which ends the picture when the carrier is lost)
      auto endLikeTheProgram=[&](const std::vector<float> &a,int *lostAt)
      {
        aofdm::Receiver r;
        *lostAt=-1;
        for(size_t p=0;p<a.size();p+=1024)
        {
          r.feed(a.data()+p,(int)std::min((size_t)1024,a.size()-p));
          r.decode(r.symbolsArrived()-36,37);
          if(r.carrierLost()) {*lostAt=r.symbolsArrived(); break;}
        }
        r.finish();
        r.decode(0,0x3fffffff); r.decode(r.signalSymbols());
        std::vector<uint8_t> img(gW*gH*3); aofdm::renderImage(r.snapshot(),img.data(),false);
        return std::make_pair(metrics::psnr(src,fromRgb(img),4),r.symbolsDecoded());
      };
      std::vector<float> clean; clean.insert(clean.end(),head.begin(),head.end()); clean.insert(clean.end(),body.begin(),body.end());
      int la=0;
      const std::pair<double,int> ref=endLikeTheProgram(clean,&la);
      for(int kind=0;kind<2;kind++)
      {
        std::vector<float> a(clean);
        for(int i=0;i<3*aofdm::kFs;i++) a.push_back(kind==0 ? 0.37f : 0.f);
        const std::pair<double,int> got=endLikeTheProgram(a,&la);
        char what[120]; snprintf(what,sizeof what,"no-noise recording ends in %s: as good as without (ref %.2f dB), %d symbols, lost at %d",kind==0?"a constant":"zeros",ref.first,got.second,la);
        check(la>0 && got.first>=ref.first-0.05 && got.second<=nsym+2,what,got.first);
      }
      // The FSK ID (a full level tone that switches between 1900 and 2100 Hz every 22 ms) that the default settings send behind the picture: how its bits
      // fall on the symbols depends on the length of the picture, and for some lengths a symbol or two of it passed for pilots and the picture went on
      // into the ID (20 s and 25 s of JB31 came out at 14 dB). Every alignment, 24 lengths: the picture ends where it ends.
      {
        std::vector<float> tail; double ph=0; uint32_t rnd=12345;
        for(int bit=0;bit<80;bit++)
        {
          rnd=rnd*1664525u+1013904223u;
          const double f=(rnd>>24)&1 ? 2100.0 : 1900.0;
          for(int i=0;i<264;i++) {tail.push_back((float)std::sin(ph)); ph+=2*3.14159265358979323846*f/aofdm::kFs;}
        }
        int worst=0,lostMin=1<<30; bool all=true;
        for(int n=300;n<324;n++)
        {
          std::vector<float> a(head); const std::vector<float> b=aofdm::makeBody(cfg,rgb.data(),n); a.insert(a.end(),b.begin(),b.end()); a.insert(a.end(),tail.begin(),tail.end());
          int lostAt=0;
          aofdm::Receiver r;
          for(size_t p=0;p<a.size();p+=1024)
          {
            r.feed(a.data()+p,(int)std::min((size_t)1024,a.size()-p));
            r.decode(r.symbolsArrived()-36,37);
            if(r.carrierLost()) {lostAt=r.symbolsArrived(); break;}
          }
          r.finish(); r.decode(0,0x3fffffff); r.decode(r.signalSymbols());
          const int over=r.symbolsDecoded()-n;
          worst=std::max(worst,std::abs(over));
          if(lostAt==0) all=false; else lostMin=std::min(lostMin,lostAt-n);
        }
        char what[130]; snprintf(what,sizeof what,"an FSK ID behind the picture, 24 lengths: it ends within 2 symbols of where it ends (worst %d), carrier lost found every time (after %d+ symbols)",worst,lostMin);
        check(worst<=2 && all,what,worst);
      }
      // a snapshot does not change when the receiver goes on
      {
        aofdm::Receiver r;
        r.feed(audio.data(),(int)audio.size()/2); r.decode(100);
        const aofdm::Snapshot s1=r.snapshot();
        std::vector<uint8_t> a(gW*gH*3),b(a.size());
        aofdm::renderImage(s1,a.data(),false);
        r.feed(audio.data()+audio.size()/2,(int)(audio.size()-audio.size()/2)); r.decode();
        aofdm::renderImage(s1,b.data(),false);
        check(a==b && s1.symbols==100 && r.symbolsDecoded()>100,"a snapshot is frozen: the picture of it does not change",s1.symbols);
      }
    }
    // JB124: the same modem for a picture of 640x496 (the size of PD120), with a profile of its own
    {
      const aofdm::Config &hd=aofdm::jb124Config();
      std::vector<uint8_t> gray((size_t)640*496*3);
      for(size_t i=0;i<gray.size();i+=3) gray[i]=gray[i+1]=gray[i+2]=(uint8_t)((i/3*37)%251/2+60);
      double db=0,pv=0; selfTransform(640,496,gray,&db,&pv);
      check(db>45.0 && std::fabs(pv-1.0)<1e-6,"JB124: the transform of a 640x496 picture is exact and orthogonal (dB)",db);
      check(hd.w==640 && hd.h==496 && hd.numCoef()==476160 && hd.visCode==0x1A23 && hd.profile!=aofdm::jb31Config().profile,"JB124: 640x496, 476160 coefficients, VIS 0x1A23, a profile of its own",hd.numCoef());
      const uint32_t c1=aofdm::scheduleChecksum(hd,30),c2=aofdm::scheduleChecksum(hd,30);
      check(c1==c2 && c1!=aofdm::scheduleChecksum(aofdm::jb31Config(),30),"JB124: its schedule is repeatable and is not JB31's",(double)c1);
      // a clean loop of the whole picture through the receiver: found by its VIS code, the picture is 640x496 and gets better with time
      std::vector<uint8_t> big((size_t)640*496*3);
      {
        QImage hdSrc=src.scaled(640,496,Qt::IgnoreAspectRatio,Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
        for(int y=0;y<496;y++) for(int x=0;x<640;x++) {const QRgb p=hdSrc.pixel(x,y); const size_t i=((size_t)y*640+x)*3; big[i]=qRed(p); big[i+1]=qGreen(p); big[i+2]=qBlue(p);}
      }
      std::vector<float> a=aofdm::makeVisHeader(hd);
      {const std::vector<float> body=aofdm::makeBody(hd,big.data(),700); a.insert(a.end(),body.begin(),body.end());}
      aofdm::Receiver r;
      const bool found=r.acquire(a);
      check(found && r.info().cfg==&hd && r.info().visCode==0x1A23,"JB124: found by its VIS code",r.info().visCode);
      if(found)
      {
        double q[2]={0,0};
        const int upTo[2]={175,700};
        for(int k=0;k<2;k++)
        {
          r.decode(upTo[k]);
          aofdm::Snapshot sn=r.snapshot();
          std::vector<uint8_t> out((size_t)640*496*3); aofdm::renderImage(sn,out.data(),false);
          double m=0; for(size_t i=0;i<big.size();i++) {const double e=(double)big[i]-out[i]; m+=e*e;}
          q[k]=10*std::log10(255.0*255.0/(m/big.size()));
          check(sn.w==640 && sn.h==496,"JB124: the snapshot is 640x496",sn.w);
        }
        check(q[1]>q[0]+1.5 && q[1]>17.0,"JB124: a clean loop of 31 s gives a picture, better than the one of 8 s (dB)",q[1]);
      }
    }
    // the preview of the Transmit tab: the real transmitter and receiver with white noise, in the program's process
    {
      std::vector<uint8_t> out(gW*gH*3);
      double p20=0,p30=0,p12=0,p3=0;
      aofdm::simulateReception(cfg,rgb.data(),270,20.0,out.data(),&p20);                     // 12 s
      aofdm::simulateReception(cfg,rgb.data(),270,30.0,out.data(),&p30);
      aofdm::simulateReception(cfg,rgb.data(),270,12.0,out.data(),&p12);
      aofdm::simulateReception(cfg,rgb.data(),67,20.0,out.data(),&p3);                       // 3 s
      Options o; o.nsym=270; o.hasSnr=true; o.snr=20; o.taus="1.0";
      const Run r=runOnce(o,src);
      const double whole=r.psnrAll.back();
      char what[120];
      snprintf(what,sizeof what,"preview (12 s, 20 dB) agrees with the whole audio chain (preview %.2f, chain %.2f dB, within 0.8)",p20,whole);
      check(std::fabs(p20-whole)<0.8,what,p20-whole);
      check(p30>p20 && p20>p12,"preview: a stronger signal gives a better picture",p30-p12);
      check(p20>p3+1.0,"preview: more time gives a better picture",p20-p3);
      volatile bool cancel=true;
      check(!aofdm::simulateReception(cfg,rgb.data(),270,20.0,out.data(),nullptr,&cancel),"preview: stops when asked to",0);
      std::vector<uint8_t> out2(out.size());
      aofdm::simulateReception(cfg,rgb.data(),67,20.0,out2.data());
      aofdm::simulateReception(cfg,rgb.data(),67,20.0,out.data());
      check(out==out2,"preview: the same arguments give the same picture (no flicker)",0);
    }
    printf("%s\n",fail?"SELFTEST FAILED":"selftest passed");
    return fail?1:0;
  }
}
