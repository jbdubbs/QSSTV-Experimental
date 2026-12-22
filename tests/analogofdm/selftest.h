// Checks of the modules of the analog OFDM modes that do not need a radio channel (included by ofdmloop.cpp).
#pragma once
namespace
{
  int selfTest()
  {
    int fail=0;
    auto check=[&](bool ok,const char *what,double v) {printf("  %s %s (%.3f)\n",ok?"ok  ":"FAIL",what,v); if(!ok) fail++;};
    const aofdm::Config &cfg=aofdm::ssbConfig();
    QImage src=loadImage("card");
    std::vector<uint8_t> rgb; toRgb(src,rgb);

    // the transform alone: only the chroma averaging loses anything
    {
      std::vector<uint8_t> gray(rgb.size());              // grey picture: no chroma to lose, so the transform itself has to be exact
      for(size_t i=0;i<rgb.size();i+=3) gray[i]=gray[i+1]=gray[i+2]=(uint8_t)(0.299*rgb[i]+0.587*rgb[i+1]+0.114*rgb[i+2]);
      double db=0,pv=0; selfTransform(gray,&db,&pv);
      check(db>45.0,"transform analysis/synthesis round trip of a grey picture, dB",db);
      check(std::fabs(pv-1.0)<1e-6,"transform keeps the energy (orthogonal): coefficient energy / pixel energy",pv);
    }
    // the schedule is deterministic, and its checksum is the same in every build and on every machine
    {
      const uint32_t a=aofdm::scheduleChecksum(cfg,30),b=aofdm::scheduleChecksum(cfg,30);
      check(a==b,"schedule checksum repeatable",(double)a);
      printf("       SSB schedule checksum (30 symbols) 0x%08X  FM 0x%08X\n",a,aofdm::scheduleChecksum(aofdm::fmConfig(),30));
      check(aofdm::configForVis(aofdm::ssbConfig().visCode)==&aofdm::ssbConfig() && aofdm::configForVis(aofdm::fmConfig().visCode)==&aofdm::fmConfig(),"VIS codes name their configurations",0);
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
    printf("%s\n",fail?"SELFTEST FAILED":"selftest passed");
    return fail?1:0;
  }
}
