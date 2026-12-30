#ifndef MACLOOK_H
#define MACLOOK_H

/**
  \file maclook.h
  \brief The desktop interface as macOS expects it (#263): system font, flat toolbar buttons with SF Symbols

  On everywhere on macOS except in the touch shells. Setting QSSTV_MAC_LOOK turns it on elsewhere, to check the layout
  without a Mac: the fonts, sizes and menus follow, the symbols do not exist there and the program's own icons stay.
*/

#include <QIcon>
#include <QString>

class QWidget;

namespace macLook
{
  bool enabled();
  void setup();                                 //!< once, after the QApplication exists
  void systemFonts(QWidget *root);              //!< the small fonts of the .ui files are replaced by the system font
  QIcon toolIcon(const QString &resource);      //!< the SF Symbol for a toolbar icon of ours, else the icon itself
  QIcon toolIcon(const QString &resource,const QColor &color);   //!< the same, the symbol in this color
  void toolButtons(QWidget *parent);            //!< flat buttons with symbols
}

#endif
