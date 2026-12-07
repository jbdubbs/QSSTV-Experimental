// Audio that never reaches the sound output is counted (issue #229), with the real soundBase / synthesizer objects and a fake
// sound device:
//   app <scratch-dir>
// A DRM transmission whose sound device stopped, or whose buffer ran dry, used to end silently early: the sound thread threw the
// frames away (write() < 0) or ended playback for good (empty ring), the transmitter went on and sent the closing text, and the
// operator was told nothing. soundBase::txFramesLost / txFramesDropped / txUnderruns now say what was lost.
// Built and run by tests/txaudioloss/app.sh against an existing build-cmake tree (it links the application's object files).
#include <QtTest>
#include <QtWidgets>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
#include "appglobal.h"
#include "soundbase.h"
#include "synthes.h"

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

// A sound device that takes every frame, until failAfter frames have been taken: then write() fails, as a stopped sink does.
class fakeSound : public soundBase
{
public:
  qint64 failAfter = -1;      // -1: never fails
  qint64 taken = 0;
  bool init(int) override { soundDriverOK = true; return true; }
  int read(int &) override { return 0; }
  int write(uint numFrames) override
  {
    if (failAfter >= 0 && taken >= failAfter) return -1;
    taken += numFrames;
    QThread::usleep(numFrames * 1000000LL / BASESAMPLERATE / 20);   // 20 times real time keeps the test short
    return numFrames;
  }
  void flushCapture() override {}
  void flushPlayback() override {}
  void closeDevices() override {}
  void waitPlaybackEnd() override {}
};

static bool waitFor(std::function<bool()> cond, int ms)
{
  QElapsedTimer t;
  t.start();
  while (!cond() && t.elapsed() < ms) QTest::qWait(5);
  return cond();
}

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IOLBF, 0);
  if (argc < 2) return 2;
  const QString scratch = argv[1];
  qputenv("HOME", scratch.toLocal8Bit());
  qputenv("XDG_CONFIG_HOME", (scratch + "/config").toLocal8Bit());
  qputenv("XDG_DATA_HOME", (scratch + "/data").toLocal8Bit());
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QCoreApplication::setOrganizationName("qsstv-app-test");
  QCoreApplication::setApplicationName("qsstv-app-test");
  QApplication app(argc, argv);
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, scratch + "/settings");
  globalInit();

  const int block = 4800;           // 0.1 s of audio per writeBuffer() call
  quint32 buf[4800];
  fakeSound *snd = new fakeSound;
  soundIOPtr = snd;
  snd->init(BASESAMPLERATE);
  snd->start();
  synthesizer syn(48000.0);

  auto send = [&](int blocks, int pauseMs)
  {
    for (int i = 0; i < blocks; i++)
    {
      for (int k = 0; k < block; k++) buf[k] = 1000;
      syn.writeBuffer(buf, block);
      if (pauseMs) QTest::qWait(pauseMs);
    }
  };

  printf("== a device that takes everything\n");
  snd->failAfter = -1; snd->taken = 0;
  check(snd->startPlayback(), "playback starts");
  send(30, 0);                                       // 3 s
  soundBase::txFileDone = true;                      // what txFunctions::waitEnd() does after the last sample
  check(waitFor([&] { return !snd->isPlaying(); }, 10000), "playback ends after the transmission");
  check(snd->txFramesLost == 0 && snd->txFramesDropped == 0 && snd->txUnderruns == 0,
        QString("nothing lost (lost %1, dropped %2, underruns %3)").arg(snd->txFramesLost.load()).arg(snd->txFramesDropped.load()).arg(snd->txUnderruns.load()));
  check(snd->txFramesPlayed == 30 * block, QString("all %1 frames played (%2)").arg(30 * block).arg(snd->txFramesPlayed.load()));
  check(snd->txLostSeconds() == 0, "no lost seconds reported");

  printf("\n== a device that stops after 1 s\n");
  snd->failAfter = 48000; snd->taken = 0;
  check(snd->startPlayback(), "playback starts");
  send(30, 0);
  soundBase::txFileDone = true;
  check(waitFor([&] { return !snd->isPlaying(); }, 10000), "playback ends");
  const double lost = snd->txLostSeconds();
  check(lost > 1.95 && lost < 2.05, QString("2 s lost of the 3 s sent, the frames refused and those still queued (%1 s)").arg(lost));
  check(snd->txFramesLost > 0, "the frames the device refused are counted as lost");

  printf("\n== a transmitter that falls behind: the buffer runs dry before the end\n");
  snd->failAfter = -1; snd->taken = 0;
  check(snd->startPlayback(), "playback starts");
  send(10, 0);                                       // 1 s, played at once (20 times real time)
  QTest::qWait(600);                                 // the transmitter stalls: the ring empties
  check(waitFor([&] { return !snd->isPlaying(); }, 5000), "playback ended on the empty buffer");
  check(snd->txUnderruns == 1, QString("one underrun counted (%1)").arg(snd->txUnderruns.load()));
  send(20, 0);                                       // the transmitter goes on: nobody plays it
  check(snd->txFramesDropped > 0, QString("frames the ring could no longer hold are counted as dropped (%1)").arg(snd->txFramesDropped.load()));
  check(snd->txLostSeconds() > 1.95 && snd->txLostSeconds() < 2.05, QString("2 s reported lost, dropped and still queued (%1 s)").arg(snd->txLostSeconds()));

  printf("\n== a new transmission starts from zero\n");
  check(snd->startPlayback(), "playback starts");
  check(snd->txFramesLost == 0 && snd->txFramesDropped == 0 && snd->txUnderruns == 0 && snd->txFramesPlayed == 0, "the counters are reset");
  soundBase::txFileDone = true;

  finish();
}
