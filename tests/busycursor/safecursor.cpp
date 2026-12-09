// Cursors macOS makes from a bitmap (#237): src/utils/safecursor.h on its own, built twice (as it is, and with -DQSSTV_NO_WAIT_CURSOR = the
// macOS behaviour), and the handle of Qt's tool bar: only a movable one has it (TemplateEditor::createToolBars makes them fixed on macOS).
#include "safecursor.h"
#include <QApplication>
#include <QToolBar>
#include <QMainWindow>
#include <QStyle>
#include <QStyleOptionToolBar>
#include <cstdio>

static int failed = 0;
static void check(bool ok, const char *what) {printf("  %s   %s\n", ok ? "ok" : "FAIL", what); if (!ok) failed++;}

// the handle of a tool bar, as Qt's own QToolBar::event sees it: when the pointer is over this rectangle Qt calls setCursor(Qt::SizeAllCursor)
static QRect handleOf(QToolBar *tb)
{
  QStyleOptionToolBar opt;
  opt.initFrom(tb);
  opt.features = tb->isMovable() ? QStyleOptionToolBar::Movable : QStyleOptionToolBar::None;
  opt.state = QStyle::State_Enabled;
  return tb->style()->subElementRect(QStyle::SE_ToolBarHandle, &opt, tb);
}

int main(int argc, char **argv)
{
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);
#if SAFECURSOR_MAC
  printf("safeCursorShape (macOS behaviour)\n");
  check(safeCursorShape(Qt::SizeAllCursor) == Qt::OpenHandCursor, "move -> open hand");
  check(safeCursorShape(Qt::SizeFDiagCursor) == Qt::CrossCursor && safeCursorShape(Qt::SizeBDiagCursor) == Qt::CrossCursor, "diagonals -> cross");
  check(safeCursorShape(Qt::WaitCursor) == Qt::ArrowCursor, "wait -> arrow");
  check(safeCursorShape(Qt::SizeHorCursor) == Qt::SizeHorCursor && safeCursorShape(Qt::SizeVerCursor) == Qt::SizeVerCursor, "horizontal and vertical resize stay");
  check(safeCursorShape(Qt::ArrowCursor) == Qt::ArrowCursor && safeCursorShape(Qt::OpenHandCursor) == Qt::OpenHandCursor &&
        safeCursorShape(Qt::ClosedHandCursor) == Qt::ClosedHandCursor && safeCursorShape(Qt::PointingHandCursor) == Qt::PointingHandCursor &&
        safeCursorShape(Qt::CrossCursor) == Qt::CrossCursor, "the native cursors stay");
#else
  printf("safeCursorShape (other systems)\n");
  check(safeCursorShape(Qt::SizeAllCursor) == Qt::SizeAllCursor && safeCursorShape(Qt::SizeFDiagCursor) == Qt::SizeFDiagCursor &&
        safeCursorShape(Qt::WaitCursor) == Qt::WaitCursor, "every shape is unchanged");
#endif
  QMainWindow w;
  QToolBar *movable = w.addToolBar("m");
  movable->addAction("a");
  QToolBar *fixed = w.addToolBar("f");
  fixed->addAction("b");
  fixed->setMovable(false);
  w.show();
  app.processEvents();
  check(!handleOf(movable).isEmpty(), "a movable tool bar has a handle (Qt sets the move cursor over it: the crash path)");
  check(handleOf(fixed).isEmpty(), "a tool bar that is not movable has none, so Qt never sets that cursor");
  printf("%s\n", failed ? "FAILED" : "all passed");
  return failed ? 1 : 0;
}
