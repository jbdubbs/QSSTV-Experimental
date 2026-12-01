// The frequency list of the desktop Configuration dialog (#223): the delete, up and down buttons with no row selected, with the row gone, and at the ends.
// Built and run by tests/freqlist/app.sh against an existing build-cmake tree.
#include <QApplication>
#include <QCoreApplication>
#include <QSettings>
#include <QTest>
#include <cstdio>

#define private public
#include "frequencyselectwidget.h"
#undef private

static int passed = 0, failed = 0;
static void check(bool ok, const QString &what)
{
  printf("  %s %s\n", ok ? "ok  " : "FAIL", qPrintable(what));
  ok ? passed++ : failed++;
}

static void fill(frequencySelectWidget &w)
{
  freqList = QStringList{"14230", "7033", "3733"};
  modeList = QStringList{"SSTV", "DRM", "SSTV"};
  sbModeList = QStringList{"USB", "LSB", "LSB"};
  passBandList = QStringList{"Normal", "Wide", "Narrow"};
  w.constructTable();
  w.lastRowSelected = -1;
}

static bool inStep()
{
  return freqList.count() == modeList.count() && freqList.count() == sbModeList.count() && freqList.count() == passBandList.count();
}

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IOLBF, 0);
  qputenv("QT_QPA_PLATFORM", "offscreen");
  const QString scratch = argc > 1 ? argv[1] : QString();
  qputenv("HOME", scratch.toLocal8Bit());
  QCoreApplication::setOrganizationName("qsstv-app-test");
  QCoreApplication::setApplicationName("qsstv-app-test");
  QApplication app(argc, argv);
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, scratch + "/settings");
  frequencySelectWidget w;

  printf("== Delete\n");
  fill(w);
  w.slotFreqDelete();
  check(freqList.count() == 3 && inStep(), "Delete with nothing selected does nothing");
  w.lastRowSelected = 7;
  w.slotFreqDelete();
  check(freqList.count() == 3 && inStep(), "nor does a row that is not there");
  w.lastRowSelected = 1;
  w.slotFreqDelete();
  check(freqList == QStringList({"14230", "3733"}) && inStep(), "the row selected goes: " + freqList.join(","));
  check(passBandList == QStringList({"Normal", "Narrow"}), "with its passband: " + passBandList.join(","));
  // the selection moves to the row before the one that went (not after the first row: nothing is selected then), so Delete can be pressed again; however often it is pressed the four lists stay in step
  bool stepOk = true;
  for (int i = 0; i < 6; i++) {w.slotFreqDelete(); stepOk = stepOk && inStep();}
  check(freqList.count() <= 1 && stepOk, QString("Delete again and again stops when nothing is selected, the lists in step (%1 left)").arg(freqList.count()));

  printf("== Up and down\n");
  fill(w);
  w.lastRowSelected = 0; w.slotFreqUp();
  check(freqList.at(0) == "14230", "Up on the first row does nothing");
  w.lastRowSelected = 2; w.slotFreqDown();
  check(freqList.at(2) == "3733", "Down on the last row does nothing");
  w.lastRowSelected = 9; w.slotFreqUp(); w.slotFreqDown();
  check(freqList.count() == 3 && inStep(), "Up and Down on a row that is not there do nothing");
  w.lastRowSelected = 1; w.slotFreqUp();
  check(freqList == QStringList({"7033", "14230", "3733"}) && passBandList == QStringList({"Wide", "Normal", "Narrow"}), "Up moves the row and its passband: " + passBandList.join(","));
  w.lastRowSelected = 1; w.slotFreqDown();
  check(freqList == QStringList({"7033", "3733", "14230"}) && passBandList == QStringList({"Wide", "Narrow", "Normal"}), "Down moves the row and its passband: " + passBandList.join(","));

  printf("\n%d passed, %d failed\n", passed, failed);
  return failed ? 1 : 0;
}
