#ifndef IMAGEMATRIX_H
#define IMAGEMATRIX_H

#include <QWidget>
#include <QList>
#include <QDir>
#include <QFileInfoList>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QToolButton>
#include "widgets/imageviewer.h"



class QMimeData;

class imageMatrix : public QWidget
{
  Q_OBJECT
  
public:
  explicit imageMatrix(QWidget *parent = 0);
  ~imageMatrix();
  void init(int numRows, int numColumns, QString dir, imageViewer::thumbType tt);
  void changed();
  QFileInfoList getFileList(){return fileList;}
  QString getLastFile();
  //! TX Stock and Templates only (#230): the files that were dropped on the page are added to its folder; returns how many were added (the ones that cannot be used are reported).
  //! TX Stock takes pictures (copied), Templates takes .qtempl and .templ (copied) and MMSSTV .mtm files (converted to .qtempl)
  int addDropped(const QMimeData *md);
  bool takesDrops() const {return matrixType==imageViewer::TXSTOCKTHUMB || matrixType==imageViewer::TEMPLATETHUMB;}
  bool dropIsUsable(const QMimeData *md) const;   //!< the drag carries something this page can add
  void setSortFlag(QDir::SortFlags sf) {sortFlags=sf;}

protected:
  //! the thumbnails are laid out on the page this widget sits on (setupLayout), so the drops arrive there: they are passed on to the handlers below
  bool eventFilter(QObject *obj,QEvent *e);
  void dragEnterEvent(QDragEnterEvent *e);
  void dragMoveEvent(QDragMoveEvent *e);
  void dragLeaveEvent(QDragLeaveEvent *e);
  void dropEvent(QDropEvent *e);

private:
  void getList();
  void displayFiles();
  void clearSelection();
  QList<imageViewer *> selectedViewers();   // in page order
  imageViewer *anchorViewer;   // shift-click range start
  void setupLayout();
  QVBoxLayout *verticalLayout;
  QHBoxLayout *horizontalLayout;
  QGridLayout *gridLayout;
  QSpacerItem *horizontalSpacer;
  QSpacerItem *horizontalSpacer_2;
  QSpacerItem *horizontalSpacer_3;
  QString dirPath;
  imageViewer::thumbType matrixType=imageViewer::RXIMG;
  QToolButton *prevPushButton;
  QToolButton *nextPushButton;
  QToolButton *beginPushButton;
  QToolButton *endPushButton;
  QLabel *pageLabel;
  QFileInfoList fileList;
  int rows;
  int columns;
  int numPages;
  int currentPage;
  QWidget *parentPtr;
  QDir::SortFlags sortFlags;

private slots:
  void slotPrev();
  void slotNext();
  void slotBegin();
  void slotEnd();
  void slotLayoutChanged();
  void slotThumbClicked(imageViewer *iv,Qt::KeyboardModifiers mods);
  void slotDeleteSelected();
  void slotToTxSelected(int seg);

};

#endif // IMAGEMATRIX_H
