#ifndef RXTRACE_H
#define RXTRACE_H

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <cstdio>

/**
 * Receiver diagnostic (issue #135): with QSSTV_RX_TRACE=<file> in the environment, the sync processor and the receiver
 * write one tab-separated line per event (UTC time, event, fields) to that file: pictures detected, display freezes,
 * resynchronisations, sync lost, pictures saved or discarded, and a minute-by-minute count of sync-like pulses. Without the
 * variable nothing is written and the cost is one test of a flag.
 */

inline FILE *rxTraceFile()
{
  static FILE *f=[]() -> FILE *
  {
    QByteArray path=qgetenv("QSSTV_RX_TRACE");
    return path.isEmpty() ? nullptr : fopen(path.constData(),"a");
  }();
  return f;
}

inline bool rxTraceOn()
{
  return rxTraceFile()!=nullptr;
}
/**
 * Samples by which the receiver runs behind its input (the noise blanker holds back one stripe, dsp/noiseblanker.h). Times in the trace
 * (t=, end=, peak_t=, the sample counters of PULSE) are given in the time of the input audio, so they are this much smaller than the
 * receiver's own sample counter. Only until the receiver first resets its counters (after a picture they count from the reset, where
 * the delay plays no part): set by sstvRx::init(), cleared by sstvRx::resetParams().
 */
inline unsigned int &rxTraceLatency()
{
  static unsigned int v=0;
  return v;
}

/**
 * With QSSTV_RX_TRACE_PULSES set as well, every sync pulse the pulse detector accepts (PULSE) and every event of the sync train
 * detector (TPEAK) is traced with its position in the sample counter. For measuring how the two line up (the delays of
 * syncTrainDetector::pulseDelayMs); a lot of lines.
 */
inline bool rxTracePulses()
{
  static const bool on=rxTraceOn() && qEnvironmentVariableIsSet("QSSTV_RX_TRACE_PULSES");
  return on;
}

inline void rxTrace(const char *event,const QString &fields)
{
  FILE *f=rxTraceFile();
  if(!f) return;
  fprintf(f,"%s\t%s\t%s\n",qPrintable(QDateTime::currentDateTimeUtc().toString("yyyy-MM-dd'T'HH:mm:ss.zzz")),event,qPrintable(fields));
  fflush(f);
}

#endif // RXTRACE_H
