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

#include "logging.h"

#include <QDebug>
#include <QTextStream>
#include <QFileInfo>
#include <QStringList>
#include <QDir>
#include "ui_loggingform.h"


/*! class logFile
  \brief utility class to enable logging facilities

  Create an instance of this class giving the basename of the logfile.
  By default the log is disabled. call setEnabled(true) to enable logging


*/
//logFile logfile;


logFile::logFile() : maskBA(NUMDEBUGLEVELS,false)
{
  lf=nullptr;
  ts=nullptr;
  auxFile=nullptr;
  auxTs=nullptr;
#ifdef ENABLELOGGING
  lf=new QFile;
#ifdef ENABLEAUX
  auxFile=new QFile;
#endif
#endif
  // the defaults of readSettings(), which only runs after open()
  enabled=false;
  outputDebug=false;
  deduplicate=true;
  debugRef=false;
  timestamp=false;
  logCount=0;
  savedLogEntry="";
  savedPosMask=0;
}

/*!
  creates logfile with name=logname, and opens it for writing
*/

#ifdef ENABLELOGGING
bool logFile::open(QString logname)
{

  lf->setFileName(QDir::homePath()+"/"+logname);
#ifdef ENABLEAUX
  auxFile->setFileName(QDir::homePath()+"/aux_"+logname);
#endif
  return reopen();

}
#else
bool logFile::open(QString ) { return true;}
#endif


/*!
  closes the logfile
*/

logFile::~logFile()
{
  close();
}

void logFile::close()
{
#ifdef ENABLELOGGING
  if(ts==nullptr) return; // not open, or closed already
  errorOut() << "closing logfile";
  add("End of logfile",LOGALL); // also writes the repeat count of the last message
  add("....,",LOGALL);
  mutex.lock();
  enabled=false;
  delete ts;
  ts=nullptr;
  lf->close();
#ifdef ENABLEAUX
  delete auxTs;
  auxTs=nullptr;
  auxFile->close();
#endif
  mutex.unlock();
#endif
}

void logFile::reset()
{
  close();
  reopen();
}

bool logFile::reopen()
{
#ifdef ENABLELOGGING
  setEnabled(false);
  QFileInfo finf(*lf);
#ifdef ENABLEAUX
  QFileInfo finfaux(*auxFile);
#endif
  errorOut() << "opening logfile--: " << finf.absoluteFilePath();
  if(!lf->open(QIODevice::WriteOnly))
    {
      errorOut() << "logfile creation failed";
      return false;
    }
#ifdef ENABLEAUX
  errorOut() << "opening logfile: " << finfaux.absoluteFilePath();
  if(!auxFile->open(QIODevice::WriteOnly))
    {
      errorOut() << "auxiliary file creation failed";
      lf->close();
      return false;
    }
#endif
  setEnabled(true);
  ts= new QTextStream( lf );
#ifdef ENABLEAUX
  auxTs= new QTextStream( auxFile);
#endif
  savedLogEntry="";
  logCount=0;
  timer.start();
  *ts<< "Time \tElapsed  \t  Level  \t  Count\t          Info\n";
  ts->flush();
#endif
  return true;
}

/*!
  \brief Writes to the logfile

  An entry is written, and flushed, the moment it arrives, so the file is complete when the program hangs or crashes (#233).
  With deduplication on, an identical message that directly follows its twin is not written again: the number of repetitions
  is written as one line when another message arrives (or the log is closed).
*/

#ifdef ENABLELOGGING
// the caller holds the mutex
void logFile::writeLine(const QString &message, short unsigned int posMask, int count)
{
  QString tempStr,tempStr_qd;
  QString elapsed=QString("%1 ").arg(timer.restart(),5);
  QString clock=QTime::currentTime().toString("HH:mm:ss:zzz ");
  if(posMask==LOGALL)
    {
      tempStr=QString("%1\t%2\tALL     \t%3\t%4\n").arg(clock).arg(elapsed).arg(count).arg(message);
      if(timestamp) tempStr_qd=QString("%1 %2 ALL      %3 %4").arg(clock).arg(elapsed).arg(count).arg(message);
      else  tempStr_qd=QString("ALL      %1 %2").arg(count).arg(message);
    }
  else
    {
      tempStr=QString("%1\t%2\t%3\t%4\t%5\n").arg(clock).arg(elapsed).arg(levelStr[posMask]).arg(count).arg(message);
      if(timestamp) tempStr_qd=QString("%1 %2 %3 %4 %5").arg(clock).arg(elapsed).arg(levelStr[posMask]).arg(count).arg(message);
      else tempStr_qd=QString("%1 %2 %3").arg(levelStr[posMask]).arg(count).arg(message);
    }
  *ts << tempStr;
  ts->flush();
  lf->flush();
  if(outputDebug) qDebug() << tempStr_qd;
}

void logFile::add(QString message, short unsigned int posMask)
{
  if(!(posMask==LOGALL)) // always show messages with DBALL
    {
      if (!maskBA[posMask]) return;
    }
  if (!enabled) return;
  QMutexLocker locker(&mutex);
  if(ts==nullptr) return;
  if(deduplicate && (logCount>0) && (message==savedLogEntry) && (posMask==savedPosMask))
    {
      logCount++;
      return;
    }
  if(logCount>1) // the previous message came again, the count is the number of repetitions
    {
      writeLine("(previous message repeated)",savedPosMask,logCount-1);
    }
  writeLine(message,posMask,1);
  savedLogEntry=message;
  savedPosMask=posMask;
  logCount=1;
}
#else
void logFile::add(QString ,short unsigned int) {}
#endif

void logFile::add(const char *fileName, const char *functionName, int line, QString t, short unsigned int posMask)
{
  QString s;
  QFileInfo finfo(fileName);

  if(debugRef)
    {
      s=QString(finfo.fileName())+":"+QString(functionName)+":"+QString::number(line)+" ";
    }
  s+=t;
  if(s[0]=='\t')
    {
      s.remove(0,1);
    }
  add(s,posMask);
}



#ifdef ENABLEAUX
void logFile::addToAux(QString t)
{
  if (!enabled) return;
  mutex.lock();
  *auxTs << t << "\n";
  auxTs->flush();
  auxFile->flush();
  mutex.unlock();
}
#else
void logFile::addToAux(QString ){}
#endif
/*!
  if enable=true logging will be performed
  \return previous logging state (true if logging was enabled)
*/

bool logFile::setEnabled(bool enable)
{
  bool t=enabled;
  enabled=enable;
  return t;
}

void logFile::maskSelect(QWidget *wPtr)
{
  int i,j;
  QDialog lf(wPtr);
  QCheckBox *cb;
  //  QTableWidgetItem *item;
  Ui::loggingForm ui;
  ui.setupUi(&lf);
  ui.maskTableWidget->setRowCount((NUMDEBUGLEVELS+1)/2);
  for(i=0;i<ui.maskTableWidget->rowCount();i++)
    {
      for(j=0;(j<2)&(i*2+j<NUMDEBUGLEVELS);j++)
        {
          cb=new QCheckBox(levelStr[i*2+j]);
          cb->setChecked(maskBA[i*2+j]);
          ui.maskTableWidget->setCellWidget(i,j,cb);
        }
    }
  ui.debugCheckBox->setChecked(outputDebug);
  ui.debugRefCheckBox->setChecked(debugRef);
  ui.timestampCheckBox->setChecked(timestamp);
  ui.deduplicateCheckBox->setChecked(deduplicate);

  if(lf.exec()==QDialog::Accepted)
    {
      for(i=0;i<ui.maskTableWidget->rowCount();i++)
        {
          for(j=0;(j<2)&(i*2+j<NUMDEBUGLEVELS);j++)
            {
              cb=(QCheckBox *)ui.maskTableWidget->cellWidget(i,j);
              maskBA[i*2+j]=cb->isChecked();
            }
        }
      outputDebug=ui.debugCheckBox->isChecked();
      deduplicate=ui.deduplicateCheckBox->isChecked();
      //Debug message includes reference
      debugRef=ui.debugRefCheckBox->isChecked();
      timestamp=ui.timestampCheckBox->isChecked();
      writeSettings();
    }
}

void logFile::readSettings()
{
  QBitArray ba;
  QSettings qSettings;
  qSettings.beginGroup ("logging");
  maskBA=qSettings.value("maskBA",QBitArray(NUMDEBUGLEVELS,false)).toBitArray();
  if(maskBA.size()<NUMDEBUGLEVELS)
    {
      maskBA=QBitArray(NUMDEBUGLEVELS,false);
    }
  outputDebug=qSettings.value("outputDebug",false).toBool();
  debugRef=qSettings.value("debugRef",false).toBool();
  deduplicate=qSettings.value("deduplicate",true).toBool();
  timestamp=qSettings.value("timestamp",false).toBool();
  qSettings.endGroup();
}

void logFile::writeSettings()
{
  QSettings qSettings;
  qSettings.beginGroup ("logging");
  qSettings.setValue ( "maskBA", maskBA);
  qSettings.setValue("outputDebug",outputDebug);
  qSettings.setValue("debugRef",debugRef);
  qSettings.setValue ( "deduplicate", deduplicate);
  qSettings.setValue ( "timestamp", timestamp);
  qSettings.endGroup();
}


