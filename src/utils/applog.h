#ifndef APPLOG_H
#define APPLOG_H

#include <QtGlobal>
#include <QString>
#include "logging.h"   // ENABLELOGGING: a Debug build, or QSSTV_FORCE_LOGGING (-DQSSTV_FORCE_LOGGING in the CMAKE_CXX_FLAGS, or tools/android-release.sh --log)

/*!
  The log of the program on a phone. A line goes to the Android log (`adb logcat -s qsstv-tx qsstv-audio`), always. Where the program's own log
  is compiled in (ENABLELOGGING, like the desktop's: not in a release build unless it is forced for a test build) it also goes to a text file in
  the app's own folder: log/qsstv.log, and log/qsstv.log.1 when that grew past 512 KB, so the last megabyte or so is kept. Settings > Advanced >
  Share log hands the file to another app (mail, a messenger), no computer needed; the row is not there without the log file. Nothing elsewhere:
  APPLOG is empty on the other platforms.
*/
#ifdef Q_OS_ANDROID
#include <android/log.h>
//! printf style; the tag says which part of the program wrote it ("qsstv-audio", "qsstv-tx", "qsstv-files" ...)
void appLog(int priority,const char *tag,const char *format,...) __attribute__((format(printf,3,4)));
#define APPLOG(tag,...) appLog(ANDROID_LOG_INFO,tag,__VA_ARGS__)
#define APPLOGW(tag,...) appLog(ANDROID_LOG_WARN,tag,__VA_ARGS__)
//! true when this build writes the log file and has the Share log row
constexpr bool appLogFileOn()
{
#ifdef ENABLELOGGING
  return true;
#else
  return false;
#endif
}
//! Starts the file (a line with the version and the phone) and also keeps what Qt itself warns about (qWarning, qCritical); once, early in main()
void appLogStart();
//! A copy of the log, the older file first, for the share sheet; empty when there is none. The file is in the folder the share sheet may read from
QString appLogShareCopy();
#else
constexpr bool appLogFileOn() {return false;}
#define APPLOG(tag,...) ((void)0)
#define APPLOGW(tag,...) ((void)0)
#endif

#endif // APPLOG_H
