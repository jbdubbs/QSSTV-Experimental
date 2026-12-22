/**************************************************************************
*   Copyright (C) 2000-2019 by Johan Maes                                 *
*   on4qz@telenet.be                                                      *
*   https://www.qsl.net/o/on4qz                                           *
*                                                                         *
*   This program is free software; you can redistribute it and/or modify  *
*   it under the terms of the GNU General Public License as published by  *
*   the Free Software Foundation; either version 2 of the License, or     *
*   (at your option) any later version.                                   *
*                                                                         *
*   This program is distributed in the hope that it will be useful,       *
*   but WITHOUT ANY WARRANTY; without even the implied warranty of        *
*   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the         *
*   GNU General Public License for more details.                          *
*                                                                         *
*   You should have received a copy of the GNU General Public License     *
*   along with this program; if not, write to the                         *
*   Free Software Foundation, Inc.,                                       *
*   59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.             *
***************************************************************************/

#ifndef BUFFERMANAG_H
#define BUFFERMANAG_H
#include <string.h>

#include <QMutex>
#include <QDebug>


template <class T,unsigned int N> class buffer
{
public:
  buffer()
  {
    memblock=new T[1<<N];
    reset();
  }
  ~buffer()
  {
    delete [] memblock;
  }

  unsigned int count()
  {
    mutex.lock();
    unsigned int c=countNoLock();
    mutex.unlock();
    return c;
  }
  unsigned int spaceLeft()
  {
    mutex.lock();
    unsigned int s=spaceLeftNoLock();
    mutex.unlock();
    return s;
  }
  unsigned int getBufferSize() {return (1<<N);}
  bool get(T &v)
  {
    mutex.lock();
    if(writeIndex==readIndex)
      {
        mutex.unlock();
        return false;
      }
    v=memblock[readIndex++];
    readIndex&= ((1<<N)-1);
    mutex.unlock();
    return true;
  }
  bool get(T *cp,unsigned int len)
  {
    int i;
    mutex.lock();
    if(len>countNoLock())
      {
        mutex.unlock();
        return false;
      }
    for(i=0;i<len;i++)
      {
        cp[i]=memblock[readIndex++];
        readIndex&= ((1<<N)-1);
      }

    mutex.unlock();
    return true;
  }
  bool put(T v)
  {
    mutex.lock();
    if(((writeIndex+1)&((1<<N)-1))==readIndex)
      {
        mutex.unlock();
        return false;
      }
    memblock[writeIndex++]=v;
    writeIndex&= ((1<<N)-1);
    mutex.unlock();
    return true;
  }

  bool put(T *cp,unsigned int len)
  {
    unsigned int i;
    mutex.lock();

    if(len>spaceLeftNoLock())
      {
        mutex.unlock();
        return false;
      }
    for(i=0;i<len;i++)
      {
        memblock[writeIndex++]=cp[i];
        writeIndex&= ((1<<N)-1);
      }
    mutex.unlock();
    return true;
  }

  void putNoCheck(T *cp,unsigned int len) // no boundary check performed
  {
    mutex.lock();
    // a block may straddle the end of the ring: copy it in two pieces
    unsigned int first=(1<<N)-writeIndex;
    if(first>len) first=len;
    memcpy(&memblock[writeIndex],cp,first*sizeof(T));
    if(first<len) memcpy(memblock,cp+first,(len-first)*sizeof(T));
    writeIndex+=len;
    writeIndex&= ((1<<N)-1);
    mutex.unlock();
  }

  // write len values at the ring index idx (wrapping), without moving the write index: for filling data behind it
  void putAt(unsigned int idx,const T *cp,unsigned int len)
  {
    mutex.lock();
    idx&=((1<<N)-1);
    unsigned int first=(1<<N)-idx;
    if(first>len) first=len;
    memcpy(&memblock[idx],cp,first*sizeof(T));
    if(first<len) memcpy(memblock,cp+first,(len-first)*sizeof(T));
    mutex.unlock();
  }
  // read len values from the ring index idx (wrapping), without moving the read index
  void copyAt(unsigned int idx,T *dst,unsigned int len)
  {
    mutex.lock();
    idx&=((1<<N)-1);
    unsigned int first=(1<<N)-idx;
    if(first>len) first=len;
    memcpy(dst,&memblock[idx],first*sizeof(T));
    if(first<len) memcpy(dst+first,memblock,(len-first)*sizeof(T));
    mutex.unlock();
  }

  void reset()
  {
    mutex.lock();
    readIndex=0;
    writeIndex=0;
    mutex.unlock();
  }

  void fill(T f)
  {
    mutex.lock();
    for(int i=0; i< (1<<N) ;i++) memblock[i]=f;
    mutex.unlock();
  }
  /** the last n values that were put in (up to the write index), whether they were read or not: the history of what went through. The
   *  caller knows that n values have been put in since the last reset. */
  void copyLast(T *dst,unsigned int n)
  {
    mutex.lock();
    const unsigned int mask=(1<<N)-1;
    if(n>mask) n=mask;
    const unsigned int start=(writeIndex-n)&mask;
    unsigned int first=(1<<N)-start;
    if(first>n) first=n;
    memcpy(dst,&memblock[start],first*sizeof(T));
    if(first<n) memcpy(dst+first,memblock,(n-first)*sizeof(T));
    mutex.unlock();
  }
  T *readPointer() { return &memblock[readIndex];}
  T *writePointer() { return &memblock[writeIndex];}
  T *basePointer() { return memblock;}

  unsigned int getReadIndex() { return readIndex;}
  unsigned int getWriteIndex() { return writeIndex;}
  bool skip(unsigned int s)
  {
    mutex.lock();
    if(s>countNoLock())
      {
        mutex.unlock();
        return false;
      }
    readIndex+=s;
    readIndex&= ((1<<N)-1);
    mutex.unlock();
    return true;
  }
  bool rewind(unsigned int s)
  {
    mutex.lock();
    if(s>spaceLeftNoLock())
      {
        mutex.unlock();
        return false;
      }

    readIndex-=s;
    readIndex&= ((1<<N)-1);
    mutex.unlock();
    return true;
  }
  // no check is made if space available
  bool advance(unsigned int s)
  {
    mutex.lock();
    writeIndex+=s;
    writeIndex&= ((1<<N)-1);
    mutex.unlock();
    return true;
  }

  void setReadIndex(unsigned int idx)
  {
    idx&= ((1<<N)-1);
    readIndex=idx;
  }


  T at(unsigned int i)
  {
    i&=((1<<N)-1);
    return memblock[i];
  }
  void copy(T *dst,int len)
  {
    mutex.lock();
    for(int i=0; i< len ;i++) dst[i]=memblock[(readIndex+i)&((1<<N)-1)];
    mutex.unlock();
  }
  void copyNoCheck(T *dst,int len)
  {
    mutex.lock();
    // a block may straddle the end of the ring: copy it in two pieces
    unsigned int first=(1<<N)-readIndex;
    if(first>(unsigned int)len) first=len;
    memcpy(dst,&memblock[readIndex],first*sizeof(T));
    if(first<(unsigned int)len) memcpy(dst+first,memblock,(len-first)*sizeof(T));
    readIndex+=len;
    readIndex&= ((1<<N)-1);
    mutex.unlock();
  }

private:
  // count()/spaceLeft() as (writeIndex-readIndex) math, for callers that
  // already hold mutex -- QMutex isn't reentrant, so the public,
  // lock-taking count()/spaceLeft() below would deadlock if called from
  // inside get()/put()/skip()/rewind(), which is why those use these
  // instead.
  unsigned int countNoLock()
  {
    return ((writeIndex-readIndex)& ((1<<N)-1));
  }
  unsigned int spaceLeftNoLock()
  {
    return ((1<<N)-countNoLock()-1);
  }

  T *memblock;
  unsigned int readIndex;
  unsigned int writeIndex;
  QMutex mutex;
};


#endif
