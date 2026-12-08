// The log gets an entry the moment it is logged (issue #233), with the real logFile class (src/utils/logging.cpp):
//   app <scratch-dir>
// Before the fix, with Deduplicate on (the default), each entry waited in memory for the next different message, so the file
// was always one entry behind: a rare message showed up only when the program ended and close() logged "End of logfile".
// Built and run by tests/logwrite/app.sh, which compiles logging.cpp with -DQSSTV_FORCE_LOGGING (a Release build has no log).
#include <QtWidgets>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
#include "logging.h"

logFile *logFilePtr;

static int passed = 0, failed = 0;
static void check(bool ok, const QString &what)
{
  printf("  %s %s\n", ok ? "ok  " : "FAIL", qPrintable(what));
  ok ? passed++ : failed++;
}

[[noreturn]] static void finish()
{
  printf("\n%d passed, %d failed\n", passed, failed);
  fflush(stdout);
  _exit(failed ? 1 : 0);
}

// What is in the file right now, read through a second handle while the log is still open
static QStringList fileLines(const QString &name)
{
  QFile f(QDir::homePath() + "/" + name);
  if (!f.open(QIODevice::ReadOnly)) return QStringList();
  return QString::fromUtf8(f.readAll()).split('\n', Qt::SkipEmptyParts);
}

static int countContaining(const QStringList &l, const QString &s)
{
  int n = 0;
  for (const QString &x : l) if (x.contains(s)) n++;
  return n;
}

static void setFlags(logFile &lf, bool dedup)
{
  QSettings s;
  s.beginGroup("logging");
  QBitArray ba(NUMDEBUGLEVELS, false);
  ba.setBit(LOGRXMAIN, true);
  s.setValue("maskBA", ba);
  s.setValue("deduplicate", dedup);
  s.endGroup();
  lf.readSettings();
}

int main(int argc, char **argv)
{
  QApplication app(argc, argv);
  if (argc < 2) return 2;
  qputenv("HOME", argv[1]);
  QCoreApplication::setOrganizationName("logwrite-test");
  QCoreApplication::setApplicationName("logwrite-test");
  QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, argv[1]);

  const QString name = "test.log";
  {
    logFile lf;
    logFilePtr = &lf;
    lf.open(name);
    setFlags(lf, true);

    printf("a single entry is in the file at once\n");
    addToLog("first rare message", LOGRXMAIN);
    check(countContaining(fileLines(name), "first rare message") == 1, "first message written before any other message");
    check(countContaining(fileLines(name), "\t1\tfirst rare message") == 1, "its count is 1");

    printf("a message of a level that is not ticked stays out\n");
    addToLog("not wanted", LOGTXMAIN);
    check(countContaining(fileLines(name), "not wanted") == 0, "masked level not written");

    printf("repeats are written as one line when another message arrives\n");
    for (int i = 0; i < 5; i++) addToLog("again", LOGRXMAIN);
    check(countContaining(fileLines(name), "again") == 1, "five identical messages: one line so far");
    addToLog("something else", LOGRXMAIN);
    QStringList l = fileLines(name);
    check(countContaining(l, "something else") == 1, "the next message is in the file at once");
    check(countContaining(l, "\t4\t(previous message repeated)") == 1, "the repeat line says 4 repetitions");

    printf("the pending repeats are written at close, and close twice is harmless\n");
    addToLog("last", LOGRXMAIN);
    addToLog("last", LOGRXMAIN);
    lf.close();
    lf.close();
    l = fileLines(name);
    check(countContaining(l, "\t1\t(previous message repeated)") == 1, "close writes the repeat line");
    check(countContaining(l, "End of logfile") == 1 && countContaining(l, "....,") == 1, "End of logfile and the dots are in the file");
    addToLog("after close", LOGRXMAIN);
    check(countContaining(fileLines(name), "after close") == 0, "nothing written after close");

    printf("reset starts a new file\n");
    lf.reopen();
    addToLog("new file", LOGRXMAIN);
    l = fileLines(name);
    check(countContaining(l, "new file") == 1 && countContaining(l, "first rare message") == 0, "reopen truncates and writes at once");

    printf("without deduplication every message is written\n");
    setFlags(lf, false);
    for (int i = 0; i < 3; i++) addToLog("same", LOGRXMAIN);
    check(countContaining(fileLines(name), "same") == 3, "three identical messages: three lines");

    printf("threads do not tear lines\n");
    QList<QThread *> th;
    for (int t = 0; t < 4; t++)
      {
        th << QThread::create([t] { for (int i = 0; i < 200; i++) addToLog(QString("thread %1 line %2").arg(t).arg(i), LOGRXMAIN); });
        th.last()->start();
      }
    for (QThread *t : th) { t->wait(); delete t; }
    l = fileLines(name);
    int ok = 0;
    for (const QString &x : l)
      if (x.contains("thread ")) { if (x.split('\t').size() == 5) ok++; }
    check(ok == 800, QString("800 thread lines, each with five columns (%1)").arg(ok));
    lf.close();
  }
  finish();
}
