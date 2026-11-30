#include "reedsolomoncoder.h"
#include <QFileInfo>
#include <QDebug>
#include "rs.h"
#include "configparams.h"

#define RSBSIZE 255
#define RS_MAX_LABELS (64*1024*1024) // erasure labels (ints) one decode may hold: the stream sizes it (#220)
#define rse32 encode_rs
#define rsd32 eras_dec_rs
#define ENCODE 0
#define DECODE 1

QString rsTypeStr[RST4+1]=
{
  "",
  "rs1",
  "rs2",
  "rs3",
  "rs4"
};

reedSolomonCoder::reedSolomonCoder()
{
}

reedSolomonCoder::~reedSolomonCoder()
{
}

void reedSolomonCoder::init()
{
  ec_buf.clear();  /* pointer to encoding/decoding buffer */
  tr_buf.clear();  /* pointer to transmit-buffer (fread/fwrite) */
  bk_buf.clear();  /* pointer to backup-buffer for resync */

  rs_bsize=0;
  rs_dsize=0;
  bep_size=0;
  sumOfFailures=0;
  uncorrectableFailures=0;
  zeroPositions.clear();
  newZeroPositions.clear();
}


// if the extension is not rs1,rs2 or rs3 then newFilename is set to fn and return value is true

bool reedSolomonCoder::decode(QByteArray &ba,QString fn,QString &newFileName,QByteArray &baFile,QString extension,QList<int> &erasuresArray)
{

  int i,j;
  int startOfSegment,row;
  //  QByteArray *t;

  init();
  origFileName=fn;
  fpin.setFileName(fn);

  if(extension=="rs1") fileType=RST1;
  else if(extension=="rs2") fileType=RST2;
  else if(extension=="rs3") fileType=RST3;
  else if(extension=="rs4") fileType=RST4;
  else
    {
      return false;
    }
  if(ba.size()<7) return false; // the header alone is 7 bytes (#220)
  tr_buf=ba;
  got=tr_buf.size();
  bep_size = got/RSBSIZE;
  if (got % RSBSIZE)
    {
      bep_size++ ;
      tr_buf=tr_buf.leftJustified(bep_size*RSBSIZE,'\0');
    }

  int rest=tr_buf.size()%64;
  if(rest!=0)
    {
      tr_buf=tr_buf.leftJustified(bep_size*RSBSIZE+(64-rest),'\0');


    }
  ec_buf.resize(bep_size*RSBSIZE);
  bk_buf.resize(bep_size*RSBSIZE);

  rs_bsize=RSBSIZE;
  switch (fileType)
    {
    case RST1: rs_dsize=RSDSIZERS1; break;
    case RST2: rs_dsize=RSDSIZERS2; break;
    case RST3: rs_dsize=RSDSIZERS3; break;
    case RST4: rs_dsize=RSDSIZERS4; break;
    case RSTNONE: return false;
    }
  init_rs(rs_dsize);
  // setup erasure info
  numMissing=0;
  if(erasuresArray.count()>=2)  // we have erasure positions
    {
      totalSegments=erasuresArray.at(0);
      segmentLength=erasuresArray.at(1);
      numMissing=erasuresArray.count()-2;
      // totalSegments and segmentLength come from the received stream (#220): the labels are held in a buffer that covers every
      // index the loops below use, and nothing is labeled outside it
      if(totalSegments<=0 || segmentLength<=0) return false;
      const qint64 zeroCount=qMax<qint64>((qint64)segmentLength*totalSegments,(qint64)RSBSIZE*bep_size);
      if(zeroCount>RS_MAX_LABELS) return false;
      zeroPositions.fill(-1,(int)zeroCount);
      newZeroPositions.fill(-1,256*bep_size);
    }
  else
    {
      errorOut() << "no erasure info";
      return false;
    }
  /* now label the erasures positions */
  for (i= 0 ; i < numMissing; i++)
    {
      const int missingIdx=erasuresArray.at(i+2);  // +2 because of header in array
      if(missingIdx<0 || missingIdx>=totalSegments) return false; // a segment that was never announced (#220)
      startOfSegment = missingIdx*segmentLength ;
      for (j=0; j < segmentLength ; j++)
        {
          if(startOfSegment+j>=zeroPositions.size()) return false;
          row = (startOfSegment +j ) / bep_size;
          if(row>=RSBSIZE) continue; // padding of the last segment lies beyond the coded data
          zeroPositions[startOfSegment+j] = row;
        }
    }
  /*  distribute version pa0mbo for the indexes */
  int *pointzero=newZeroPositions.data();
  for (i=0; i < bep_size ; i++)
    {
      for (j=0; j < 255 ; j++)
        {
          *(pointzero++) = zeroPositions.at(j*bep_size + i);
        }
    }

  distribute((_BYTE *)tr_buf.data(),(_BYTE *)ec_buf.data(),bep_size,rs_bsize,DECODE);
  if(!decode_and_write())
    {
      //      fpout.close();
      return false;
    }
  //  fpin.close();
  //  fpout.close();
  //  tr_buf=ec_buf;
  if(uncorrectableFailures>0) return false;
  //  if(fpout.open(QIODevice::ReadOnly)<=0) return false;
  //  tr_buf=fpout.readAll();
  if (bep_size != (((unsigned char) tr_buf[1]) + ((unsigned char) tr_buf[2])*256 ))
    {
      errorOut()<< "problems with bep_size coded in file";
      errorOut() << "bep_size: " << bep_size <<" coded size: " << (((unsigned char) tr_buf[1]) + ((unsigned char) tr_buf[2])*256 ) ;
      errorOut() << "bep_sizeaa: " << bep_size <<" coded size: " << (((unsigned char) ba[1]) + ((unsigned char)ba[2])*256 ) ;
      return false;
    }
  coded_file_size = bep_size*rs_dsize - (int)tr_buf[0];
  if(coded_file_size<0) return false;
  strncpy(coded_file_ext, tr_buf.data()+3,3);
  coded_file_ext[3]=0;


  QFileInfo fileInfo(origFileName);
  QString baseName=rxDRMImagesPath+"/"+fileInfo.completeBaseName();
  baseName.append(".");
  // the RS header only holds a 3 character extension, so "avif" (#108) is sent truncated as "avi"; DRM never carries video
  // the 3 characters come from the received stream: letters and digits only, or the name could leave the directory (#220)
  for(int k=0;k<3;k++)
    {
      const char c=coded_file_ext[k];
      if(!((c>='0'&&c<='9')||(c>='a'&&c<='z')||(c>='A'&&c<='Z'))) return false;
    }
  baseName.append(strcmp(coded_file_ext,"avi")==0 ? "avif" : coded_file_ext);

  tr_buf=tr_buf.right(tr_buf.size()-7);
  tr_buf=tr_buf.left(coded_file_size);

  newFileName=baseName;
  baFile=tr_buf;
  if(uncorrectableFailures>0)
    {
      return false;
    }
  return true;
}


void reedSolomonCoder::distribute(_BYTE *src, _BYTE *dst, int rows, int cols, int reverse)
{
  unsigned int i,j,rc,ri,rl;
  rc=rows*cols;
  ri=0;
  rl = reverse ? cols : rows;


  for(i=0;i<rc;i+=64) // ON4QZ changed from original- > using union gives problems with alignment
    {
      for(j=0;j<64 && i+j<rc;j++)
        {
          *(dst+ri)=*(src+i+j);
          ri+=rl; /* next position in dst */
          if(ri>=rc)
            {
              ri-=rc-1;  /* go around and add one. */
            }
        }
    }

}



/* decode buffer and write to fpout */

bool reedSolomonCoder::decode_and_write()
{

  int i, j;
  int nr_erasures;
  int eras_pos[255];
  tr_buf.clear();

  for(i=0;i<bep_size;i++)
    {
      /* get the erasure positions and their number */
      nr_erasures =0;
      for (j=0; j < rs_bsize ; j++)
        {
          if (newZeroPositions[i*rs_bsize + j] != -1)
            {
              eras_pos[nr_erasures++]= newZeroPositions[i*rs_bsize+j] ;
              if(nr_erasures>(rs_bsize-rs_dsize))
                {
                  return false;
                }
            }
        }
      if(nr_erasures>(rs_bsize-rs_dsize)) nr_erasures=rs_bsize-rs_dsize-1;
      int failure=rsd32(((_BYTE *)ec_buf.data()+(i*rs_bsize)),eras_pos, nr_erasures);
      if (failure>0)
        {
          sumOfFailures+=failure;
        }
      else if (failure==-1)
        {
          uncorrectableFailures++;
          return false;
        }
      tr_buf.append(ec_buf.data()+i*rs_bsize,rs_dsize);
    }
  return true;
}

bool reedSolomonCoder::encode(QByteArray &ba,QString extension,eRSType rsType)
{
  int i,j;
  unsigned char dataByte;
  QByteArray temp;
  QString suffix=extension.leftJustified(3,(char)0);
  tr_buf=ba;
  fileType=rsType;
  rs_bsize=RSBSIZE;
  switch (fileType)
    {
    case RST1: rs_dsize=RSDSIZERS1; break;
    case RST2: rs_dsize=RSDSIZERS2; break;
    case RST3: rs_dsize=RSDSIZERS3; break;
    case RST4: rs_dsize=RSDSIZERS4; break;
    case RSTNONE: return false;
    }
  init_rs(rs_dsize);
  got = tr_buf.size();
  chunks = (got+7) / rs_dsize ;
  if (((got+7) % rs_dsize ) > 0) chunks++ ;
  bep_size=chunks;
  //  ec_buf.resize(bep_size*RSBSIZE);
  ec_buf.clear();
  bk_buf.resize(bep_size*RSBSIZE);

  dataByte = (unsigned char) ( rs_dsize - ( got % rs_dsize)) ; /* surplus in filelength */
  ec_buf.append(dataByte);
  dataByte = (unsigned char) ( chunks % 256) ;
  ec_buf.append(dataByte);
  dataByte = (unsigned char) (chunks/256) ;
  ec_buf.append(dataByte);
  ec_buf.append(suffix.toLatin1().at(0));
  ec_buf.append(suffix.toLatin1().at(1));
  ec_buf.append(suffix.toLatin1().at(2));
  dataByte=0;
  ec_buf.append(dataByte);
  ec_buf.append(tr_buf.left(rs_dsize-7));
  if(ec_buf.size()<rs_dsize) ec_buf.append(QByteArray(rs_dsize-ec_buf.size(),0)); // a short file: the first block is still a whole block (the parity was written past the end of the buffer, #221)
  ec_buf.resize(ec_buf.size()+RSBSIZE-rs_dsize);
  rse32(((_BYTE *)ec_buf.data()),((_BYTE *)ec_buf.data()+(rs_dsize)));
  for (i=1;i<bep_size;i++)
    {
      temp=tr_buf.mid(i*rs_dsize-7,rs_dsize);
      if(temp.size()==0) break;
      ec_buf.append(temp);
      if(temp.size()<rs_dsize)
        {
          for(j=0;j<(rs_dsize-temp.size());j++)
            {
              ec_buf.append((char)0);
            }
        }
      ec_buf.resize(ec_buf.size()+RSBSIZE-rs_dsize);
      rse32(((_BYTE *)ec_buf.data()+i*rs_bsize),((_BYTE *)ec_buf.data()+i*rs_bsize+rs_dsize));
    }
  ba.resize(ec_buf.size());
  distribute((_BYTE *)ec_buf.data(),(_BYTE *)ba.data(),bep_size,rs_bsize,ENCODE);
  return true;
}

