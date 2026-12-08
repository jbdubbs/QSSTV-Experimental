

#ifndef LOGGING_H
#define LOGGING_H
#include <QString>
#include <QFile>
#include <QMutex>
#include <QTime>
#include <QSettings>
#include <QBitArray>
#include "loggingparams.h"

#include <QElapsedTimer>


// QSSTV_FORCE_LOGGING (-D at configure time): the log (Options > Log Settings) in an otherwise normal Release build, for test builds
#if !defined(QT_NO_DEBUG) || defined(QSSTV_FORCE_LOGGING)
#define ENABLELOGGING
#define ENABLEAUX
#endif

#define errorOut() qDebug()
#ifdef ENABLELOGGING
#define addToLog(x,y) logFilePtr->add(__FILE__,__func__,__LINE__,x,y)
//#define addToLog(x,y) logFilePtr->add(__FILE__,__func__,__LINE__,x,y,true)

#else
#define addToLog(x,y) {}
#define addToLog(x,y) {}

#endif



class QTextStream;

class logFile
{
  public:
    logFile();
    logFile(QString logname);
    ~logFile();
    bool open(QString logname);

    void add(const char *fileName, const char *functionName, int line, QString t, short unsigned int posMask);
    void dummyAdd(QString,int) {}
    void addToAux(QString t);
    bool setEnabled(bool e);
    void maskSelect(QWidget *wPtr=nullptr);
    void readSettings();
    void writeSettings();
    void close();
    void reset();
    bool reopen();

  private:
    QFile *lf;
    QTextStream *ts;
    QFile *auxFile;
    QTextStream *auxTs;
    bool enabled;
    QMutex mutex;
    QElapsedTimer timer;
    QBitArray maskBA;
    QString savedLogEntry;
    int logCount;
    int savedPosMask;
    bool outputDebug;
    bool deduplicate;
    bool debugRef;
    bool timestamp;
    void add(QString message, short unsigned int posMask);
    void writeLine(const QString &message, short unsigned int posMask, int count);
};

#endif
