/***************************************************************************
 *   Mouse cursors that macOS can make without a bitmap.                    *
 *                                                                          *
 *   On macOS Qt makes some cursors from a bitmap (QImage::toCGImage): the  *
 *   move cursor (SizeAll), the two diagonal resize cursors and the wait    *
 *   cursor. On some installs (macOS 26 in a VM or on an unsupported Mac,   *
 *   #195, #237) that crashes inside CoreGraphics the moment the cursor is  *
 *   set. The others (arrow, hands, cross, horizontal and vertical resize)  *
 *   are AppKit's own cursors. safeCursorShape() gives the closest of those *
 *   on macOS and the shape itself elsewhere.                               *
 *                                                                          *
 *   Depends on QtCore only, so it can be tested on its own                 *
 *   (tests/busycursor).                                                    *
 ***************************************************************************/
#ifndef SAFECURSOR_H
#define SAFECURSOR_H

#include <Qt>

// QSSTV_NO_WAIT_CURSOR: the macOS behaviour on any platform (for the tests, as in busycursor.h)
#if defined(Q_OS_MACOS) || defined(QSSTV_NO_WAIT_CURSOR)
#define SAFECURSOR_MAC 1
#else
#define SAFECURSOR_MAC 0
#endif

inline Qt::CursorShape safeCursorShape(Qt::CursorShape shape)
{
#if SAFECURSOR_MAC
  switch(shape)
    {
    case Qt::SizeAllCursor: return Qt::OpenHandCursor;        // "can be moved"
    case Qt::SizeFDiagCursor:
    case Qt::SizeBDiagCursor: return Qt::CrossCursor;         // a corner handle
    case Qt::WaitCursor:
    case Qt::BusyCursor: return Qt::ArrowCursor;
    case Qt::UpArrowCursor:
    case Qt::WhatsThisCursor: return Qt::ArrowCursor;
    default: return shape;
    }
#else
  return shape;
#endif
}

#endif
