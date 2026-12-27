// CAT restart (issue #211): a start that fails (wrong radio model, a port the radio does not answer on) must let go of everything, so a
// corrected start works at once and no handle or file descriptor is left behind. The REAL rigControl, no window, Hamlib's dummy rig for
// the good start and a pseudo terminal as the serial port of a real model for the bad one. An emulated Yaesu behind a pseudo terminal
// shows the port settings each Handshake choice gives, and that a radio which stays silent is reported (issue #250).
//   app
// Built and run by tests/catrestart/app.sh against an existing build-cmake tree (it links the application's object files).
#include <QtTest>
#include <QtWidgets>
#include <cstdio>
#include <cstdlib>
#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <unistd.h>
#include <atomic>
#include <thread>
#include "appglobal.h"
#include "rigcontrol.h"

static int passed = 0, failed = 0;
static void check(bool ok, const QString &what)
{
  printf("  %s %s\n", ok ? "ok  " : "FAIL", qPrintable(what));
  ok ? passed++ : failed++;
}

static int openFds()
{
  int n = 0;
  if (DIR *d = opendir("/proc/self/fd")) { while (readdir(d)) n++; closedir(d); }
  return n;
}

// a Yaesu behind a pseudo terminal: it answers the queries of the FTDX10, or says nothing at all
class fakeYaesu
{
public:
  explicit fakeYaesu(bool answers)
  {
    master = posix_openpt(O_RDWR | O_NOCTTY);
    grantpt(master); unlockpt(master);
    path = QString::fromLocal8Bit(ptsname(master));
    thread = std::thread([this, answers] { run(answers); });
  }
  ~fakeYaesu() { stop = true; thread.join(); close(master); }
  //! the settings the program gave the port
  termios port() const { termios t = {}; tcgetattr(master, &t); return t; }
  QString path;

private:
  void run(bool answers)
  {
    static const char *replies[][2] = {{"PS", "PS1;"}, {"ID", "ID0761;"}, {"AI", "AI0;"}, {"TX", "TX0;"}, {"FA", "FA014230000;"},
                                       {"FB", "FB007040000;"}, {"VS", "VS0;"}, {"FT", "FT0;"}, {"ST", "ST0;"}, {"MD0", "MD02;"}};
    QByteArray buffer;
    while (!stop)
      {
        pollfd p = {master, POLLIN, 0};
        char data[256];
        const ssize_t n = (poll(&p, 1, 20) > 0 && (p.revents & POLLIN)) ? read(master, data, sizeof(data)) : 0;
        if (n <= 0) { usleep(5000); continue; }   // nobody has the other end open
        buffer.append(data, int(n));
        for (int end; (end = buffer.indexOf(';')) >= 0; buffer.remove(0, end + 1))
          for (const auto &r : replies)
            if (answers && buffer.left(end) == r[0] && write(master, r[1], strlen(r[1])) < 0) return;
      }
  }
  int master = -1;
  std::thread thread;
  std::atomic<bool> stop{false};
};

// init() and disable() only queue the work for the CAT thread: wait for it
static bool start(rigControl *rc)
{
  rc->init();
  return QTest::qWaitFor([&] { return !rc->connecting(); }, 60000) && rc->enabled();
}
static void stop(rigControl *rc)
{
  rc->disable();
  QTest::qWaitFor([&] { return rc->idle(); }, 60000);
}

static QString entryFor(rigControl &rc, const QString &mfg, const QString &model)
{
  QComboBox cb;
  rc.getRadioList(&cb);
  for (int i = 0; i < cb.count(); i++)
    if (cb.itemText(i).endsWith(" " + mfg + "," + model)) return cb.itemText(i);
  return QString();
}

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IOLBF, 0);
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);

  rigControl *rc = new rigControl(0);
  const QString dummy = entryFor(*rc, "Hamlib", "Dummy");
  const QString icom = entryFor(*rc, "Icom", "IC-7300");
  check(!dummy.isEmpty() && !icom.isEmpty(), "the radio list has the dummy rig and the IC-7300");
  if (dummy.isEmpty() || icom.isEmpty()) return 2;

  // a pseudo terminal stands for the serial port of a radio that does not answer
  int master = posix_openpt(O_RDWR | O_NOCTTY);
  grantpt(master); unlockpt(master);
  const QString pty = QString::fromLocal8Bit(ptsname(master));

  scatParams *cp = rc->params();
  cp->enableCAT = true;
  cp->baudrate = 19200; cp->databits = 8; cp->stopbits = 1; cp->parity = "None"; cp->handshake = "None";
  cp->pttType = RIG_PTT_NONE; cp->enableXMLRPC = false; cp->enableSerialPTT = false;

  cp->radioModel = dummy;
  cp->serialPort = pty;
  check(start(rc), "the dummy rig starts");
  double f = 0;
  check(rc->getFrequency(f), "and answers");
  printf("\n== a radio that does not answer: nothing is left open\n");
  cp->radioModel = icom;
  cp->civAddress = "94";
  // a new terminal for each try: a terminal that was opened once stays exclusive for as long as its master is open
  QStringList ptys;
  for (int i = 0; i < 3; i++)
    {
      const int m = posix_openpt(O_RDWR | O_NOCTTY);
      grantpt(m); unlockpt(m);
      ptys << QString::fromLocal8Bit(ptsname(m));
    }
  QTest::qWaitFor([&] { return rc->idle(); }, 60000);
  const int before = openFds();
  for (int i = 0; i < 3; i++)
    {
      cp->serialPort = ptys.at(i);
      const bool ok = start(rc);
      printf("  (try %d: %s %s)\n", i + 1, ok ? "opened" : "failed", qPrintable(rc->initError));
    }
  const int after = openFds();
  check(after <= before, QString("no descriptor is left behind (%1 before, %2 after)").arg(before).arg(after));
  cp->radioModel = dummy;
  check(start(rc), "the dummy rig works again afterwards");

  printf("\n== a radio that is not in the list (Hamlib itself would end the program)\n");
  cp->radioModel = "99999 Nobody,Nothing";
  check(!start(rc), "an unknown model fails");
  check(!rc->enabled() && !rc->initError.isEmpty(), "CAT is off and the reason is kept");
  cp->radioModel = dummy;
  check(start(rc), "the corrected start (dummy rig) works at once");
  check(rc->initError.isEmpty(), "the old reason is gone");


  printf("\n== handshake, and a radio that stays silent (issue #250)\n");
  const QString yaesu = entryFor(*rc, "Yaesu", "FTDX-10");
  check(!yaesu.isEmpty(), "the radio list has the FTDX-10, whose own setting is hardware handshake");
  cp->radioModel = yaesu;
  cp->baudrate = 38400;
  struct { const char *choice; bool rtscts, xonxoff; } choices[] =
    {{"Default", true, false}, {"None", false, false}, {"Hardware", true, false}, {"XOn/XOff", false, true}};
  for (const auto &c : choices)
    {
      fakeYaesu radio(true);
      cp->serialPort = radio.path;
      cp->handshake = c.choice;
      const bool ok = start(rc);
      const termios t = radio.port();
      check(ok && rc->initError.isEmpty(), QString("%1: the radio answers, nothing is reported").arg(c.choice));
      check(bool(t.c_cflag & CRTSCTS) == c.rtscts && bool(t.c_iflag & (IXON | IXOFF)) == c.xonxoff,
            QString("%1: RTS/CTS %2, XON/XOFF %3").arg(c.choice, (t.c_cflag & CRTSCTS) ? "on" : "off", (t.c_iflag & (IXON | IXOFF)) ? "on" : "off"));
      stop(rc);
    }
  {
    fakeYaesu radio(true);
    cp->serialPort = radio.path;
    cp->handshake = "Default";
    cp->pttType = RIG_PTT_SERIAL_RTS;
    start(rc);
    // a pseudo terminal has no RTS line to key, so the start may fail there; Hamlib's account of the port setup is in the reason then
    const bool noHandshake = rc->enabled() ? !(radio.port().c_cflag & CRTSCTS) : rc->initError.contains("Handshake=None");
    check(noHandshake, "Default with PTT by RTS: the line is left for PTT, not for handshake");
    stop(rc);
    cp->pttType = RIG_PTT_NONE;
  }
  {
    fakeYaesu radio(false);
    cp->serialPort = radio.path;
    const bool ok = start(rc);
    check(ok && rc->enabled(), "a silent radio: the connection stays (keying may still work)");
    check(rc->initError.contains("does not answer"), "and it is reported: " + rc->initError);
    double fr = 0;
    check(!rc->getFrequency(fr), "no frequency is shown");
    stop(rc);
  }
  {
    fakeYaesu radio(true);
    cp->serialPort = radio.path;
    check(start(rc) && rc->initError.isEmpty(), "the radio answers again: the report is gone");
    stop(rc);
  }
  cp->radioModel = dummy;
  cp->serialPort = pty;
  cp->handshake = "None";
  start(rc);

  printf("\n== switching CAT off, and quitting\n");
  rc->disable();
  check(!rc->enabled(), "disable() turns it off");
  rc->disable();
  check(!rc->enabled(), "a second disable() does nothing");
  delete rc;   // used to clean up the handle a second time
  check(true, "the destructor after disable() survives");

  rc = new rigControl(0);
  rc->params()->enableCAT = true;
  rc->params()->radioModel = "99999 Nobody,Nothing";
  start(rc);
  delete rc;
  check(true, "the destructor after a failed start survives");

  printf("\n%d passed, %d failed\n", passed, failed);
  fflush(stdout);
  _exit(failed ? 1 : 0);
}
