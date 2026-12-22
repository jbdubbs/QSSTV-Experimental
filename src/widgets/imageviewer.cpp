/***************************************************************************
 *   Copyright (C) 2000-2019 by Johan Maes                                 *
 *   on4qz@telenet.be                                                      *
 *   https://www.qsl.net/o/on4qz                                           *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 *   This program is distributed in the hope that it will be useful,       *
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of        *
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the         *
 *   GNU General Public License for more details.                          *
 *                                                                         *
 *   You should have received a copy of the GNU General Public License     *
 *   along with this program; if not, write to the                         *
 *   Free Software Foundation, Inc.,                                       *
 *   59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.             *
 ***************************************************************************/
#include "imageviewer.h"
#include "uimode.h"
#include "appglobal.h"
#include "logging.h"
#include "configparams.h"
#include "dispatcher.h"
#include "dirdialog.h"
#ifndef Q_OS_ANDROID
#include "extviewer.h"
#endif
#include "jp2io.h"
#include "avifenc.h"
#include <QThread>
#include "supportfunctions.h"
#include <configdialog.h>
#include "drm.h"
#include "txwidget.h"
#include "rxwidget.h"
#include "gallerywidget.h"
#include "templaterender.h"
#include "noisereduce.h"
#include "qmlui.h"
#include "platformfiles.h"
#include "templatevars.h"
#include "nmeaparser.h"
#include "externaleditor.h"


#include <QStatusBar>
#include <QtGui>
#include <QMenu>

#define MAXSEGMENTS 4


/**
  \class imageViewer

  The image is stored in it's original format and size.
  All interactions are done on the original image.
  A scaled version is used to display the contents.
*/	


imageViewer::imageViewer(QWidget *parent): QLabel(parent)
{
  addToLog("image creation",LOGIMAG);
  validImage=false;
  orgWidth=0;
  orgHeight=0;
  gridCols=1;
  gridRows=1;
  activeSeg=0;
  selected=false;
  dragging=false;
  dragMoved=false;
  segImages.resize(MAXSEGMENTS);
  segFiles.resize(MAXSEGMENTS);
  segFit.fill(FITSTRETCH,MAXSEGMENTS);
  segZoom.fill(1.0,MAXSEGMENTS);
  segPan.fill(QPointF(),MAXSEGMENTS);
  dragSlot=0;
  setFrameStyle(QFrame::Sunken | QFrame::Panel);
  QBrush b;
  QPalette palette;
  b.setTexture(QPixmap::fromImage(QImage(":/icons/transparency.png")));
  palette.setBrush(QPalette::Active,QPalette::Base,b);
  palette.setBrush(QPalette::Inactive,QPalette::Base,b);
  palette.setBrush(QPalette::Disabled,QPalette::Base,b);
  setPalette(palette);
  setBackgroundRole(QPalette::Base);
  setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
  setBackgroundRole(QPalette::Dark);

  popup=new QMenu (this);
  newAct = new QAction(tr("&New"),this);
  connect(newAct, SIGNAL(triggered()), this, SLOT(slotNew()));
  loadAct = new QAction(tr("&Load"), this);
  connect(loadAct, SIGNAL(triggered()), this, SLOT(slotLoad()));
  toTXAct = new QAction(tr("&To TX"), this);
  connect(toTXAct, SIGNAL(triggered()), this, SLOT(slotToTX()));
  toTXMenu = new QMenu(tr("&To TX"), this);
  connect(toTXMenu, SIGNAL(triggered(QAction*)), this, SLOT(slotToTXSegment(QAction*)));
  editAct = new QAction(tr("&Edit"), this);
  connect(editAct, SIGNAL(triggered()), this, SLOT(slotEdit()));
  uploadAct = new QAction(tr("&Upload to FTP"), this);
  connect(uploadAct, SIGNAL(triggered()), this, SLOT(slotUploadFTP()));
  deleteAct = new QAction(tr("&Delete"), this);
  connect(deleteAct, SIGNAL(triggered()), this, SLOT(slotDelete()));
  clearAct = new QAction(tr("&Clear"), this);
  connect(clearAct, SIGNAL(triggered()), this, SLOT(slotClear()));
  viewAct = new QAction(tr("&View"), this);
  connect(viewAct, SIGNAL(triggered()), this, SLOT(slotView()));
  propertiesAct = new QAction(tr("Propert&ies"), this);
  connect(propertiesAct, SIGNAL(triggered()), this, SLOT(slotProperties()));
  zoomInAct = new QAction(tr("Zoom In (&+)"), this);
  connect(zoomInAct, SIGNAL(triggered()), this, SLOT(slotZoomIn()));
  zoomOutAct = new QAction(tr("Zoom Out (&-)"), this);
  connect(zoomOutAct, SIGNAL(triggered()), this, SLOT(slotZoomOut()));
  resetFramingAct = new QAction(tr("Reset &zoom/pan"), this);
  connect(resetFramingAct, SIGNAL(triggered()), this, SLOT(slotResetFraming()));
  copyAct = new QAction(tr("&Copy"), this);
  copyAct->setShortcut(QKeySequence::Copy);
  copyAct->setShortcutContext(Qt::WidgetShortcut);
  connect(copyAct, SIGNAL(triggered()), this, SLOT(slotCopy()));
  denoiseAct = new QAction(tr("Denoise (&Exp)"), this);
  denoiseAct->setToolTip(tr("Save a noise-reduced copy; the picture is not changed"));
  connect(denoiseAct, SIGNAL(triggered()), this, SLOT(slotDenoise()));
  pasteAct = new QAction(tr("&Paste"), this);
  pasteAct->setShortcut(QKeySequence::Paste);
  pasteAct->setShortcutContext(Qt::WidgetShortcut);
  connect(pasteAct, SIGNAL(triggered()), this, SLOT(slotPaste()));
  setFocusPolicy(Qt::ClickFocus);
  connect(configDialogPtr,SIGNAL(bgColorChanged()), SLOT(slotBGColorChanged()));
  framingTimer.setSingleShot(true);
  framingTimer.setInterval(150);
  connect(&framingTimer, SIGNAL(timeout()), this, SLOT(slotFramingApply()));
  clickTimer.setSingleShot(true);
  clickTimer.setInterval(40);
  connect(&clickTimer, SIGNAL(timeout()), this, SLOT(slotLeftClick()));

  init(RXIMG);
  activeMovie=false;
  stretch=false;
  //
}

imageViewer::~imageViewer()
{
}

void imageViewer::init(thumbType tp)
{
  setScaledContents(false);
  setAlignment(Qt::AlignCenter);
  setAutoFillBackground(true);
  slotBGColorChanged();
  addToLog(QString("image creation %1").arg(tp),LOGIMAG);
  setType(tp);
  setPixmap(QPixmap());
  clear();
}

// AVIF files (those received over DRM in particular) are read with libavif directly, so they open without the Qt image
// plugin. Files with rotation/mirror transforms are left to the plugin path, which applies them.
static bool loadAvifDirect(QImage &image,const QString &fileName)
{
  QFile f(fileName);
  if(!f.open(QIODevice::ReadOnly)) return false;
  QByteArray data=f.readAll();
  bool transformed=false;
  if(!avifSniff(data)) return false;
  QImage im=avifDecode(data,&transformed);
  if(im.isNull() || transformed) return false;
  image=im;
  return true;
}

bool imageViewer::openImage(QString &filename,QString start,bool ask,bool showMessage,bool temitSignal,bool fromCache,bool background)
{
  //background=false;
  tempFilename=filename;
  emitSignal=temitSignal;
  QFileInfo finf(tempFilename);

  jp2IO jp2;
  bool success=false;
  cacheHit=false;

  if(activeMovie)
    {
      activeMovie=false;
      qm.stop();
    }
  if (tempFilename.isEmpty()&&!ask) return false;
  if(ask)
    {
      dirDialog dd(static_cast<QWidget *>(this),"Browse");
      tempFilename=dd.openFileName(start,pictureNameFilter());
    }
  if(tempFilename.isEmpty())
    {
      imageFileName="";
      return false;
    }

  if(fromCache)
    {
      cachePath=finf.absolutePath()+"/cache/";
      QDir dd(cachePath);
      if(!dd.exists())
        {
          dd.mkpath(cachePath);
        }
      // The full file name (cq.templ and cq.qtempl must not share a thumbnail), the modification time and the size
      // (a file rewritten in place keeps its birth time, so the old key kept showing the previous version).
      cacheFileName=cachePath+finf.fileName()+"."+QString::number(finf.lastModified().toMSecsSinceEpoch())+"."+QString::number(finf.size())+".png";
      if(tempImage.load(cacheFileName))
        {
          cacheHit=true;
          success=true;
          orgWidth=tempImage.text("orgWidth").toInt();
          orgHeight=tempImage.text("orgHeight").toInt();
        }
      else
        {
          success=false;
        }
    }
  if(!success)
    {
      if(jp2.check(tempFilename))
        {
          if(background)
            {
              threadIm = new QThread;
              threadIm->setObjectName("jpeg2000");
              jp2Ptr=new jp2IO;
              jp2Ptr->setParams(&tempImage,tempFilename,fromCache);
              jp2Ptr->moveToThread(threadIm);
              connect(threadIm, SIGNAL(started()), jp2Ptr, SLOT(slotStart()));
              connect(jp2Ptr, SIGNAL(done(bool,bool)), this,   SLOT(slotJp2ImageDone(bool,bool)));
              connect( threadIm, SIGNAL(finished()), jp2Ptr, SLOT(deleteLater()));
              connect( threadIm, SIGNAL(finished()), threadIm, SLOT(deleteLater()));
              threadIm->start();
              return true;
            }
          else
            {
              tempImage=jp2.decode(tempFilename);
              if(!tempImage.isNull())
                {
                  success=true;
                }
            }
        }
      else if(loadAvifDirect(tempImage,tempFilename))
        {
          success=true;
        }
      else if(loadImageAutoRotate(tempImage,tempFilename))
        {
          success=true;
        }
      else
        {
          // a template (.qtempl, or the legacy .templ): shown as its own picture. loadFile() only reads the whole
          // file when its first bytes identify it as a template, so any other file is refused cheaply.
          tpl::LoadResult tl=tpl::loadFile(tempFilename);
          if(tl.ok)
            {
              success=true;
              tempImage=tpl::renderThumbnail(tl.doc);
            }
        }
    }




  return processImageDisplay(success,showMessage,fromCache);
}

bool  imageViewer::processImageDisplay(bool success,bool showMessage,bool fromCache)
{
  displayMBoxEvent *stmb=0;
  if(!success)
    {
      if(showMessage)
        {
          stmb= new displayMBoxEvent("Image Loader",QString("Unable to load image:\n%1").arg(tempFilename));
          QApplication::postEvent( dispatcherPtr, stmb );  // Qt will delete it when done
        }
      // the TX picture stays as it was when a file cannot be loaded (a bad file dropped or chosen by mistake must not lose it)
      if(ttype==TXIMG && validImage) return false;
      validImage=false;
      imageFileName="";
      return false;
    }

  if(fromCache)
    {
      sourceImage=QImage();

      if(!cacheHit)
        {
          orgWidth=tempImage.width();
          orgHeight=tempImage.height();
          tempImage=tempImage.scaledToWidth(120, Qt::FastTransformation);
          // save cacheImage for next time
          tempImage.setText("orgWidth",QString::number(orgWidth));
          tempImage.setText("orgHeight",QString::number(orgHeight));
          tempImage.save(cacheFileName,"PNG");
        }
      stretch=true;
      displayedImage=tempImage;
    }
  else
    {
      sourceImage=tempImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
      QPainter painter(&sourceImage);
      painter.setCompositionMode(QPainter::CompositionMode_DestinationOver);
      painter.fillRect(sourceImage.rect(), imageBackGroundColor);
      painter.end();
      orgWidth=tempImage.width();
      orgHeight=tempImage.height();
      displayedImage=sourceImage;
      resetFraming(curSlot());
      if(gridActive())
        {
          captureSegment(sourceImage,tempFilename);
          applyTemplate();   // stitch the segments into the frame
        }
    }
  view=QRect();
  imageFileName=tempFilename;

  QFileInfo finfo(tempFilename);
  if (finfo.suffix().toLower()=="gif")
    {
      //we will try a animated gif
      qm.setFileName(tempFilename);
      if(qm.isValid())
        {
          if(qm.frameCount()>1)
            {
              activeMovie=true;
              setMovie(&qm);
              qm.start();
              displayedImage=QImage();
            }
          else
            {
              displayImage();  // we have a single image gif
            }
        }
    }
  else
    {
      displayImage();
    }
  validImage=true;
  if (emitSignal) emit imageChanged();
  return true;
}


void imageViewer::slotJp2ImageDone(bool success,bool fromCache)
{
  cacheHit=false; // force creation of cache file
  processImageDisplay(success,!fromCache && ttype==TXIMG,fromCache);   // a TX picture that cannot be decoded says so, as a file of another format does
  threadIm->exit(0);
}


bool imageViewer::openImage(QString &filename,bool showMessage,bool emitSignal,bool fromCache,bool background)
{
  return openImage(filename,"",false,showMessage,emitSignal,fromCache,background);
}

bool imageViewer::openImage(QImage im)
{
  imageFileName="";
  if(!im.isNull())
    {
      validImage=true;
      sourceImage=im;
      displayedImage=im;
      resetFraming(curSlot());
      cancelPendingEncode();
      compressedImageData.clear();
      if(gridActive())
        {
          captureSegment(im,QString());
          applyTemplate();
        }
      displayImage();
      return true;
    }
  validImage=false;
  return false;
}

bool imageViewer::openImage(QByteArray *ba)
{
  QImage tempImage;
  QBuffer buffer(ba);
  buffer.open(QIODevice::ReadOnly);
  if(loadImageAutoRotate(tempImage,&buffer))
    {
      return  openImage(tempImage.convertToFormat(QImage::Format_ARGB32_Premultiplied));
    }
  validImage=false;
  return false;
}

void imageViewer::clear()
{
  imageGeneration++;
  showingDenoised=false;      // a new picture: the old one is not denoised again
  denoiseAgain=false;
  denoiseSource=QImage(); denoiseConf=QImage(); denoiseRawFile.clear();
  validImage=false;
  orgWidth=0;
  orgHeight=0;
  imageFileName.clear();
  sourceImage=QImage();
  displayedImage=QImage();
  for(int i=0;i<segImages.size();i++) segImages[i]=QImage();
  for(int i=0;i<segFiles.size();i++) segFiles[i].clear();
  for(int i=0;i<MAXSEGMENTS;i++) resetFraming(i);
  cancelPendingEncode();
  compressedImageData.clear();
  view=QRect();
  setPixmap(QPixmap());
  targetWidth=0;
  targetHeight=0;
  templateFileName.clear();
  useTemplate=false;
}

bool imageViewer::hasValidImage()
{
  return validImage;
}

void imageViewer::createImage(QSize sz,QColor fill,bool scale)
{
  clear();
  displayedImage=QImage(sz,QImage::Format_ARGB32_Premultiplied);
  confidence=QImage(sz,QImage::Format_Grayscale8);
  if(!displayedImage.isNull())
    {
      displayedImage.fill(fill);
      confidence.fill(0);
      useCompression=false;
    }
  stretch=scale;
  displayImage();
  emit imageChanged();
}




QRgb *imageViewer::getScanLineAddress(int line)
{
  return (QRgb *)displayedImage.scanLine(line);
}



// Configuration > GUI "Smooth Display Scaling" can switch smoothing off for every viewer
Qt::TransformationMode imageViewer::scaleMode() const
{
  if(!smoothDisplayScaling) return Qt::FastTransformation;
  return Qt::SmoothTransformation;
}

void imageViewer::displayImage()
{
  if(displayedImage.isNull())
    {
      return;
    }
  if (view.isNull()) {
      if(hasScaledContents() || (displayedImage.width()>width()) || (displayedImage.height()>height()) || stretch || ttype==TXIMG)
        {
          setPixmap(withGridOverlay(QPixmap::fromImage(displayedImage.scaled(width()-2,height()-2,Qt::KeepAspectRatio,scaleMode()))));
        }
      else
        {
          setPixmap(withGridOverlay(QPixmap::fromImage(displayedImage)));
        }

    }
  else
    {
      QImage im = displayedImage.copy(view);
      setPixmap(QPixmap::fromImage(im.scaled(width()-2,height()-2,Qt::KeepAspectRatio,scaleMode())));

    }

}

void imageViewer::zoom(const QPoint centre, int dlevel)
{
  addToLog(QString("centre=%1,%2 dlevel=%3").arg(centre.x()).arg(centre.y()).arg(dlevel),LOGIMAG);
  if (view.isNull()) {
      view=displayedImage.rect();
    }

  while ((dlevel!=0) && (view.width()<=displayedImage.width())) {
      if (dlevel>0) {
          // halve the size of the viewed area
          if ((view.width()>96) && (view.height()>96)) {
              addToLog("zoom in",LOGIMAG);
              view.adjust(+view.width()/4, +view.height()/4, -view.width()/4, -view.height()/4);
            }
          dlevel--;
        }
      else {
          // double the size of the viewed area
          addToLog("zoom out",LOGIMAG);
          view.adjust(-view.width()/2, -view.height()/2, +view.width()/2, +view.height()/2);
          dlevel++;
        }
    }

  if ((view.width()  > displayedImage.width()) ||
      (view.height() > displayedImage.height())
      ) {
      view=displayedImage.rect();
    }
  else {
      view.moveCenter(centre);

      // ensure the view is within the image
      if (view.x()<0) view.moveLeft(0);
      if (view.y()<0) view.moveTop(0);
      if (view.x()+view.width() > displayedImage.width()) view.moveRight(displayedImage.width());
      if (view.y()+view.height() > displayedImage.height()) view.moveBottom(displayedImage.height());
    }
  addToLog(QString("View:%1,%2,%3,%4").arg(view.x()).arg(view.y()).arg(view.width()).arg(view.height()),LOGIMAG);
  displayImage();
}

QRect imageViewer::pictureRect()
{
  QRect cr = contentsRect();

  cr.adjust(margin(),margin(),-margin(),-margin());
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
  QPixmap p=pixmap(Qt::ReturnByValue);
  QRect aligned = QStyle::alignedRect(QApplication::layoutDirection(), QFlag(alignment()), p.size(), cr);
#else
  QRect aligned = QStyle::alignedRect(QApplication::layoutDirection(), QFlag(alignment()), pixmap()->size(), cr);
#endif
  return aligned.intersected(cr);
}

QPoint imageViewer::mapToImage(const QPoint &pos)
{
  QRect inter = pictureRect();

  QPoint c = pos;
  c-=inter.topLeft();

  if (view.isNull())
    {
      c.setX(displayedImage.width()  * c.x()/inter.width());
      c.setY(displayedImage.height() * c.y()/inter.height());
    }
  else {
      c.setX(view.width()  * c.x()/inter.width());
      c.setY(view.height() * c.y()/inter.height());
    }

  c+=view.topLeft();
  return c;
}

void imageViewer::setType(thumbType tp)
{
  ttype=tp;
  setAcceptDrops(tp==TXIMG);   // pictures dragged from a file manager or the desktop (#230)
  dropCell=-1;
  switch(ttype)
    {
    case RXIMG:
    case EXTVIEW:
    case PREVIEW:
    case RXSSTVTHUMB:
      imageFilePath=rxSSTVImagesPath;
      break;
    case RXDRMTHUMB:
      imageFilePath=rxDRMImagesPath;
      break;

    case TXSSTVTHUMB:
      imageFilePath=txSSTVImagesPath;
      break;
    case TXDRMTHUMB:
      imageFilePath=txDRMImagesPath;
      break;
    case TXIMG:
    case TXSTOCKTHUMB:
      imageFilePath=txStockImagesPath;
      break;
    case TEMPLATETHUMB:
      imageFilePath=templatesPath;
      break;

    }
  if((tp==RXSSTVTHUMB) || (tp==RXDRMTHUMB) || (tp==TXSSTVTHUMB) || (tp==TXDRMTHUMB) ||(tp==TXSTOCKTHUMB) ||(tp==TEMPLATETHUMB))
    {
      setScaledContents(false);
      setAlignment(Qt::AlignCenter);
    }
  popup->clear();   // the actions belong to this viewer and stay alive; the separators of an earlier type go
  if(tp==TEMPLATETHUMB)
    {
      newAct->setText(tr("&New template..."));
      editAct->setText(tr("&Edit template..."));
    }
  else
    {
      editAct->setText(tr("&Edit picture..."));
      editAct->setToolTip(tr("Edit a copy of this picture in your picture editor (Settings > GUI); the original is not changed"));
    }
  // Every menu reads in groups, with a line between them: make or change the picture, use and look at it, send it somewhere, and
  // remove it last on its own (so a slip of the mouse does not delete anything)
  auto section=[this](std::initializer_list<QAction *> actions)
  {
    if(!popup->actions().isEmpty()) popup->addSeparator();
    for(QAction *a : actions) popup->addAction(a);
  };
  switch(tp)
    {
    case EXTVIEW:
      section({zoomInAct,zoomOutAct,propertiesAct});
      section({copyAct});
      break;

    case RXIMG:
      section({denoiseAct});
      section({viewAct,propertiesAct});
      section({copyAct});
      section({clearAct});
      break;

    case TXIMG:
      // Delete takes the image (or grid segment) out of TX, the file is kept
      section({loadAct,editAct});
      section({viewAct,propertiesAct,resetFramingAct});
      section({copyAct,pasteAct});
      section({deleteAct});
      break;

    case PREVIEW:
      section({loadAct});
      section({toTXAct,viewAct,propertiesAct});
      section({copyAct});
      break;

    case RXSSTVTHUMB:
    case RXDRMTHUMB:
      if(tp==RXSSTVTHUMB) section({denoiseAct});   // the noise reduction is trained on analog SSTV
      section({toTXAct,viewAct,propertiesAct});
      section({uploadAct,copyAct});
      section({deleteAct});
      break;

    case TXSSTVTHUMB:
    case TXDRMTHUMB:
      section({toTXAct,viewAct,propertiesAct});
      section({copyAct});
      section({deleteAct});
      break;

    case TXSTOCKTHUMB:
      // a copy of a picture is edited in your picture editor; Load adds a picture from a file, Paste one from the clipboard
      section({editAct});
      section({toTXAct,viewAct,propertiesAct});
      section({loadAct,copyAct,pasteAct});
      section({deleteAct});
      break;

    case TEMPLATETHUMB:
      // making and changing templates first (pictures are edited in an external editor, only templates are created here)
      section({newAct,editAct});
      section({toTXAct,viewAct,propertiesAct});
      section({loadAct,copyAct});
      section({deleteAct});
      break;
    }
  popupEnabled=true;

}

void imageViewer::mousePressEvent( QMouseEvent *e )
{
  if (e->button() == Qt::LeftButton)
    {
      if (e->type() == QEvent::MouseButtonDblClick)
        {
          clickTimer.stop();
          if (ttype==EXTVIEW)
            {
              //              if (pixmap())
              if(hasValidImage())
                {
                  QPoint c = mapToImage(e->pos());
                  if (e->modifiers() & Qt::ShiftModifier)
                    zoom(c, -1);
                  else
                    zoom(c, +1);
                }
            }
          else
            {
              if (hasValidImage()) slotView();
            }
        }
      else if (e->type() == QEvent::MouseButtonPress)
        {
          setFocus();
          if(isGalleryThumb()) emit thumbClicked(this,e->modifiers());
          if(gridActive())
            {
              selectSegment(segmentAt(e->pos()));
              displayImage();
            }
          int slot;
          if(freeSlotAt(e->pos(),slot))
            {
              // Free framing: a drag moves the image inside its cell
              dragging=true;
              dragMoved=false;
              dragSlot=slot;
              dragStartPt=mapToImage(e->pos());
              dragStartPan=segPan.value(slot);
            }
          if (ttype==EXTVIEW)
            {
              //              if (pixmap())
              if(hasValidImage())
                {
                  clickPos = mapToImage(e->pos());
                  dragging=true;
                  dragMoved=false;
                  dragView=view;
                  dragImagePt=clickPos;
                }
            }
        }
    }
  else if (e->button() == Qt::RightButton)
    {
      if(popupEnabled)
        {
          setFocus();
          if(isGalleryThumb() && !selected) emit thumbClicked(this,Qt::NoModifier);   // right-click outside the selection selects just this one
          if(gridActive())
            {
              selectSegment(segmentAt(e->pos()));
              displayImage();
            }
          resetFramingAct->setEnabled(ttype==TXIMG && fitOf(curSlot())==FITFREE);
          denoiseAct->setEnabled(canDenoise());
          copyAct->setEnabled(gridActive() ? !segImages.value(activeSeg).isNull() : (hasValidImage() || !displayedImage.isNull()));
          pasteAct->setEnabled(!clipboardImage().isNull());
          if(ttype==RXIMG) clearAct->setEnabled(true);   // live RX never sets validImage; the toolbar Clear is always available too
          if(ttype==TXIMG) deleteAct->setEnabled(gridActive() ? !segImages.value(activeSeg).isNull() : hasValidImage());
          //              if (pixmap())
          // with a TX grid the To TX entry becomes a submenu: Auto / Grid 1..N
          popup->removeAction(toTXMenu->menuAction());
          toTXAct->setVisible(true);
          int nseg=txWidgetPtr->txGridSegments();
          if(nseg>1 && popup->actions().contains(toTXAct))
            {
              toTXMenu->clear();
              toTXMenu->addAction(tr("Auto"))->setData(-1);
              for(int i=0;i<nseg;i++) toTXMenu->addAction(tr("Grid %1").arg(i+1))->setData(i);
              popup->insertMenu(toTXAct,toTXMenu);
              toTXAct->setVisible(false);
            }
          if(hasValidImage())

            clickPos = mapToImage(e->pos());
          popup->popup(QCursor::pos());
        }
    }
}

// EXTVIEW: the wheel zooms about the cursor
void imageViewer::wheelEvent(QWheelEvent *e)
{
  int slot;
  if(ttype==TXIMG && freeSlotAt(e->position().toPoint(),slot))
    {
      int dy=e->angleDelta().y();
      if(dy==0) return;
      QSize frame=displayedImage.size();
      QRect cell=cellRect(slot,frame);
      QPoint p=mapToImage(e->position().toPoint());
      double z=segZoom.value(slot,1.0);
      double nz=qBound(0.25,z*qPow(1.15,dy/120.0),8.0);
      // keep the image point under the cursor where it was
      QPointF centre(cell.x()+cell.width()/2.0+segPan.value(slot).x()*cell.width(),
                     cell.y()+cell.height()/2.0+segPan.value(slot).y()*cell.height());
      QPointF nc=p-(p-centre)*(nz/z);
      segZoom[slot]=nz;
      segPan[slot]=clampPan(slot,cell.size(),QPointF((nc.x()-cell.x()-cell.width()/2.0)/cell.width(),
                                                     (nc.y()-cell.y()-cell.height()/2.0)/cell.height()));
      framingChanged(slot);
      e->accept();
      return;
    }
  if(ttype!=EXTVIEW || !hasValidImage() || displayedImage.isNull())
    {
      QLabel::wheelEvent(e);
      return;
    }
  int dy=e->angleDelta().y();
  if(dy==0) return;
  QPoint pos=e->position().toPoint();
  QPoint p=mapToImage(pos);
  QRect before=view.isNull() ? displayedImage.rect() : view;
  // smooth zoom: 1.15x per standard wheel notch (120 units), down to a 48 pixel wide view
  double factor=qPow(1.15,dy/120.0);
  double nw=qBound(48.0,before.width()/factor,(double)displayedImage.width());
  double scale=nw/before.width();
  QSize ns(qMax(1,qRound(before.width()*scale)),qMax(1,qRound(before.height()*scale)));
  if(ns.width()>=displayedImage.width() || ns.height()>=displayedImage.height())
    {
      view=QRect();   // fully zoomed out
    }
  else
    {
      // keep the image point under the cursor where it was
      double fx=(p.x()-before.x())/(double)before.width();
      double fy=(p.y()-before.y())/(double)before.height();
      QRect v(QPoint(p.x()-qRound(fx*ns.width()),p.y()-qRound(fy*ns.height())),ns);
      v.moveLeft(qBound(0,v.x(),displayedImage.width()-v.width()));
      v.moveTop(qBound(0,v.y(),displayedImage.height()-v.height()));
      view=v;
    }
  displayImage();
  e->accept();
}

// EXTVIEW: dragging with the left button pans the zoomed image
void imageViewer::mouseMoveEvent(QMouseEvent *e)
{
  if(ttype==TXIMG && dragging && (e->buttons() & Qt::LeftButton) && fitOf(dragSlot)==FITFREE && !displayedImage.isNull())
    {
      QPoint d=mapToImage(e->pos())-dragStartPt;
      if(!dragMoved && d.manhattanLength()<3) return;
      if(!dragMoved) setCursor(Qt::ClosedHandCursor);
      dragMoved=true;
      QRect cell=cellRect(dragSlot,displayedImage.size());
      segPan[dragSlot]=clampPan(dragSlot,cell.size(),dragStartPan+QPointF(d.x()/(double)cell.width(),d.y()/(double)cell.height()));
      framingChanged(dragSlot);
      return;
    }
  if(ttype!=EXTVIEW || !dragging || !(e->buttons() & Qt::LeftButton) || dragView.isNull())
    {
      QLabel::mouseMoveEvent(e);
      return;
    }
  QRect cur=view;
  view=dragView;
  QPoint now=mapToImage(e->pos());   // same mapping as at press time
  view=cur;
  QPoint d=dragImagePt-now;
  if(!dragMoved && d.manhattanLength()<3) return;
  if(!dragMoved) setCursor(Qt::ClosedHandCursor);
  dragMoved=true;
  QRect v=dragView.translated(d);
  v.moveLeft(qBound(0,v.x(),displayedImage.width()-v.width()));
  v.moveTop(qBound(0,v.y(),displayedImage.height()-v.height()));
  view=v;
  displayImage();
}

void imageViewer::mouseReleaseEvent(QMouseEvent *e)
{
  if(ttype==TXIMG && dragging && e->button()==Qt::LeftButton)
    {
      dragging=false;
      unsetCursor();
      return;
    }
  if(ttype==EXTVIEW && dragging && e->button()==Qt::LeftButton)
    {
      dragging=false;
      unsetCursor();
      if(!dragMoved) clickTimer.start();   // a plain click still recentres, a drag does not
      return;
    }
  QLabel::mouseReleaseEvent(e);
}

void imageViewer::slotLeftClick()
{
  switch (ttype)
    {
    case EXTVIEW:
      zoom(clickPos, 0);
      break;
    default:
      break;
    }
}

void imageViewer::slotClear()
{
  rxWidgetPtr->clearImage();
}

void imageViewer::slotDelete()
{
  if(selected && isGalleryThumb())
    {
      emit deleteSelected();
      return;
    }
  if(ttype==TXIMG)
    {
      clearTxImage();
      return;
    }
  int exit=QMessageBox::Yes;
  if(imageFileName.isEmpty()) return;
  if(confirmDeletion)
    {
      exit=QMessageBox::question(this,"Delete file","Do you want to delete the file and\n move it to the trash folder?",QMessageBox::Yes|QMessageBox::No);
    }
  if(exit==QMessageBox::Yes)
    {
      trash(imageFileName,true);
    }

  imageFileName="";
  emit layoutChanged();
}

// TX image: drop the image (or just the selected grid segment) without touching any file
void imageViewer::clearTxImage()
{
  if(gridActive())
    {
      segImages[activeSeg]=QImage();
      segFiles[activeSeg].clear();
      resetFraming(activeSeg);
      selectSegment(activeSeg);
      applyTemplate();
    }
  else
    {
      if(!hasValidImage()) return;
      QImage blank((targetWidth>0 && targetHeight>0) ? QSize(targetWidth,targetHeight) : QSize(320,256),QImage::Format_ARGB32_Premultiplied);
      blank.fill(imageBackGroundColor);
      openImage(blank);
      validImage=true;
    }
  displayImage();
  emit imageChanged();
}

void imageViewer::slotEdit()
{
  if(ttype==TEMPLATETHUMB)
    {
      // templates are edited in the template editor; no file means a new template
#ifndef Q_OS_ANDROID   // the Qt Quick screens have their own editor (#215)
      callEditorEvent *ce = new callEditorEvent(imageFileName);
      QApplication::postEvent(dispatcherPtr, ce );  // Qt will delete it when done
#endif
      return;
    }
  editInExternalEditor();
}

/*!
  Pictures are not edited inside QSSTV: a copy (name-edit.ext) is opened in the user's picture editor and used
  again as soon as the editor saves it. The original is never changed. The copy lives in the TX images gallery
  (so it is found again), or next to the original when that is in the gallery already.
*/
void imageViewer::editInExternalEditor()
{
  if(imageFileName.isEmpty())
    {
      slotLoad();
      if (imageFileName.isEmpty()) return;
    }
  const QString original=imageFileName;
  QString copyDir;
  if(!QFileInfo(original).absolutePath().startsWith(QDir(txStockImagesPath).absolutePath())) copyDir=txStockImagesPath;
  ExternalEdit *session=new ExternalEdit(original,copyDir,externalEditorCommand,qApp);   // owned by the application: gallery cells come and go
  QString error;
  if(!session->start(&error))
    {
      delete session;
      QMessageBox::warning(this,tr("Edit picture"),tr("The picture cannot be edited:\n%1").arg(error));
      return;
    }
  QPointer<imageViewer> self(this);
  const bool toTx=(ttype==TXIMG);
  QObject *context=toTx ? static_cast<QObject*>(this) : static_cast<QObject*>(qApp);
  connect(session,&ExternalEdit::saved,context,[self,toTx,original](const QString &copy){
    if(toTx)
      {
        if(self && (self->imageFileName==original || self->imageFileName==copy)) self->loadEditedCopy(copy);
      }
    else if(galleryWidgetPtr)
      {
        galleryWidgetPtr->changedMatrix(imageViewer::TXSTOCKTHUMB);   // the edited picture's thumbnail
      }
  });
  addToLog(QString("external edit of %1: copy %2").arg(original,session->copy()),LOGIMAG);
  if(statusBarPtr) statusBarPtr->showMessage(tr("Editing a copy: %1. Save it in your picture editor and it is used here; the original is not changed.").arg(QFileInfo(session->copy()).fileName()),20000);
}

void imageViewer::loadEditedCopy(const QString &copy)
{
  QString fn=copy;
  if(openImage(fn,true,false,false,true))
    {
      imageFileName=copy;
      if(ttype==TXIMG || ttype==PREVIEW) emit imageChanged();
    }
}


void imageViewer::slotLoad()
{
  QString fileNameTmp;
  dirDialog dd((QWidget *)this,"Browse");
  fileNameTmp=dd.openFileName(imageFilePath,pictureNameFilter());
  if(fileNameTmp.isEmpty()) return;
  if(openImage(fileNameTmp,true,false,false,true))
    {
      if((ttype==TXSTOCKTHUMB) || (ttype==TEMPLATETHUMB))
        {
          // the gallery is a directory listing: import the file so it persists across restarts
          QFileInfo src(fileNameTmp);
          QDir dstDir(imageFilePath);
          if(src.absoluteDir()!=dstDir)
            {
              QString dst=dstDir.filePath(src.fileName());
              for(int i=1;QFile::exists(dst);i++)
                {
                  dst=dstDir.filePath(QString("%1-%2.%3").arg(src.completeBaseName()).arg(i).arg(src.suffix()));
                }
              if(QFile::copy(fileNameTmp,dst))
                {
                  fileNameTmp=dst;
                }
              else
                {
                  addToLog(QString("Unable to copy %1 to %2").arg(fileNameTmp).arg(dst),LOGIMAG);
                }
            }
        }
      imageFileName=fileNameTmp;
      if(ttype==TEMPLATETHUMB)
        {
          templatesChangedEvent *ce = new templatesChangedEvent( );
          QApplication::postEvent(dispatcherPtr, ce );  // Qt will delete it when done
        }
      else if((ttype==TXIMG) ||(ttype==PREVIEW))
        {
          emit imageChanged();
        }

    }
}



void imageViewer::slotNew()
{
  // only offered for templates: a new, empty template
#ifndef Q_OS_ANDROID   // the Qt Quick screens have their own editor (#215)
  callEditorEvent *ce = new callEditorEvent(QString());
  QApplication::postEvent(dispatcherPtr, ce );  // Qt will delete it when done
#endif
}


void imageViewer::slotUploadFTP()
{
  QString remoteDir;
  switch (ttype) {
    case RXSSTVTHUMB:
      remoteDir = ftpRemoteSSTVDirectory;
      break;
    case RXDRMTHUMB:
      remoteDir = ftpRemoteDRMDirectory;
      break;
    default:
      break;
    }
  if (!remoteDir.isEmpty())
    dispatcherPtr->uploadToRXServer(remoteDir, imageFileName);
}


void imageViewer::slotView()
{
  // parentless and non-modal so the window manager treats it as an independent window
  bool haveFile=!imageFileName.isEmpty() && QFileInfo::exists(imageFileName);
  QImage img;
  if(!haveFile)
    {
      // live RX image has no file: show the in-memory image
      img=sourceImage.isNull() ? displayedImage : sourceImage;
      if(gridActive()) img=segImages.value(activeSeg);   // only the selected segment
      if(img.isNull()) return;
    }
#ifndef Q_OS_ANDROID   // no separate viewer window on a phone: the Qt Quick screens zoom the picture themselves (#215)
  extViewer *vm=new extViewer(nullptr);
  vm->setAttribute(Qt::WA_DeleteOnClose);
  if(haveFile) vm->setup(imageFileName);
  else vm->setup(img,tr("RX image"));
  vm->setDenoisable(canDenoiseView());
  vm->show();
#endif
}


void imageViewer::slotBGColorChanged()
{
  QPalette mpalette;
  mpalette.setColor(QPalette::Window,backGroundColor);
  setBackgroundRole(QPalette::Window);
  mpalette.setColor(QPalette::WindowText, Qt::yellow);
  setPalette(mpalette);
}

void imageViewer::slotProperties()
{
  // the live RX image is built in memory, so orgWidth/orgHeight were never set for it
  int orgWidth=this->orgWidth;
  int orgHeight=this->orgHeight;
  if(orgWidth<=0 || orgHeight<=0)
    {
      const QImage &img=gridActive() ? segImages.value(activeSeg) : (sourceImage.isNull() ? displayedImage : sourceImage);
      orgWidth=img.width();
      orgHeight=img.height();
    }
  if(orgWidth<=0 || orgHeight<=0)
    {
      QMessageBox::information(this,"Image Properties","No image",QMessageBox::Ok);
      return;
    }
  QFileInfo fi(imageFileName);
  if(fi.exists())
    {
      QMessageBox::information(this,"Image Properties",
                               "File: " + imageFileName
                               + "\n File size:     " + QString::number(fi.size())
                               + "\n Image width:   " + QString::number(orgWidth)
                               + "\n Image height:  " + QString::number(orgHeight)
                               + "\n Last Modified: " + fi.lastModified().toString()
                               ,QMessageBox::Ok);
    }
  else
    {
      QMessageBox::information(this,"Image Properties",
                               " Image width:   " + QString::number(orgWidth)
                               + "\n Image height:  " + QString::number(orgHeight)
                               ,QMessageBox::Ok);
    }

}

void imageViewer::slotZoomIn()
{
  zoom(clickPos,+1);
}

void imageViewer::slotZoomOut()
{
  zoom(clickPos,-1);
}


void imageViewer::slotToTX()
{
  toTx(-1);
}

void imageViewer::slotToTXSegment(QAction *a)
{
  toTx(a->data().toInt());
}

// seg: TX grid segment, -1 = first empty one (else 0)
void imageViewer::toTx(int seg)
{
  if(selected && isGalleryThumb())
    {
      emit toTxSelected(seg);
      return;
    }
  moveToTxEvent *mt=0;
  addToLog(QString("ToTx: %1").arg(imageFileName),LOGTXMAIN);
  mt=new moveToTxEvent(imageFileName,seg);
  QApplication::postEvent(dispatcherPtr, mt); // Qt will delete it when done
}


void imageViewer::save(QString fileName,QString fmt,bool convertRGB, bool source)
{
  QImage im;
  if(source)
    {
      if(sourceImage.isNull()) return;
    }
  else
    {
      if(displayedImage.isNull()) return;
    }
  if(!convertRGB)
    {
      if(source) im=sourceImage;
      else im=displayedImage;
    }
  else
    {
      if(source) im=sourceImage.convertToFormat(QImage::Format_RGB32);
      else im=displayedImage.convertToFormat(QImage::Format_RGB32);
    }
  saveImageFile(im,fileName,fmt);
}

// Compress for DRM with the selected codec. JPEG2000 aims for a compression ratio, AVIF for the byte budget compressSize.
// Falls back to JPEG2000 when AVIF cannot be written, so a transmission is never blocked by a missing plugin.
QByteArray imageViewer::encodeCompressed(const QImage &rgb,QImage &decoded,int &size,int ratio)
{
  QByteArray data;
  if(drmEncoding==ENCAVIF)
    {
      int q=0;
      if(avifWriteSupported()) data=avifEncode(rgb,compressSize,&decoded,&q,lastAvifQuality);
      if(!data.isEmpty() && !decoded.isNull())
        {
          compressedExt="avif";
          size=data.size();
          lastAvifQuality=q;
          addToLog(QString("AVIF quality %1, %2 bytes (target %3)").arg(q).arg(size).arg(compressSize),LOGIMAG);
          return data;
        }
      addToLog("AVIF encoding failed, using JPEG2000",LOGIMAG);
      statusBarPtr->showMessage("AVIF encoding unavailable, using JPEG2000");
    }
  jp2IO jp2;
  compressedExt="jp2";
  return jp2.encode(rgb,decoded,size,ratio);
}

bool imageViewer::copyToBuffer(QByteArray *ba)
{
  QImage im;
  QImage cvimg;
  int fileSize=0;   // stays 0 when the encode gives nothing
  finishPendingEncode();   // a slider-driven background encode must land before its data is read
  if(displayedImage.isNull())
    {
      return false;
    }
  cvimg=displayedImage.convertToFormat(QImage::Format_RGB32);
  int compressionRatio;
#if (QT_VERSION < QT_VERSION_CHECK(5,10,0))
  compressionRatio=cvimg.byteCount()/compressSize;
#else
  compressionRatio=cvimg.sizeInBytes()/compressSize;
#endif

  if (compressedImageData.isEmpty())
    {
      compressedImageData=encodeCompressed(cvimg,im,fileSize,compressionRatio);
    }
  *ba = compressedImageData;
  if (compressedImageData.isEmpty())
    {
      return false;
    }
  return true;
}


bool imageViewer::avifWanted() const
{
  return drmEncoding==ENCAVIF && avifWriteSupported();
}

uint  imageViewer:: setQuality(int step,int scaleDivisor,bool usesCompression)
{
  qualityMode=true;
  qualityStep=drmClampStep(step);
  scaleDiv=qMax(0,scaleDivisor);
  return renderForCompression(usesCompression);
}

uint  imageViewer:: setSize(int tcompressSize, bool usesCompression)
{
  compressSize=tcompressSize; //always set it
  qualityMode=false;
  return renderForCompression(usesCompression);
}

uint imageViewer::renderForCompression(bool usesCompression)
{
  if(!usesCompression)
    {
      applyTemplate();
#if (QT_VERSION < QT_VERSION_CHECK(5,10,0))
      fileSize=sourceImage.byteCount();
#else
      fileSize=sourceImage.sizeInBytes();
#endif
    }
  else
    {
      fileSize=applyTemplate();
    }
  return fileSize;

}

bool imageViewer::reload()
{
  return openImage(imageFileName ,true,false,false,true);
}


void imageViewer::setParam(QString templateFn,bool usesTemplate,int width,int height)
{
  targetWidth=width;
  targetHeight=height;
  templateFileName=templateFn;
  useTemplate=usesTemplate;
  applyTemplate();
  displayImage();
}

void imageViewer::setFitMode(int mode)
{
  int slot=curSlot();
  mode=qBound((int)FITSTRETCH,mode,(int)FITFREE);
  if(segFit.value(slot)==mode) return;
  segFit[slot]=mode;
  resetFraming(slot);
}

void imageViewer::setDefaultFit(int mode)
{
  segFit.fill(qBound((int)FITSTRETCH,mode,(int)FITFREE),MAXSEGMENTS);
  emit fitModeChanged(segFit.value(curSlot()));
}

// a single DRM image keeps its own dimensions, so zoom/pan is its only framing
bool imageViewer::drmSingle() const
{
  return (ttype==TXIMG) && (transmissionModeIndex==TRXDRM) && !gridActive();
}

int imageViewer::fitOf(int slot) const
{
  return drmSingle() ? (int)FITFREE : segFit.value(slot);
}

// Free framing has been changed from the default (whole image, centred)
bool imageViewer::isFramed(int slot) const
{
  return segZoom.value(slot,1.0)!=1.0 || !segPan.value(slot).isNull();
}

// SSTV re-renders at once; DRM re-encodes (JP2), so coalesce the burst of events from a drag or wheel
void imageViewer::framingChanged(int slot)
{
  if(transmissionModeIndex==TRXDRM)
    {
      previewFraming(slot);
      framingTimer.start();
    }
  else
    {
      applyTemplate();
      displayImage();
    }
}

// Live feedback while zooming/panning in DRM: move the last rendered cell around with a transform
// (on a copy shrunk to the window), instead of re-rendering and JP2 encoding on every event.
// The real render happens once the gesture settles (slotFramingApply).
void imageViewer::previewFraming(int slot)
{
  if(displayedImage.isNull()) return;
  if(previewBase.isNull())
    {
      QSize sz=displayedImage.size().scaled(qMax(1,width()-2),qMax(1,height()-2),Qt::KeepAspectRatio);
      previewBase=displayedImage.scaled(sz,Qt::IgnoreAspectRatio,Qt::FastTransformation).convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }
  QImage pv=previewBase;
  QRect cell=cellRect(slot,pv.size());
  QImage old=previewBase.copy(cell);
  double s=segZoom.value(slot,1.0)/renderedZoom.value(slot,1.0);
  QPointF c0(cell.x()+cell.width()/2.0+renderedPan.value(slot).x()*cell.width(),
             cell.y()+cell.height()/2.0+renderedPan.value(slot).y()*cell.height());
  QPointF c1(cell.x()+cell.width()/2.0+segPan.value(slot).x()*cell.width(),
             cell.y()+cell.height()/2.0+segPan.value(slot).y()*cell.height());
  QPainter painter(&pv);
  painter.setClipRect(cell);
  painter.fillRect(cell,imageBackGroundColor);
  painter.translate(c1);
  painter.scale(s,s);
  painter.translate(-c0);
  painter.drawImage(cell.topLeft(),old);
  painter.end();
  setPixmap(withGridOverlay(QPixmap::fromImage(pv)));
}

void imageViewer::slotFramingApply()
{
  if(transmissionModeIndex==TRXDRM) emit imageChanged();   // txWidget re-encodes through setSize()
  else {applyTemplate();displayImage();}
}

Qt::AspectRatioMode imageViewer::slotAspect(int slot) const
{
  switch(segFit.value(slot))
    {
    case FITCROP: return Qt::KeepAspectRatioByExpanding;
    case FITFIT:
    case FITFREE: return Qt::KeepAspectRatio;
    default: return Qt::IgnoreAspectRatio;
    }
}

void imageViewer::resetFraming(int slot)
{
  if(slot<0 || slot>=MAXSEGMENTS) return;
  segZoom[slot]=1.0;
  segPan[slot]=QPointF();
}

// true when pos is over a TX image / grid cell that is in Free framing mode
bool imageViewer::freeSlotAt(const QPoint &pos,int &slot)
{
  slot=0;
  if(ttype!=TXIMG || displayedImage.isNull() || ((transmissionModeIndex!=TRXDRM) && (targetWidth<=0 || targetHeight<=0))) return false;
  slot=gridActive() ? segmentAt(pos) : 0;
  return fitOf(slot)==FITFREE && !slotImage(slot).isNull();
}

void imageViewer::slotResetFraming()
{
  resetFraming(curSlot());
  framingChanged(curSlot());
}

bool imageViewer::freeFraming() const
{
  return ttype==TXIMG && !displayedImage.isNull() && fitOf(curSlot())==FITFREE && !slotImage(curSlot()).isNull();
}

// The zoom and pan after zooming by scale about focus and moving by shift, from the framing zoom0/pan0 (the wheel's zoom about the cursor and the
// drag's pan, as one step). The pan is kept inside what the picture allows at the NEW zoom.
void imageViewer::framingFrom(int slot,double zoom0,const QPointF &pan0,double scale,const QPointF &focus,const QPointF &shift,double &zoom,QPointF &pan) const
{
  QSize frame=displayedImage.size();
  QRect cell=cellRect(slot,frame);
  zoom=qBound(0.25,zoom0*scale,8.0);
  QPointF p(focus.x()*frame.width(),focus.y()*frame.height());
  // keep the image point under the focus where it was, then move
  QPointF centre(cell.x()+cell.width()/2.0+pan0.x()*cell.width(),
                 cell.y()+cell.height()/2.0+pan0.y()*cell.height());
  QPointF nc=p-(p-centre)*(zoom/zoom0)+QPointF(shift.x()*frame.width(),shift.y()*frame.height());
  pan=clampPan(slot,cell.size(),QPointF((nc.x()-cell.x()-cell.width()/2.0)/cell.width(),
                                        (nc.y()-cell.y()-cell.height()/2.0)/cell.height()),zoom);
}

void imageViewer::beginFreeGesture()
{
  int slot=curSlot();
  gestureZoom=segZoom.value(slot,1.0);
  gesturePan=segPan.value(slot);
  gestureSource=QImage();
  const int side=1280;
  if(!gridActive() && qMax(sourceImage.width(),sourceImage.height())>side)
    gestureSource=sourceImage.scaled(side,side,Qt::KeepAspectRatio,Qt::SmoothTransformation);
}

bool imageViewer::setFreeGesture(double scale,const QPointF &focus,const QPointF &shift)
{
  if(!freeFraming() || scale<=0.0) return false;
  int slot=curSlot();
  double zoom;
  QPointF pan;
  framingFrom(slot,gestureZoom,gesturePan,scale,focus,shift,zoom,pan);
  if(zoom==segZoom.value(slot,1.0) && pan==segPan.value(slot)) return false;
  segZoom[slot]=zoom;
  segPan[slot]=pan;
  if(transmissionModeIndex==TRXDRM) return true;   // freePreview() draws it; the encode waits for the end
  // an analog picture is drawn at once with its template, from the smaller copy of a large one (the full size comes at the end)
  const QImage full=sourceImage;
  const bool small=!gestureSource.isNull() && !gridActive();
  if(small) sourceImage=gestureSource;
  applyTemplate();
  displayImage();
  if(small) sourceImage=full;
  return true;
}

void imageViewer::endFreeGesture()
{
  gestureSource=QImage();
  if(!freeFraming()) return;
  slotFramingApply();   // analog: the full size picture; digital: encoded now (txWidget does it on imageChanged)
}

QImage imageViewer::freePreview(int maxSide)
{
  if(!drmSingle() || sourceImage.isNull()) return QImage();
  const QImage full=sourceImage;
  const bool small=!gestureSource.isNull();
  if(small) sourceImage=gestureSource;
  QSize sz=full.size().scaled(maxSide,maxSide,Qt::KeepAspectRatio);
  QImage out=renderTemplated(qMax(1,sz.width()),qMax(1,sz.height())).convertToFormat(QImage::Format_ARGB32);
  if(small) sourceImage=full;
  return out;
}

bool imageViewer::adjustFree(double scale,const QPointF &focus,const QPointF &shift)
{
  if(!freeFraming()) return false;
  beginFreeGesture();
  const bool changed=setFreeGesture(scale,focus,shift);
  endFreeGesture();
  return changed;
}

// the original image of a slot (the composed frame replaces sourceImage while a grid is active)
const QImage &imageViewer::slotImage(int slot) const
{
  return gridActive() ? segImages[qBound(0,slot,MAXSEGMENTS-1)] : sourceImage;
}

// cell of a slot inside a frame of the given size (same split as composeGrid)
QRect imageViewer::cellRect(int slot,const QSize &frame) const
{
  if(!gridActive()) return QRect(QPoint(0,0),frame);
  int w=frame.width(),h=frame.height();
  int c=slot%gridCols,r=slot/gridCols;
  return QRect(c*w/gridCols,r*h/gridRows,(c+1)*w/gridCols-c*w/gridCols,(r+1)*h/gridRows-r*h/gridRows);
}

// keep a Free image covering the cell (if larger than it) or inside it (if smaller)
QPointF imageViewer::clampPan(int slot,const QSize &cell,const QPointF &pan,double zoom) const
{
  const QImage &img=slotImage(slot);
  if(img.isNull() || cell.isEmpty()) return QPointF();
  if(zoom<0) zoom=segZoom.value(slot,1.0);
  QSizeF sz=QSizeF(img.size().scaled(cell,Qt::KeepAspectRatio))*zoom;
  double mx=qAbs(sz.width()-cell.width())/2.0/cell.width();
  double my=qAbs(sz.height()-cell.height())/2.0/cell.height();
  return QPointF(qBound(-mx,pan.x(),mx),qBound(-my,pan.y(),my));
}

void imageViewer::drawCell(QPainter &painter,const QImage &img,const QRect &cell,int slot)
{
  painter.setClipRect(cell);
  if(fitOf(slot)==FITFREE)
    {
      QSize base=img.size().scaled(cell.size(),Qt::KeepAspectRatio);
      QSize sz(qMax(1,qRound(base.width()*segZoom.value(slot,1.0))),qMax(1,qRound(base.height()*segZoom.value(slot,1.0))));
      QPointF pan=clampPan(slot,cell.size(),segPan.value(slot));
      QImage scaled=img.scaled(sz,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
      double cx=cell.x()+cell.width()/2.0+pan.x()*cell.width();
      double cy=cell.y()+cell.height()/2.0+pan.y()*cell.height();
      painter.drawImage(qRound(cx-sz.width()/2.0),qRound(cy-sz.height()/2.0),scaled);
    }
  else
    {
      // same Stretch/Crop/Fit handling as a whole image, applied per cell
      QImage scaled=img.scaled(cell.size(),slotAspect(slot),Qt::SmoothTransformation);
      painter.drawImage(cell.x()+(cell.width()-scaled.width())/2,cell.y()+(cell.height()-scaled.height())/2,scaled);
    }
}

// single image scaled to the tw x th frame with its framing mode
QImage imageViewer::frameSingle(int tw,int th)
{
  if(!gridActive() && fitOf(0)==FITFREE)
    {
      QImage out(tw,th,QImage::Format_ARGB32_Premultiplied);
      out.fill(imageBackGroundColor);
      QPainter painter(&out);
      drawCell(painter,sourceImage,QRect(0,0,tw,th),0);
      painter.end();
      return out;
    }
  // a composed grid already has the frame size, so only a single image is really scaled here
  QImage scaledImage=sourceImage.scaled(tw,th,gridActive() ? Qt::IgnoreAspectRatio : slotAspect(0),Qt::SmoothTransformation);
  // Crop to intended dimensions at the centre of the image
  return scaledImage.copy((scaledImage.width()-tw)/2,(scaledImage.height()-th)/2,tw,th);
}

/*! the picture shown in a template's replay slot: the image in the TX tab's preview widget (null when there is none) */
static QImage replayPicture()
{
  if(txWidgetPtr==nullptr) return QImage();
  QString fn=txWidgetPtr->getPreviewFilename();
  if(fn.isEmpty()) return QImage();
  // the same file is wanted again for every frame of a live camera picture: decoded again only when it changed
  static QString cachedFn;
  static QDateTime cachedTime;
  static qint64 cachedSize=-1;
  static QImage cachedImage;
  QFileInfo info(fn);
  if(fn==cachedFn && info.lastModified()==cachedTime && info.size()==cachedSize && !cachedImage.isNull()) return cachedImage;
  imageViewer imv;
  if(!imv.openImage(fn,false,false,false,false)) return QImage();
  cachedFn=fn;
  cachedTime=info.lastModified();
  cachedSize=info.size();
  cachedImage=*imv.getImagePtr();
  return cachedImage;
}

bool imageViewer::templateInUse() const
{
  return !templateFileName.isEmpty() && useTemplate;
}

/*! the picture framed to tWidth x tHeight (0 x 0: as it is) with the template over it, when one is in use:
 *  what the picture on air looks like before the DRM encode. Shared by applyTemplate() and setLiveFrame(). */
QImage imageViewer::renderTemplated(int tWidth,int tHeight)
{
  if(!templateInUse())
    {
      addToLog(QString("No Template, targetW,H=%1,%2").arg(targetWidth).arg(targetHeight), LOGIMAG);
      if(tWidth!=0 && tHeight!=0) return frameSingle(tWidth,tHeight);
      return sourceImage;
    }
  addToLog("apply template",LOGIMAG);

  // a damaged or unreadable template leaves the picture as it is (the legacy code overlaid an empty scene)
  tpl::LoadResult tl=tpl::loadFileCached(templateFileName);
  if(!tl.ok)
    {
      addToLog(QString("template %1 not applied: %2").arg(templateFileName,tl.error),LOGIMAG);
      return sourceImage;
    }
  tpl::RenderOptions opt;
  opt.vars.insert('c',toCall);
  opt.vars.insert('r',rsv);
  opt.vars.insert('o',toOperator);
  tpl::addDateTimeVars(opt.vars,QDateTime::currentDateTime());
  opt.vars.insert('m',myCallsign);
  opt.vars.insert('q',myQth);
  opt.vars.insert('l',myLocator);
  opt.vars.insert('n',myLastname);
  opt.vars.insert('f',myFirstname);
  opt.vars.insert('v',qsstvVersion);
  opt.vars.insert('x',comment1);
  opt.vars.insert('y',comment2);
  opt.vars.insert('z',comment3);
  opt.vars.insert('a',latitude);
  opt.vars.insert('b',longitude);
  opt.vars.insert('g',place);
  opt.vars.insert('h',gridFromPosition(latitude,longitude));
  opt.vars.insert('s',QString::number(lastAvgMER,'g',2));
  if(tl.doc.hasReplay()) opt.replay=replayPicture();

  addToLog(QString("Template size=%1,%2, SourceW,H=%3,%4 TargetW,H=%5,%6").
           arg(tl.doc.canvas.width()).arg(tl.doc.canvas.height()).
           arg(sourceImage.width()).arg(sourceImage.height()).
           arg(tWidth).arg(tHeight),
           LOGIMAG);
  QImage templatedImage;
  if(tWidth!=0 && tHeight!=0)
    {
      QImage overlayedImage=frameSingle(tWidth,tHeight).convertToFormat(QImage::Format_ARGB32);
      templatedImage=tpl::overlay(tl.doc,overlayedImage,opt);
    }
  else
    {
      templatedImage=tpl::overlay(tl.doc,sourceImage,opt);
    }
  addToLog(QString("resultImageW,H=%1,%2").arg(templatedImage.width()).arg(templatedImage.height()), LOGIMAG);
  return templatedImage;
}

/*! A live camera picture (WA8LMF Beacon Mode, #150) in place of the TX picture: shown framed with the template over it, the
 *  way it would go out, but not encoded (a DRM encode takes too long for a live picture) and without the side effects of a
 *  loaded picture (framing, file name, imageChanged()). The next applyTemplate() re-renders from the frame. */
bool imageViewer::setLiveFrame(const QImage &frame)
{
  if(ttype!=TXIMG || frame.isNull() || gridActive()) return false;
  cancelPendingEncode();
  sourceImage=frame;
  imageFileName.clear();   // the picture is no file any more: nothing may take an older file for it (a DRM picture sent as is, the name of the saved copy)
  previewBase=QImage();
  displayedImage=renderTemplated(targetWidth,targetHeight).convertToFormat(QImage::Format_ARGB32);
  compressedImageData.clear();
  validImage=true;
  if(!uiMode::qml()) displayImage();   // the Qt Quick screens draw displayedImage themselves: this widget is never shown there
  emit liveFrameShown();
  return true;
}

bool imageViewer::renderedPosition(double &lat,double &lon) const
{
  return parseCoordinateText(renderedLatitude,true,lat) && parseCoordinateText(renderedLongitude,false,lon);
}

int imageViewer::applyTemplate()
{
  //  qDebug() << "applyTemplate";
  QImage resultImage;
  int tWidth=targetWidth,tHeight=targetHeight;
  int compRatio;
  int byteCount;

  cancelPendingEncode();   // a newer render supersedes a background encode still running
  renderedZoom=segZoom;   // what this render shows (reference for the live DRM preview)
  renderedPan=segPan;
  previewBase=QImage();
  if(gridActive())
    {
      if(transmissionModeIndex==TRXDRM)
        {
          // DRM has no mode size: a grid is composed on a PD120 sized canvas
          tWidth=DRMGRIDWIDTH;
          tHeight=DRMGRIDHEIGHT;
        }
      sourceImage=composeGrid(tWidth,tHeight);
    }
  if(sourceImage.isNull()) return 0;
  if(ttype!=TXIMG) return 0;
  if(transmissionModeIndex==TRXDRM)
    {
      useCompression=true;
    }
  else
    {
      useCompression=false;
    }
  if(!qualityMode)
    {
#if (QT_VERSION < QT_VERSION_CHECK(5,10,0))
      compRatio=((sourceImage.convertToFormat(QImage::Format_RGB32).byteCount()*3)/4)/compressSize; // first estimate without template
#else
      compRatio=((sourceImage.convertToFormat(QImage::Format_RGB32).sizeInBytes()*3)/4)/compressSize; // first estimate without template
#endif
    }
  else compRatio=0;
  if (tWidth==0 && tHeight==0 && useCompression)
    {
      // No template or grid fixes the size: the picture may be made smaller before it is compressed (faster, and at a
      // low quality a smaller picture with fewer artifacts beats a large soft one).
      // The resolution box says by how much. Auto Resolution (quality mode) fits the picture to about 640x480 pixels, which is
      // what a DRM picture usually is and what goes out in a few minutes; the byte target mode decides from the compression ratio
      // that the size asks for: about every 50 is where the ratio stops making much difference to the size, and where detail is
      // lost to the compression anyway.
      int div=1;
      if(qualityMode)
        {
          if(scaleDiv>0) div=scaleDiv;
          else
            {
              const QSize fit=drmAutoSize(sourceImage.size());
              if(fit!=sourceImage.size())
                {
                  tWidth=fit.width();
                  tHeight=fit.height();
                }
            }
        }
      else if(sourceImage.width()>1000 || sourceImage.height()>1000)
        {
          addToLog(QString("CompressionRatio=%1").arg(compRatio),LOGIMAG);
          div=drmAutoDivisor(compRatio);
        }
      if(div>1)
        {
          tWidth =qMax(1,sourceImage.width() / div);
          tHeight=qMax(1,sourceImage.height() / div);
        }
    }

  // a zoomed/panned single DRM image is rendered on a canvas the size of the (possibly pre-scaled) image
  bool framedSingle=drmSingle() && isFramed(0);
  if(framedSingle && tWidth==0 && tHeight==0)
    {
      tWidth=sourceImage.width();
      tHeight=sourceImage.height();
    }

  renderedLatitude=latitude;     // the position the picture on air is drawn with
  renderedLongitude=longitude;
  resultImage=renderTemplated(tWidth,tHeight);
  if(!templateInUse()) displayedImage=resultImage;
  if(useCompression)
    {
      int fileSize=0;   // stays 0 when the encode gives nothing: it was left as it was, and a large garbage value made "the original file is smaller" true, so a failed encode sent the original file at random
#if (QT_VERSION < QT_VERSION_CHECK(5,10,0))
      byteCount=(resultImage.convertToFormat(QImage::Format_RGB32).byteCount()*3)/4;
#else
      byteCount=(resultImage.convertToFormat(QImage::Format_RGB32).sizeInBytes()*3)/4;
#endif
      // the Quality slider: the step is a number of bits per pixel, so what the picture is compressed to follows from the pixels it has now
      // (after the resolution box); JPEG2000 aims for that as a ratio, AVIF searches the quality that fits
      if(qualityMode) compressSize=drmBudgetBytes(qualityStep,resultImage.width()*resultImage.height());
      compRatio=byteCount/compressSize;



      // jp2io only uses the RGB component of the RGB32 data
      // so the compression ratio is calculated for 3/4 of the image size
      // so its better to calculate the end result for 3/4 of the source imag

      QImage rgb=resultImage.convertToFormat(QImage::Format_RGB32);
      if(asyncEncode)
        {
          startAsyncEncode(rgb,compRatio,framedSingle);   // slotEncodeDone() finishes the job
          return 0;
        }
      compressedImageData=encodeCompressed(rgb,compressedImage,fileSize,compRatio);

      //      qDebug() << "byteCount image" << byteCount
      //               << "compRatio"  << compRatio << "filesize" << fileSize  << "ratio"   << (float)byteCount/(float)fileSize;

      this->fileSize=finishCompression(framedSingle,compRatio,fileSize);   // what getFileSize() shows: callers such as setParam() (a dropped picture, a template) do not look at the return value
      return this->fileSize;
    }
  else
    {
      displayedImage=resultImage.convertToFormat(QImage::Format_ARGB32);
      compressedImageData.clear();
#if (QT_VERSION < QT_VERSION_CHECK(5,10,0))
      return displayedImage.byteCount();
#else
      return displayedImage.sizeInBytes();
#endif
    }
}

// The part of applyTemplate() that follows the DRM encode: prefer the original file if it is smaller, publish the result
int imageViewer::finishCompression(bool framedSingle,int compRatio,int fileSize)
{
  bool useOriginal=false;
  // The picture file itself goes out when it is smaller than the compressed picture (byte target mode: the repeater, --encode). With the
  // Quality slider and the resolution box what they say is what is sent: a photo of several MB would otherwise go out as it is.
  if (!qualityMode && !useTemplate && !imageFileName.isEmpty() && !framedSingle && !gridActive())
    {
      QFile original(imageFileName);
      if (original.open(QIODevice::ReadOnly) && (original.size() < fileSize))
        {
          //              qDebug() << "original size" << original.size();
          useOriginal=true;
          compressedFilename=imageFileName;
          addToLog(QString("Using original image data (%1 bytes)").arg(original.size()),LOGIMAG);
          statusBarPtr->showMessage("Using original Image (smaller)");
          compressedImageData = original.readAll();
          displayedImage.load(imageFileName);
        }
    }
  if (!useOriginal)
    {
      displayedImage=compressedImage;
      int pos;
      pos=imageFileName.lastIndexOf(".",-1);
      compressedFilename=imageFileName.left(pos)+"."+compressedExt;
      statusBarPtr->showMessage("");
      addToLog(QString("Image Compressed to %1 bytes").arg(compressedImageData.size()),LOGIMAG);
      addToLog(QString("displayedImageW,H=%1,%2  compRatio=%3").
               arg(displayedImage.width()).arg(displayedImage.height()).
               arg(compRatio),
               LOGIMAG);
    }
  addToLog(QString("compressed size %1").arg(compressedImageData.size()),LOGIMAG);
  return compressedImageData.size();
}

// ---- noise reduction of a saved picture (#218) ----

/** a saved analog SSTV picture that can be cleaned: the live receive picture only once it has been saved (it has no file before) */
bool imageViewer::canDenoise() const
{
  if(ttype==RXDRMTHUMB || (ttype==RXIMG && transmissionModeIndex!=TRXSSTV)) return false;
  return !imageFileName.isEmpty() && QFileInfo::exists(imageFileName) && !QFileInfo(imageFileName).completeBaseName().endsWith("_clean");
}

/**
  Denoise (Exp): the file of the picture is read, cleaned and saved as <name>_clean.<ext> in the same directory by a worker thread
  (the receiver and the window go on); the picture shown and its file are not changed. The result turns up in the gallery.
*/
void imageViewer::slotDenoise()
{
  if(!canDenoise()) return;
  startDenoise(imageFileName);
}

/**
  The worker of the gallery's "Denoise (Exp)": `file` is cleaned in a thread of its own
  and saved as <name>_clean.<ext> next to it.
*/
void imageViewer::startDenoise(const QString &file)
{
  if(!noiseReduce::available()) return;
  auto job=std::make_shared<DenoiseJob>();
  job->in=file;
  job->out=noiseReduce::cleanedName(file);
  if(job->out==job->in) return;
  if(statusBarPtr) statusBarPtr->showMessage(tr("Cleaning up noise: %1 ...").arg(QFileInfo(job->in).fileName()));
  job->thread=QThread::create([job]() {job->error=noiseReduce::cleanFile(job->in,job->out);});
  // the end is handled by the application, not by a viewer: a thumbnail is gone when the gallery is rebuilt
  connect(job->thread,&QThread::finished,qApp,[job]()
    {
      if(!job->error.isEmpty())
        {
          if(statusBarPtr) statusBarPtr->showMessage(tr("Cannot clean up %1: %2").arg(QFileInfo(job->in).fileName(),job->error),10000);
          return;
        }
      if(statusBarPtr) statusBarPtr->showMessage(tr("Saved: %1").arg(job->out),10000);
      platformFiles::exportToGallery(job->out);   // Android: the cleaned copy shows up in the phone gallery too
      if(galleryWidgetPtr) galleryWidgetPtr->changedMatrix(imageViewer::RXSSTVTHUMB);
    });
  connect(job->thread,&QThread::finished,job->thread,&QObject::deleteLater);
  job->thread->start();
}

/** the viewer window offers the check box for a received analog picture (the noise reduction is trained on those), but not for a copy that is clean already */
bool imageViewer::canDenoiseView() const
{
  if(!(ttype==RXSSTVTHUMB || (ttype==RXIMG && transmissionModeIndex==TRXSSTV))) return false;
  return imageFileName.isEmpty() || !QFileInfo(imageFileName).completeBaseName().endsWith("_clean");
}

/**
  Denoise (image chain) on the Receive tab: when a picture is complete (dispatcher::saveRxSSTVImage) a copy of it is cleaned in a worker thread.
  The result is saved next to the picture as <name>_clean.<ext> when the picture was saved (rawFile), and shown in the Receive tab's picture in
  place of the one received. If a new picture has been started in the meantime (clear() counts them) the viewer belongs to that picture
  and is left alone; the copy is still saved.
*/
void imageViewer::denoiseReceived(const QString &rawFile)
{
  if(!noiseReduce::available() || displayedImage.isNull()) return;
  denoiseSource=displayedImage.convertToFormat(QImage::Format_RGB32);   // a deep copy: the receiver paints into displayedImage
  denoiseConf=confidence.copy();     // where the signal faded or static hit (issue #218)
  denoiseRawFile=rawFile;
  showingDenoised=false;
  startReceivedDenoise();
}

/**
  The image boxes under Quality Enhance (exp) changed: if the picture shown is a denoised one, the chain runs again with the steps now chosen,
  on the picture as received (not on the denoised one), and the result replaces it here and in <name>_clean. One job at a time: a change while
  one is working runs once more when it ends, so quick clicks end with the last setting and the file is never written by two jobs at once.
*/
void imageViewer::redenoise()
{
  if(denoiseSource.isNull()) return;                   // this picture was never denoised here
  if(denoiseRunning>0) {denoiseAgain=true; return;}     // also the first job of the picture: it started with the old steps
  if(showingDenoised) startReceivedDenoise();
}

void imageViewer::startReceivedDenoise()
{
  struct Job {QImage in,conf,out;QString outFile,error;quint64 generation,request;bool again;};
  auto job=std::make_shared<Job>();
  job->in=denoiseSource;
  job->conf=denoiseConf;
  job->generation=imageGeneration;
  job->request=++denoiseRequest;
  job->again=showingDenoised;
  if(!denoiseRawFile.isEmpty()) job->outFile=noiseReduce::cleanedName(denoiseRawFile);
  denoiseRunning++;
  if(statusBarPtr) statusBarPtr->showMessage(job->again ? tr("Denoising the received picture again ...") : tr("Denoising the received picture ..."));
  QThread *t=QThread::create([job]()
    {
      job->out=noiseReduce::clean(job->in,job->conf);
      if(job->out.isNull()) {job->error=QObject::tr("The picture is too small to denoise");return;}
      if(!job->outFile.isEmpty())
        {
          QString suffix=QFileInfo(job->outFile).suffix().toLower();
          if(suffix.isEmpty()) suffix="png";
          if(!saveImageFile(job->out,job->outFile,suffix)) job->error=QObject::tr("Cannot write %1").arg(job->outFile);
        }
    });
  connect(t,&QThread::finished,this,[this,job]()
    {
      denoiseRunning--;
      if(job->out.isNull())
        {
          if(statusBarPtr) statusBarPtr->showMessage(tr("Cannot denoise: %1").arg(job->error),10000);
          return;
        }
      if(!job->outFile.isEmpty() && job->error.isEmpty())
        {
          platformFiles::exportToGallery(job->outFile);   // Android: the copy shows up in the phone gallery too
          if(galleryWidgetPtr) galleryWidgetPtr->changedMatrix(imageViewer::RXSSTVTHUMB);
        }
      const bool current=job->generation==imageGeneration;
      if(current && job->request==denoiseRequest)
        {
          displayedImage=job->out.convertToFormat(QImage::Format_ARGB32_Premultiplied);
          displayImage();
          showingDenoised=true;
          qmlUi::rxImageDenoised();   // the Qt Quick receive canvas copies the viewer's picture only on its own events (#225)
        }
      if(statusBarPtr)
        statusBarPtr->showMessage(!job->error.isEmpty() ? tr("Cannot save the denoised picture: %1").arg(job->error)
                                  : job->outFile.isEmpty() ? tr("Showing the denoised picture (experimental)") : tr("Denoised picture shown and saved: %1").arg(job->outFile),10000);
      if(denoiseAgain && denoiseRunning==0)
        {
          denoiseAgain=false;
          if(current && showingDenoised) startReceivedDenoise();
        }
    });
  connect(t,&QThread::finished,t,&QObject::deleteLater);
  t->start();
}

// ---- background DRM encode (size slider, codec box) ----
// An AVIF quality search takes seconds on a big picture and a JPEG2000 encode (which also decodes its own result for
// the preview) takes a good part of a second, so the slider and the codec box hand them to a worker thread and go on.
// Only the newest request counts: a new render drops the result of the running one. The AVIF search polls a cancel flag
// between trial encodes and stops early; OpenJPEG has no way to stop, so a superseded JPEG2000 encode runs to its end
// in the background (each worker has its own jp2IO and its own temp file) and its result is thrown away.

void imageViewer::startAsyncEncode(const QImage &rgb,int compRatio,bool framedSingle)
{
  cancelPendingEncode();
  auto job=std::make_shared<EncodeJob>();
  job->rgb=rgb;
  job->target=compressSize;
  job->hint=lastAvifQuality;
  job->compRatio=compRatio;
  job->framedSingle=framedSingle;
  job->wantAvif=(drmEncoding==ENCAVIF);
  compressedImageData.clear();
  encodeJob=job;
  statusBarPtr->showMessage(job->wantAvif ? "Encoding AVIF..." : "Encoding JPEG 2000...");
  job->thread=QThread::create([job]()
    {
      if(job->wantAvif && avifWriteSupported())
        {
          job->data=avifEncode(job->rgb,job->target,&job->decoded,&job->quality,job->hint,&job->cancel);
          if(job->cancel.load()) return;   // superseded: nobody reads the result
          if(!job->data.isEmpty() && !job->decoded.isNull())
            {
              job->avifUsed=true;
              job->size=job->data.size();
              return;
            }
        }
      if(job->wantAvif) job->avifFailed=true;   // AVIF was asked for: slotEncodeDone() says it fell back
      jp2IO jp2;
      job->decoded=QImage();
      job->data=jp2.encode(job->rgb,job->decoded,job->size,job->compRatio);
    });
  connect(job->thread,&QThread::finished,this,[this,job]() { if(encodeJob==job) slotEncodeDone(); });
  connect(job->thread,&QThread::finished,job->thread,&QObject::deleteLater);
  job->thread->start();
}

void imageViewer::cancelPendingEncode()
{
  if(!encodeJob) return;
  encodeJob->cancel=true;
  encodeJob.reset();   // the thread's finished() handler sees a different (or no) job and does nothing
}

void imageViewer::finishPendingEncode()
{
  if(!encodeJob) return;
  encodeJob->thread->wait();
  slotEncodeDone();
}

void imageViewer::slotEncodeDone()
{
  if(!encodeJob) return;
  std::shared_ptr<EncodeJob> job=encodeJob;
  encodeJob.reset();
  int size=job->size;
  compressedImageData=job->data;
  compressedImage=job->decoded;
  if(job->avifUsed)
    {
      compressedExt="avif";
      lastAvifQuality=job->quality;
      addToLog(QString("AVIF quality %1, %2 bytes (target %3)").arg(job->quality).arg(size).arg(job->target),LOGIMAG);
    }
  else
    {
      compressedExt="jp2";
      if(job->avifFailed)
        {
          addToLog("AVIF encoding failed, using JPEG2000",LOGIMAG);
          statusBarPtr->showMessage("AVIF encoding unavailable, using JPEG2000");
        }
      else addToLog(QString("JPEG2000 %1 bytes (ratio %2)").arg(size).arg(job->compRatio),LOGIMAG);
    }
  fileSize=finishCompression(job->framedSingle,job->compRatio,size);   // what setSize() would have returned
  emit compressionReady();
}

int imageViewer::diplayedImageBytecount()
{
#if (QT_VERSION < QT_VERSION_CHECK(5,10,0))
  return (displayedImage.byteCount()*3)/4;
#else
  return (displayedImage.sizeInBytes()*3)/4;
#endif
}


// ---- stitched grid (TX image on modes larger than PD160) ----

void imageViewer::setGrid(int cols,int rows)
{
  if(ttype!=TXIMG) return;
  if(cols<1) cols=1;
  if(rows<1) rows=1;
  if((cols==gridCols) && (rows==gridRows)) return;
  bool wasGrid=gridActive();
  int n=cols*rows;
  // segments keep their slot (0..3) whatever the layout; slots beyond the layout stay remembered
  segImages.resize(MAXSEGMENTS);
  segFiles.resize(MAXSEGMENTS);
  if(wasGrid)
    {
      if(n==1 && !segImages[0].isNull())
        {
          // back to a single image: segment 0 becomes the image again
          sourceImage=segImages[0];
          imageFileName=segFiles[0];
        }
    }
  else if(!sourceImage.isNull())
    {
      // the single image becomes segment 0
      segImages[0]=sourceImage;
      segFiles[0]=imageFileName;
    }
  gridCols=cols;
  gridRows=rows;
  selectSegment(0);
  emit fitModeChanged(segFit.value(curSlot()));
  applyTemplate();
  displayImage();
  emit imageChanged();
}

int imageViewer::segmentAt(const QPoint &pos)
{
  if(displayedImage.isNull()) return activeSeg;
  QPoint p=mapToImage(pos);
  int c=qBound(0,p.x()*gridCols/qMax(1,displayedImage.width()),gridCols-1);
  int r=qBound(0,p.y()*gridRows/qMax(1,displayedImage.height()),gridRows-1);
  return r*gridCols+c;
}

void imageViewer::selectSegment(int seg)
{
  if(!gridActive()) return;
  activeSeg=qBound(0,seg,gridCols*gridRows-1);
  imageFileName=segFiles.value(activeSeg);
  const QImage seg_im=segImages.value(activeSeg);
  orgWidth=seg_im.width();
  orgHeight=seg_im.height();
  emit fitModeChanged(segFit.value(activeSeg));
}

void imageViewer::captureSegment(const QImage &im,const QString &fn)
{
  if(activeSeg>=segImages.size()) return;
  segImages[activeSeg]=im;
  segFiles[activeSeg]=fn;
  resetFraming(activeSeg);
}

QImage imageViewer::composeGrid(int w,int h)
{
  if(w<=0 || h<=0)
    {
      w=targetWidth;
      h=targetHeight;
    }
  if(w<=0 || h<=0)
    {
      w=gridCols*512;
      h=gridRows*400;
    }
  QImage out(w,h,QImage::Format_ARGB32_Premultiplied);
  out.fill(imageBackGroundColor);
  QPainter painter(&out);
  for(int r=0;r<gridRows;r++)
    {
      for(int c=0;c<gridCols;c++)
        {
          const QImage seg=segImages.value(r*gridCols+c);
          if(seg.isNull()) continue;
          QRect cell(c*w/gridCols,r*h/gridRows,(c+1)*w/gridCols-c*w/gridCols,(r+1)*h/gridRows-r*h/gridRows);
          drawCell(painter,seg,cell,r*gridCols+c);
        }
    }
  painter.end();
  return out;
}

QPixmap imageViewer::withGridOverlay(const QPixmap &pm)
{
  if(!gridActive() || pm.isNull()) return pm;
  QPixmap out=pm;
  QPainter p(&out);
  int w=out.width(),h=out.height();
  QPen pen(Qt::white);
  pen.setStyle(Qt::DashLine);
  p.setPen(pen);
  for(int c=1;c<gridCols;c++) p.drawLine(c*w/gridCols,0,c*w/gridCols,h);
  for(int r=1;r<gridRows;r++) p.drawLine(0,r*h/gridRows,w,r*h/gridRows);
  // outline the selected segment
  int ac=activeSeg%gridCols,ar=activeSeg/gridCols;
  QRect cell(ac*w/gridCols,ar*h/gridRows,(ac+1)*w/gridCols-ac*w/gridCols,(ar+1)*h/gridRows-ar*h/gridRows);
  p.setPen(QPen(Qt::yellow,2));
  p.drawRect(cell.adjusted(1,1,-1,-1));
  p.end();
  return out;
}

void imageViewer::resizeEvent(QResizeEvent *)
{
  previewBase=QImage();
  displayImage();
}

QImage *imageViewer::getDisplayedImage()
{
  return &displayedImage;
}





QImage imageViewer::clipboardImage()
{
  const QMimeData *md=QGuiApplication::clipboard()->mimeData();
  if(!md) return QImage();
  if(md->hasImage())
    {
      QImage im=qvariant_cast<QImage>(md->imageData());
      if(!im.isNull()) return im;
    }
  if(md->hasUrls())
    {
      const QList<QUrl> urls=md->urls();
      for(const QUrl &u: urls)
        {
          if(!u.isLocalFile()) continue;
          QImage im(u.toLocalFile());
          if(!im.isNull()) return im;
        }
    }
  return QImage();
}

void imageViewer::slotCopy()
{
  if(gridActive())
    {
      // copy only the selected segment's own image
      QImage seg=segImages.value(activeSeg);
      if(!seg.isNull()) QGuiApplication::clipboard()->setImage(seg);
      return;
    }
  // the live RX image is painted straight into displayedImage and never sets validImage/sourceImage
  if(!hasValidImage() && displayedImage.isNull()) return;
  QImage im;
  if((ttype!=RXIMG) && (ttype!=TXIMG) && !imageFileName.isEmpty())
    {
      im.load(imageFileName);   // thumbnails only hold a downscaled copy; use the full file
    }
  if(im.isNull()) im=sourceImage.isNull() ? displayedImage : sourceImage;
  if(im.isNull()) return;
  // the receiver writes bare RGB values into displayedImage, so the alpha channel is not meaningful
  // (save() flattens to RGB32 for the same reason); an alpha-carrying copy pastes as blank/transparent
  if(ttype==RXIMG) im=im.convertToFormat(QImage::Format_RGB32);
  QGuiApplication::clipboard()->setImage(im);
}

// a picture that has no file (pasted, or dragged out of a browser): the stock gallery is a directory listing, so it is stored there
QString imageViewer::saveToStock(const QImage &im)
{
  QDir dir(txStockImagesPath);
  QString base=QString("clipboard-%1").arg(QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss"));
  QString dst=dir.filePath(base+".png");
  for(int i=1;QFile::exists(dst);i++)
    {
      dst=dir.filePath(QString("%1-%2.png").arg(base).arg(i));
    }
  if(!im.save(dst,"PNG"))
    {
      addToLog(QString("Unable to save clipboard image to %1").arg(dst),LOGIMAG);
      return QString();
    }
  return dst;
}

void imageViewer::slotPaste()
{
  if((ttype!=TXIMG) && (ttype!=TXSTOCKTHUMB)) return;
  QImage im=clipboardImage();
  if(im.isNull()) return;
  const QString dst=saveToStock(im);
  if(dst.isEmpty()) return;
  if(ttype==TXIMG) txWidgetPtr->setImage(dst);
  galleryWidgetPtr->txStockImageChanged();
}

// --- pictures dragged onto the TX picture (#230) ------------------------------------------------------------------
// A file manager (Nautilus, Dolphin, Explorer, Finder) offers the files as local URLs; a browser or a viewer may offer the picture itself.
// Remote URLs are not fetched. A file is taken when its suffix is a picture type or when the picture reader recognizes its content
// (isPictureFile, droppedPictureFiles in supportfunctions).

void imageViewer::dragEnterEvent(QDragEnterEvent *e)
{
  if(ttype!=TXIMG) {e->ignore(); return;}
  const QMimeData *md=e->mimeData();
  // a drag of files that are no pictures is refused (no drop cursor); one with picture data and no URLs is taken
  const bool ok=md && (!droppedPictureFiles(md).isEmpty() || (!md->hasUrls() && md->hasImage()));
  if(!ok) {e->ignore(); return;}
  acceptDropAsCopy(e);
  dropCell=gridActive() ? segmentAt(e->position().toPoint()) : 0;
  update();
}

void imageViewer::dragMoveEvent(QDragMoveEvent *e)
{
  if(dropCell<0) {e->ignore(); return;}
  acceptDropAsCopy(e);
  const int cell=gridActive() ? segmentAt(e->position().toPoint()) : 0;
  if(cell!=dropCell)
    {
      dropCell=cell;
      update();
    }
}

void imageViewer::dragLeaveEvent(QDragLeaveEvent *e)
{
  dropCell=-1;
  update();
  QLabel::dragLeaveEvent(e);
}

void imageViewer::dropEvent(QDropEvent *e)
{
  const int cell=gridActive() ? segmentAt(e->position().toPoint()) : 0;
  dropCell=-1;
  update();
  if(ttype!=TXIMG) {e->ignore(); return;}
  const QMimeData *md=e->mimeData();
  QStringList files=droppedPictureFiles(md);
  if(files.isEmpty() && md && !md->hasUrls() && md->hasImage())
    {
      const QString dst=saveToStock(qvariant_cast<QImage>(md->imageData()));
      if(!dst.isEmpty())
        {
          files<<dst;
          galleryWidgetPtr->txStockImageChanged();
        }
    }
  if(files.isEmpty()) {e->ignore(); return;}
  acceptDropAsCopy(e);
  addToLog(QString("picture drop %1 file(s), cell %2: %3").arg(files.count()).arg(cell).arg(files.first()),LOGIMAG);
  emit picturesDropped(files,cell);
}

void imageViewer::keyPressEvent(QKeyEvent *e)
{
  // shortcuts mirror the popup: only act if the action is offered for this type
  if(e->matches(QKeySequence::Copy) && popup->actions().contains(copyAct))
    {
      slotCopy();
      return;
    }
  if(e->matches(QKeySequence::Delete) && popup->actions().contains(deleteAct))
    {
      if(ttype!=TXIMG || (gridActive() ? !segImages.value(activeSeg).isNull() : hasValidImage())) slotDelete();
      return;
    }
  if(e->matches(QKeySequence::Paste) && popup->actions().contains(pasteAct))
    {
      slotPaste();
      return;
    }
  QLabel::keyPressEvent(e);
}

void imageViewer::setSelected(bool sel)
{
  if(selected==sel) return;
  selected=sel;
  updateFrame();
  update();
}

// selected gallery thumbnail: accent tint, two-tone ring and a check badge, so it
// reads clearly even on an accent-coloured cell background
void imageViewer::setReceptionPreview(const QImage &img,const QString &caption)
{
  receptionPreview=img;
  receptionCaption=caption;
  receptionBusy=false;
  update();
}

void imageViewer::setReceptionPreviewBusy(bool busy)
{
  if(receptionPreview.isNull() || receptionBusy==busy) return;
  receptionBusy=busy;
  update();
}

void imageViewer::clearReceptionPreview()
{
  if(receptionPreview.isNull()) return;
  receptionPreview=QImage();
  receptionCaption.clear();
  receptionBusy=false;
  update();
}

void imageViewer::paintEvent(QPaintEvent *e)
{
  QLabel::paintEvent(e);
  if(ttype==TXIMG && !receptionPreview.isNull())
    {
      QRect r=pictureRect();
      if(r.isEmpty()) r=contentsRect();
      QPainter pp(this);
      pp.setRenderHint(QPainter::SmoothPixmapTransform);
      if(receptionBusy) pp.setOpacity(0.45);       // (it is being made again)
      pp.drawImage(r,receptionPreview);
      pp.setOpacity(1.0);
      if(!receptionCaption.isEmpty())
        {
          QFont f=font();
          f.setPointSizeF(qMax(7.0,f.pointSizeF()*0.9));
          pp.setFont(f);
          const QFontMetrics fm(f);
          const QRect bar(r.left(),r.bottom()-fm.height()-6,r.width(),fm.height()+6);
          pp.fillRect(bar,QColor(0,0,0,170));
          pp.setPen(Qt::white);
          const QString text=receptionBusy ? receptionCaption+"  ("+tr("updating")+"...)" : receptionCaption;
          pp.drawText(bar.adjusted(6,0,-6,0),Qt::AlignVCenter|Qt::AlignLeft,fm.elidedText(text,Qt::ElideRight,bar.width()-12));
        }
      return;
    }
  if(dropCell>=0 && ttype==TXIMG)
    {
      // a drag is over the picture: the cell (or the whole picture) that a drop fills
      QRect r=pictureRect();
      if(r.isEmpty()) r=contentsRect();   // no picture shown yet
      if(gridActive())
        {
          const int c=dropCell%gridCols;
          const int row=dropCell/gridCols;
          const QRect whole=r;
          r=QRect(whole.left()+c*whole.width()/gridCols,whole.top()+row*whole.height()/gridRows,whole.width()/gridCols,whole.height()/gridRows);
        }
      QPainter dp(this);
      QColor accent=palette().color(QPalette::Highlight);
      QColor tint=accent;
      tint.setAlpha(60);
      dp.fillRect(r,tint);
      dp.setPen(QPen(accent,3));
      dp.drawRect(r.adjusted(1,1,-2,-2));
      return;
    }
  if(!selected || !isGalleryThumb()) return;
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);
  QColor accent=palette().color(QPalette::Highlight);
  QColor tint=accent;
  tint.setAlpha(45);
  p.fillRect(rect(),tint);
  p.setBrush(Qt::NoBrush);
  p.setPen(QPen(accent,3));
  p.drawRoundedRect(QRectF(rect()).adjusted(1.5,1.5,-1.5,-1.5),3,3);
  p.setPen(QPen(Qt::white,1));
  p.drawRoundedRect(QRectF(rect()).adjusted(3.5,3.5,-3.5,-3.5),2,2);
  int d=qBound(12,qMin(width(),height())/5,22);
  QRectF badge(7,7,d,d);
  p.setPen(QPen(Qt::white,2));
  p.setBrush(accent);
  p.drawEllipse(badge);
  p.setPen(QPen(Qt::white,qMax(1.5,d/8.0),Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
  QPainterPath tick;
  tick.moveTo(badge.left()+d*0.27,badge.top()+d*0.53);
  tick.lineTo(badge.left()+d*0.44,badge.top()+d*0.69);
  tick.lineTo(badge.left()+d*0.74,badge.top()+d*0.34);
  p.setBrush(Qt::NoBrush);
  p.drawPath(tick);
}

// thin highlighted box while focused (a selected gallery thumbnail is drawn in paintEvent)
void imageViewer::updateFrame()
{
  QPalette p=palette();
  if(hasFocus() && !(selected && isGalleryThumb()))
    {
      p.setColor(QPalette::WindowText,p.color(QPalette::Highlight));
      setPalette(p);
      setFrameStyle(QFrame::Box | QFrame::Plain);
      setLineWidth(2);
    }
  else
    {
      p.setColor(QPalette::WindowText,QApplication::palette().color(QPalette::WindowText));
      setPalette(p);
      setFrameStyle(QFrame::Sunken | QFrame::Panel);
      setLineWidth(1);
    }
}

int imageViewer::firstEmptySegment() const
{
  if(!gridActive()) return -1;
  for(int i=0;i<gridCols*gridRows;i++) if(segImages.value(i).isNull()) return i;
  return 0;
}

bool imageViewer::loadSegment(const QString &file,int seg)
{
  QString fn=file;
  if(!gridActive()) return openImage(fn,true,true,false,true);
  selectSegment(seg);
  bool ok=openImage(fn,true,false,false,false);   // synchronous so the segment index stays valid
  displayImage();
  emit imageChanged();
  return ok;
}

// fills grid segments 0.. with the first files (extra files are ignored)
int imageViewer::loadSegments(const QStringList &files)
{
  if(ttype!=TXIMG) return 0;
  if(!gridActive())
    {
      if(files.isEmpty()) return 0;
      QString fn=files.first();
      return openImage(fn,true,true,false,true) ? 1 : 0;
    }
  int n=0;
  int count=qMin(files.count(),gridCols*gridRows);
  for(int i=0;i<count;i++)
    {
      selectSegment(i);
      QString fn=files.at(i);
      if(openImage(fn,true,false,false,false)) n++;   // synchronous so the segment index stays valid
    }
  selectSegment(0);
  displayImage();
  emit imageChanged();
  return n;
}

void imageViewer::focusInEvent(QFocusEvent *e)
{
  QLabel::focusInEvent(e);
  updateFrame();
}

void imageViewer::focusOutEvent(QFocusEvent *e)
{
  QLabel::focusOutEvent(e);
  updateFrame();
}
