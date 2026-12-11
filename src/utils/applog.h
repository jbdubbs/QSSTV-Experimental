#ifndef APPLOG_H
#define APPLOG_H

#include <QtGlobal>
#include <QString>

/*!
  The log of the program on a phone, where the program's own log (addToLog, a text file in the home folder) is compiled out of release builds.
  A line goes to the Android log (`adb logcat -s qsstv-tx qsstv-audio`) and to a text file in the app's own folder: log/qsstv.log, and
  log/qsstv.log.1 when that grew past 512 KB, so the last megabyte or so is kept. Settings > Advanced > Share log hands the file to another
  app (mail, a messenger), no computer needed. Nothing elsewhere: APPLOG is empty on the other platforms.
*/
#ifdef Q_OS_ANDROID
#include <android/log.h>
//! printf style; the tag says which part of the program wrote it ("qsstv-audio", "qsstv-tx", "qsstv-files" ...)
void appLog(int priority,const char *tag,const char *format,...) __attribute__((format(printf,3,4)));
#define APPLOG(tag,...) appLog(ANDROID_LOG_INFO,tag,__VA_ARGS__)
#define APPLOGW(tag,...) appLog(ANDROID_LOG_WARN,tag,__VA_ARGS__)
//! Starts the file (a line with the version and the phone) and also keeps what Qt itself warns about (qWarning, qCritical); once, early in main()
void appLogStart();
//! A copy of the log, the older file first, for the share sheet; empty when there is none. The file is in the folder the share sheet may read from
QString appLogShareCopy();
#else
#define APPLOG(tag,...) ((void)0)
#define APPLOGW(tag,...) ((void)0)
#endif

#endif // APPLOG_H
