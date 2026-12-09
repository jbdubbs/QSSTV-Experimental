#ifndef LEFTTABSSTYLE_H
#define LEFTTABSSTYLE_H

/**
  \file lefttabsstyle.h
  \brief macOS: tab bars start at the left edge, like on the other systems

  The macOS style centers the tab bar of every QTabWidget over its page. This proxy style (the program's style underneath, so the
  native look stays) moves the tab bar of an upright tab widget (tabs on top or at the bottom) to the left edge of the widget. Used on macOS only
  (main.cpp), but built everywhere so that it is compiled and checked on every platform.
*/

#include <QProxyStyle>
#include <QStyleOption>
#include <QTabWidget>

class leftTabsStyle : public QProxyStyle
{
public:
  explicit leftTabsStyle(const QString &baseStyle) : QProxyStyle(baseStyle) {}
  QRect subElementRect(SubElement element,const QStyleOption *option,const QWidget *widget) const override
  {
    QRect r=QProxyStyle::subElementRect(element,option,widget);
    if(element==SE_TabWidgetTabBar && option && qobject_cast<const QTabWidget *>(widget))
      {
        const QTabWidget::TabPosition pos=static_cast<const QTabWidget *>(widget)->tabPosition();
        if(pos==QTabWidget::North || pos==QTabWidget::South) r.moveLeft(option->rect.left());
      }
    return r;
  }
};

#endif
