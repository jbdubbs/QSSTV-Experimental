#ifndef MODECOMBOBOX_H
#define MODECOMBOBOX_H

#include <QComboBox>
#include <QPointer>
#include <QString>
#include <QVector>
#include "sstvparam.h"

class QMenu;

/*! The SSTV mode box (issue #251). Closed it is a plain combo box with the name of the mode; opened it is a two-level
  menu: the common modes directly, then a submenu for each family with all of its modes, shortest first. Each mode has its
  picture time at the right; the chosen mode and its family are bold.

  A row of the box says nothing about which mode it holds: use sstvModeBox::mode() and select() and never the row number.
  A row also has its esstvMode in Qt::UserRole. The rows (which the arrow keys and the wheel step through) are the common
  modes followed by the others family by family.
*/
class modeComboBox : public QComboBox
{
  Q_OBJECT
public:
  explicit modeComboBox(QWidget *parent=nullptr) : QComboBox(parent) {}
  void showPopup() override;
  void hidePopup() override;
  //! a new menu for the rows the box has now; showPopup() opens it
  QMenu *createMenu();

private:
  void choose(esstvMode mode);
  QPointer<QMenu> menu;
};

namespace sstvModeBox
{
  //! Fills the box and selects its first row. \param firstEntry a row above the list that stands for no particular mode
  //! (NOTVALID), such as "Auto". \param only if not empty, the only modes to list
  void fill(QComboBox *box,const QString &firstEntry=QString(),const QVector<esstvMode> &only=QVector<esstvMode>());
  //! The mode of the current row; NOTVALID for the first entry
  esstvMode mode(const QComboBox *box);
  //! Selects the row of the mode (NOTVALID: the first entry). \return false, with nothing changed, if there is no such row
  bool select(QComboBox *box,esstvMode mode);
}

#endif // MODECOMBOBOX_H
