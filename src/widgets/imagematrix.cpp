#include "imagematrix.h"
#include "templatedoc.h"
#include "mmsstvimport.h"
#include <QSet>
#include "configparams.h"
#include <QDir>
#include <QDirIterator>
#include <QDebug>
#include <iostream>
#include <QMessageBox>
#include <QMimeData>
#include <QDragEnterEvent>
#include <QStatusBar>
#include "appglobal.h"
#include "gallerywidget.h"
#include "directoriesconfig.h"
#include "txwidget.h"
#include "utils/supportfunctions.h"

#define MINCOLSIZE 32
#define MINROWSIZE 26


imageMatrix::imageMatrix(QWidget *parent) :  QWidget(parent)
{

  parentPtr=parent;
  parentPtr->resize(511, 300);
  anchorViewer=NULL;
  verticalLayout = NULL;
  horizontalLayout=NULL;
  sortFlags=QDir::Time;
}

imageMatrix::~imageMatrix()
{
// if(verticalLayout!=NULL) delete verticalLayout;
// if( horizontalLayout!=NULL) delete horizontalLayout;
}

// deleting a layout deletes its items but not the widgets in them: those would stay on the parent, frozen where they were, under the
// new ones (a second "Page N of M" drawn over the first, #227). Hide and delete them, then the layout.
static void deleteLayoutAndWidgets(QLayout *layout)
{
  while(QLayoutItem *item=layout->takeAt(0))
    {
      if(QLayout *l=item->layout())
        {
          deleteLayoutAndWidgets(l);   // a sub-layout is its own item: deleting it is enough
          continue;
        }
      if(QWidget *w=item->widget())
        {
          w->hide();
          w->deleteLater();
        }
      delete item;
    }
  delete layout;
}

void imageMatrix::setupLayout()
{
  anchorViewer=NULL;
  if(verticalLayout!=NULL)
    {
      deleteLayoutAndWidgets(verticalLayout);
      verticalLayout=NULL;
      horizontalLayout=NULL;
      gridLayout=NULL;
    }
  verticalLayout = new QVBoxLayout(parentPtr);
  verticalLayout->setObjectName(QString::fromUtf8("vt1"));
  verticalLayout->setSpacing(2);
  verticalLayout->setContentsMargins(1, 1, 1, 1);
  gridLayout = new QGridLayout();
  gridLayout->setSpacing(1);
  gridLayout->setObjectName(QString::fromUtf8("gridLo"));
  gridLayout->setSizeConstraint(QLayout::SetNoConstraint);
  verticalLayout->addLayout(gridLayout);

  horizontalLayout = new QHBoxLayout();
  horizontalLayout->setObjectName(QString::fromUtf8("htl"));
  horizontalSpacer = new QSpacerItem(40, 20, QSizePolicy::Expanding, QSizePolicy::Minimum);
  horizontalLayout->addItem(horizontalSpacer);

  beginPushButton = new QToolButton(this);
  beginPushButton->setObjectName(QString::fromUtf8("beginPushButton"));
  QIcon icon2;
  icon2.addFile(QString::fromUtf8(":/icons/tb_gal_begin.png"), QSize(), QIcon::Normal, QIcon::Off);
  beginPushButton->setIcon(icon2);
  beginPushButton->setIconSize(QSize(32,32));
  horizontalLayout->addWidget(beginPushButton);

  prevPushButton = new QToolButton(this);
  prevPushButton->setObjectName(QString::fromUtf8("prevPushButton"));
  QIcon icon;
  icon.addFile(QString::fromUtf8(":/icons/tb_gal_prev.png"), QSize(), QIcon::Normal, QIcon::Off);
  prevPushButton->setIcon(icon);
  prevPushButton->setIconSize(QSize(32,32));
  horizontalLayout->addWidget(prevPushButton);
  pageLabel=new QLabel;
  horizontalLayout->addWidget(pageLabel);

//  horizontalSpacer_2 = new QSpacerItem(40, 20, QSizePolicy::Expanding, QSizePolicy::Minimum);
//  horizontalLayout->addItem(horizontalSpacer_2);
  nextPushButton = new QToolButton(this);
  nextPushButton->setObjectName(QString::fromUtf8("nextPushButton"));
  QIcon icon1;
  icon1.addFile(QString::fromUtf8(":/icons/tb_gal_next.png"), QSize(), QIcon::Normal, QIcon::Off);
  nextPushButton->setIcon(icon1);
  nextPushButton->setIconSize(QSize(32,32));
  horizontalLayout->addWidget(nextPushButton);

  endPushButton = new QToolButton(this);
  endPushButton->setObjectName(QString::fromUtf8("endPushButton"));
  QIcon icon3;
  icon3.addFile(QString::fromUtf8(":/icons/tb_gal_end.png"), QSize(), QIcon::Normal, QIcon::Off);
  endPushButton->setIcon(icon3);
  endPushButton->setIconSize(QSize(32,32));
  horizontalLayout->addWidget(endPushButton);

  horizontalSpacer_3 = new QSpacerItem(40, 20, QSizePolicy::Expanding, QSizePolicy::Minimum);
  horizontalLayout->addItem(horizontalSpacer_3);
  verticalLayout->addLayout(horizontalLayout);
  styleToolButtons(parentPtr); // addWidget() reparented the buttons from this to parentPtr
  connect(prevPushButton,SIGNAL(clicked()),SLOT(slotPrev()));
  connect(nextPushButton,SIGNAL(clicked()),SLOT(slotNext()));
  connect(beginPushButton,SIGNAL(clicked()),SLOT(slotBegin()));
  connect(endPushButton,SIGNAL(clicked()),SLOT(slotEnd()));
}


void imageMatrix::init(int numRows, int numColumns, QString dir,imageViewer::thumbType tt)
{
  int i,j;
  rows=numRows;
  columns=numColumns;
  dirPath=dir;
  matrixType=tt;
  if((tt==imageViewer::TXSTOCKTHUMB || tt==imageViewer::TEMPLATETHUMB) && parentPtr)
    {
      // pictures (TX Stock) or templates (Templates) dragged from a file manager or the desktop (#230): the page the thumbnails are on takes them (the thumbnails do not, so a drop on one goes up to the page)
      parentPtr->setAcceptDrops(true);
      parentPtr->installEventFilter(this);
    }
  imageViewer *imv;
  setupLayout();
  for(i=0;i<rows;i++)
    {
      for(j=0;j<columns;j++)
        {
          imv = new imageViewer(this);
          imv->setType(tt);
          gridLayout->addWidget(imv, i, j, 1, 1);
          connect(imv,SIGNAL(layoutChanged()),SLOT(slotLayoutChanged()));
          connect(imv,SIGNAL(thumbClicked(imageViewer*,Qt::KeyboardModifiers)),SLOT(slotThumbClicked(imageViewer*,Qt::KeyboardModifiers)));
          connect(imv,SIGNAL(deleteSelected()),SLOT(slotDeleteSelected()));
          connect(imv,SIGNAL(toTxSelected(int)),SLOT(slotToTxSelected(int)));
        }
    }
  for (i=0;i<rows;i++)
    {
      gridLayout->setRowMinimumHeight(i,MINROWSIZE);
      gridLayout->setRowStretch(i,0);
    }

  for (i=0;i<columns;i++)
    {
      gridLayout->setColumnMinimumWidth(i,MINCOLSIZE);
      gridLayout->setColumnStretch(i,1);
    }
  currentPage=0;
  getList();
//  displayFiles();
}

bool compareFile(QFileInfo f1, QFileInfo f2) {
    return f1.lastModified() > f2.lastModified();
}

void imageMatrix::getList()
{
    QDateTime listFileTime;
    QDirIterator::IteratorFlags flags = QDirIterator::NoIteratorFlags;
    const int oldCount=fileList.count();
    const int oldPage=currentPage;

    if(!fileList.isEmpty()) {
        fileList.erase(fileList.begin(), fileList.end());
    }

    if(recursiveScanDirs) {
      flags = QDirIterator::Subdirectories;
    }

    QDirIterator it(dirPath, QDir::Files | QDir::NoSymLinks, flags);


    while (it.hasNext()) {
      it.next();
      QFileInfo f(it.fileInfo());
      if(!f.canonicalPath().endsWith("cache")) {
        fileList.append(f);
      }
    }
    if(matrixType==imageViewer::TEMPLATETHUMB)
      {
        // a template saved in the new format hides its old .templ: both would be listed under one name
        QSet<QString> native;
        for(const QFileInfo &f:fileList)
          {
            if(f.suffix().compare(QLatin1String(tpl::nativeExtension),Qt::CaseInsensitive)==0) native.insert(f.absolutePath()+"/"+f.completeBaseName());
          }
        for(int i=fileList.size()-1;i>=0;i--)
          {
            const QFileInfo &f=fileList.at(i);
            if(f.suffix().compare(QLatin1String("templ"),Qt::CaseInsensitive)==0 && native.contains(f.absolutePath()+"/"+f.completeBaseName())) fileList.removeAt(i);
          }
      }
    std::sort(fileList.begin(), fileList.end(), compareFile);
    numPages=ceil((double)fileList.count()/(double)(rows*columns));
    if(numPages==0) numPages=1;
    // new files are the newest and sit on the first page; after a deletion (or no change) the page the user was on stays (#234)
    if(fileList.count()>oldCount) currentPage=0;
    else currentPage=qBound(0,oldPage,numPages-1);
    displayFiles();
}

QString imageMatrix::getLastFile()
{
  if (fileList.count()>0)
    {
      return fileList.last().absoluteFilePath();
    }
  else return QString();
}

void imageMatrix::clearSelection()
{
  for(int i=0;i<gridLayout->count();i++)
    {
      ((imageViewer *)gridLayout->itemAt(i)->widget())->setSelected(false);
    }
  anchorViewer=NULL;
}

QList<imageViewer *> imageMatrix::selectedViewers()
{
  QList<imageViewer *> l;
  for(int i=0;i<rows;i++)
    {
      for(int j=0;j<columns;j++)
        {
          imageViewer *iv=(imageViewer *)gridLayout->itemAtPosition(i,j)->widget();
          if(iv->isSelected() && !iv->getFilename().isEmpty()) l.append(iv);
        }
    }
  return l;
}

// plain click selects one, Ctrl toggles, Shift selects the range from the last plain/Ctrl click
void imageMatrix::slotThumbClicked(imageViewer *iv,Qt::KeyboardModifiers mods)
{
  if((mods & Qt::ShiftModifier) && anchorViewer)
    {
      int a=gridLayout->indexOf(anchorViewer);
      int b=gridLayout->indexOf(iv);
      if(a>=0 && b>=0)
        {
          if(!(mods & Qt::ControlModifier)) clearSelection();
          anchorViewer=(imageViewer *)gridLayout->itemAt(a)->widget();
          for(int i=qMin(a,b);i<=qMax(a,b);i++)
            {
              imageViewer *v=(imageViewer *)gridLayout->itemAt(i)->widget();
              if(!v->getFilename().isEmpty()) v->setSelected(true);
            }
          return;
        }
    }
  if(mods & Qt::ControlModifier)
    {
      iv->setSelected(!iv->isSelected());
    }
  else
    {
      clearSelection();
      iv->setSelected(true);
    }
  anchorViewer=iv;
}

void imageMatrix::slotDeleteSelected()
{
  QList<imageViewer *> sel=selectedViewers();
  if(sel.isEmpty()) return;
  if(confirmDeletion)
    {
      QString msg=(sel.count()==1) ? QString("Do you want to delete the file and\n move it to the trash folder?")
                                   : QString("Do you want to delete %1 files and\n move them to the trash folder?").arg(sel.count());
      if(QMessageBox::question(this,"Delete file",msg,QMessageBox::Yes|QMessageBox::No)!=QMessageBox::Yes) return;
    }
  QStringList names;
  foreach(imageViewer *iv,sel) names.append(iv->getFilename());
  foreach(QString fn,names) trash(fn,true);
  anchorViewer=NULL;
  slotLayoutChanged();   // rescan and redraw (this also drops the selection)
}

// several files to TX: they fill the grid segments in order, any surplus is ignored
void imageMatrix::slotToTxSelected(int seg)
{
  QStringList names;
  foreach(imageViewer *iv,selectedViewers()) names.append(iv->getFilename());
  if(names.isEmpty()) return;
  if(names.count()==1) txWidgetPtr->setImageToSegment(names.first(),seg);   // single image: auto/explicit segment
  else txWidgetPtr->setImages(names);
}

void imageMatrix::displayFiles()
{
  int i,j,k;
  QString tempStr;
  clearSelection();
  int offset=currentPage*rows*columns;
  // fixed width (widest text for this page count) so the label never changes size between pages
  pageLabel->setAlignment(Qt::AlignCenter);
  pageLabel->setMinimumWidth(pageLabel->fontMetrics().horizontalAdvance(QString("Page %1 of %1").arg(numPages))+24);
  pageLabel->setText(QString("Page %1 of %2").arg(currentPage+1).arg(numPages));
  for(i=0;i<rows;i++)
    {
      for(j=0;j<columns;)
        {
          k=offset+i*columns+j;
          if(k>=fileList.count())
            {
              ((imageViewer *)gridLayout->itemAtPosition(i,j)->widget())->clear();
              j++;
            }
          else
            {
           tempStr=fileList.at(k).absoluteFilePath();
           if(((imageViewer *)gridLayout->itemAtPosition(i,j)->widget())->openImage(tempStr,false,false,true,true))
             {
                j++;
             }
           else
             {
               fileList.removeAt(k);
             }
            }
        }
    }
}

// --- pictures dragged onto the TX Stock page (#230) ---------------------------------------------------------------
bool imageMatrix::eventFilter(QObject *obj,QEvent *e)
{
  if(obj==parentPtr)
    {
      switch(e->type())
        {
        case QEvent::DragEnter: dragEnterEvent(static_cast<QDragEnterEvent *>(e)); return true;
        case QEvent::DragMove: dragMoveEvent(static_cast<QDragMoveEvent *>(e)); return true;
        case QEvent::DragLeave: dragLeaveEvent(static_cast<QDragLeaveEvent *>(e)); return true;
        case QEvent::Drop: dropEvent(static_cast<QDropEvent *>(e)); return true;
        default: break;
        }
    }
  return QWidget::eventFilter(obj,e);
}

bool imageMatrix::dropIsUsable(const QMimeData *md) const
{
  if(!md) return false;
  if(matrixType==imageViewer::TEMPLATETHUMB) return !droppedTemplateFiles(md).isEmpty();
  if(matrixType==imageViewer::TXSTOCKTHUMB) return !droppedPictureFiles(md).isEmpty() || (!md->hasUrls() && md->hasImage());
  return false;
}

void imageMatrix::dragEnterEvent(QDragEnterEvent *e)
{
  if(!dropIsUsable(e->mimeData())) {e->ignore(); return;}
  e->acceptProposedAction();
  if(statusBarPtr)
    {
      statusBarPtr->showMessage(matrixType==imageViewer::TEMPLATETHUMB ? tr("Drop to add the templates") : tr("Drop to add the pictures to TX Stock"));
    }
}

void imageMatrix::dragMoveEvent(QDragMoveEvent *e)
{
  if(dropIsUsable(e->mimeData())) e->acceptProposedAction();
  else e->ignore();
}

void imageMatrix::dragLeaveEvent(QDragLeaveEvent *e)
{
  if(statusBarPtr) statusBarPtr->clearMessage();
  QWidget::dragLeaveEvent(e);
}

void imageMatrix::dropEvent(QDropEvent *e)
{
  if(statusBarPtr) statusBarPtr->clearMessage();
  if(!dropIsUsable(e->mimeData())) {e->ignore(); return;}
  e->acceptProposedAction();
  addDropped(e->mimeData());
}

// a name for a template in dir: base, base_2, base_3 ... that neither a .qtempl nor a .templ holds (the gallery lists one of the two under a name,
// the .qtempl, as importTemplates() does)
static QString freeTemplateName(const QDir &dir,const QString &base,const QString &ext)
{
  for(int n=1;n<100000;n++)
    {
      const QString name=base+(n==1 ? QString() : QStringLiteral("_%1").arg(n));
      bool taken=false;
      foreach(QString e,QStringList({"qtempl","templ"}))
        {
          const QString f=dir.filePath(name+"."+e);
          if(QFileInfo::exists(f) || QFileInfo(f).isSymLink()) taken=true;
        }
      if(!taken) return dir.filePath(name+"."+ext);
    }
  return QString();
}

int imageMatrix::addDropped(const QMimeData *md)
{
  int added=0;
  QStringList problems;   // the files that could not be added, and what the conversion of MMSSTV templates warns about
  if(matrixType==imageViewer::TXSTOCKTHUMB)
    {
      const QDir stock(txStockImagesPath);
      stock.mkpath(".");
      const QStringList files=droppedPictureFiles(md);
      foreach(QString file,files)
        {
          const QFileInfo src(file);
          if(!pictureReadable(file)) {problems<<tr("%1: not a picture the program can open").arg(src.fileName()); continue;}
          if(src.absoluteDir()==stock) continue;   // it is in the stock folder already
          QString dst=stock.filePath(src.fileName());
          for(int i=1;QFile::exists(dst);i++)
            {
              dst=stock.filePath(QString("%1-%2.%3").arg(src.completeBaseName()).arg(i).arg(src.suffix()));
            }
          if(QFile::copy(file,dst)) added++;
          else {addToLog(QString("Unable to copy %1 to %2").arg(file).arg(dst),LOGIMAG); problems<<tr("%1: could not be copied").arg(src.fileName());}
        }
      if(files.isEmpty() && md && !md->hasUrls() && md->hasImage())
        {
          if(!imageViewer::saveToStock(qvariant_cast<QImage>(md->imageData())).isEmpty()) added++;
        }
      if(added>0)
        {
          changed();   // the new files are the newest: the first page shows them
          if(galleryWidgetPtr) galleryWidgetPtr->txStockImageChanged();
          if(statusBarPtr) statusBarPtr->showMessage(tr("%n picture(s) added to TX Stock","",added),10000);
        }
      if(!problems.isEmpty())
        {
          showProblem(tr("TX Stock"),tr("These files could not be added:\n%1").arg(problems.join("\n")));
        }
    }
  else if(matrixType==imageViewer::TEMPLATETHUMB)
    {
      const QDir dir(templatesPath);
      dir.mkpath(".");
      QStringList mmsstv;
      foreach(QString file,droppedTemplateFiles(md))
        {
          const QFileInfo src(file);
          if(src.suffix().compare("mtm",Qt::CaseInsensitive)==0) {mmsstv<<file; continue;}
          if(src.absoluteDir()==dir) continue;   // it is in the templates folder already
          const tpl::LoadResult lr=tpl::loadFile(file);   // the content decides, not the name
          if(!lr.ok) {problems<<tr("%1: %2").arg(src.fileName(),lr.error); continue;}
          const QString dst=freeTemplateName(dir,src.completeBaseName(),src.suffix().toLower());
          if(!dst.isEmpty() && QFile::copy(file,dst)) added++;
          else {addToLog(QString("Unable to copy %1 to %2").arg(file).arg(dst),LOGIMAG); problems<<tr("%1: could not be copied").arg(src.fileName());}
        }
      if(!mmsstv.isEmpty())
        {
          // MMSSTV templates are converted to the native format; the original stays where it is
          int converted=0;
          QStringList notes;
          foreach(Mmsstv::ImportResult r,Mmsstv::importTemplates(mmsstv,templatesPath))
            {
              const QString name=QFileInfo(r.source).fileName();
              if(r.target.isEmpty()) {problems<<tr("%1: %2").arg(name,r.error); continue;}
              converted++;
              foreach(QString w,r.warnings) notes<<tr("%1: %2").arg(name,w);
            }
          added+=converted;
          if(converted>0)
            {
              problems<<tr("%n MMSSTV template(s) converted to .qtempl. A conversion can differ from MMSSTV: check the layouts (open them in the template editor, see Size preview) before transmitting.","",converted);
              problems<<notes;
            }
        }
      if(added>0)
        {
          if(galleryWidgetPtr) galleryWidgetPtr->changedMatrix(imageViewer::TEMPLATETHUMB);
          if(txWidgetPtr) txWidgetPtr->setupTemplatesComboBox();
          if(statusBarPtr) statusBarPtr->showMessage(tr("%n template(s) added","",added),10000);
        }
      // the box is for what needs a look: a file that failed, and what the conversion of an MMSSTV template changed
      if(!problems.isEmpty())
        {
          showProblem(tr("Templates"),problems.join("\n"));
        }
    }
  return added;
}

void imageMatrix::changed()
{
    getList();
//    displayFiles();
}


void imageMatrix::slotPrev()
{
  if(currentPage!=0) currentPage--;
  displayFiles();
}

void imageMatrix::slotNext()
{
  currentPage++;
  if(currentPage>=numPages)
    {
      currentPage--;
    }
  displayFiles();
}

void imageMatrix::slotBegin()
{
  currentPage=0;
  displayFiles();
}

void imageMatrix::slotEnd()
{
  currentPage=numPages-1;
  if(currentPage<0) currentPage=0;
  displayFiles();
}

void imageMatrix::slotLayoutChanged()
{
  int curPag=currentPage;
  getList();
  if(curPag>=numPages)
    {
      if(curPag>0) curPag--;
    }
  currentPage=curPag;
  displayFiles();
}
