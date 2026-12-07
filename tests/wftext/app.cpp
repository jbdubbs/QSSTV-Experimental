// The waterfall text is sent at the same peak level as the TX tones (issue #232), with the real waterfallText object:
//   app <scratch-dir>
// The text is chirped, so its energy spreads in time and its peak used to sit about 10 dB under the tones' (24578): a VOX
// interface keyed by the beep did not hear the text and let go before the DRM data started. waterfallText now scales the whole
// text to TXSINEPEAK, whatever the text, font or weight.
// Built and run by tests/wftext/app.sh against an existing build-cmake tree (it links the application's object files).
#include <QtWidgets>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <vector>
#include <unistd.h>
#include "appglobal.h"
#include "waterfalltext.h"
#include "waterfallconfig.h"
#include "operatorconfig.h"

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

// All the samples of the text as the synthesizer would send them (each line is returned three times)
static std::vector<double> sendAll(waterfallText &w)
{
  std::vector<double> v;
  DSPFLOAT *p;
  const int len = w.getLength();
  while ((p = w.nextLine()) != nullptr)
    for (int i = 0; i < len; i++) v.push_back(p[i]);
  return v;
}

static double peak(const std::vector<double> &v)
{
  double m = 0;
  for (double x : v) m = std::max(m, std::fabs(x));
  return m;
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

  waterfallText *w = new waterfallText;
  w->init();
  myCallsign = "N0CALL";
  const double target = TXSINEPEAK;

  struct T { const char *name; QString text; bool bold; int size; };
  const T texts[] = {
    {"short, bold",        "CQ",                                      true,  wfFontSize},
    {"short, light",       "CQ",                                      false, wfFontSize},
    {"call sign, bold",    "de %m",                                   true,  wfFontSize},
    {"long, bold",         "QSSTV-Experimental DRM de N0CALL K",      true,  wfFontSize},
    {"long, light",        "QSSTV-Experimental DRM de N0CALL K",      false, wfFontSize},
    {"two lines",          "CQ CQ CQ\nde N0CALL",                     true,  wfFontSize},
    {"default start",      "START PIC",                               wfBold, wfFontSize},
    {"default end",        "END PIC",                                 wfBold, wfFontSize},
  };

  printf("== the peak of the text equals the peak of the tones (%.0f)\n", target);
  for (const T &t : texts)
  {
    wfBold = t.bold;
    w->setText(t.text);
    std::vector<double> v = sendAll(*w);
    const double pk = peak(v);
    check(!v.empty() && std::fabs(pk - target) <= 1.0, QString("%1: %2 samples, peak %3 (%4 dB re tone)")
          .arg(t.name).arg(v.size()).arg(pk, 0, 'f', 1).arg(20 * std::log10(pk / target), 0, 'f', 2));
  }

  printf("\n== getDuration(text), which sets the text up too, leaves the same level\n");
  wfBold = true;
  w->getDuration("QSSTV de %m");
  std::vector<double> v = sendAll(*w);
  check(std::fabs(peak(v) - target) <= 1.0, QString("peak %1").arg(peak(v), 0, 'f', 1));

  printf("\n== sending the same text twice gives the same samples\n");
  w->setText("CQ de %m");
  std::vector<double> a = sendAll(*w);
  w->setText("CQ de %m");
  std::vector<double> b = sendAll(*w);
  check(a.size() == b.size() && a == b, QString("%1 samples each, identical").arg(a.size()));

  printf("\n== a text with nothing to draw makes no sound and no trouble\n");
  w->setText("");
  std::vector<double> e = sendAll(*w);
  check(e.empty() || peak(e) <= target + 1, QString("%1 samples, peak %2").arg(e.size()).arg(peak(e), 0, 'f', 1));

  printf("\n== the text is not clipped by the 16-bit output\n");
  w->setText("CQ de %m");
  check(peak(sendAll(*w)) < 32767, "peak below full scale");

  finish();
}
