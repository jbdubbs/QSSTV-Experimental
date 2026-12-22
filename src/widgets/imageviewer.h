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
#ifndef IMAGEVIEWER_H
#define IMAGEVIEWER_H

#define DRMGRIDWIDTH  640   // canvas of a DRM grid (PD120 size)
#define DRMGRIDHEIGHT 496
#include <QLabel>
#include <QThread>
#include <atomic>
#include <memory>
#include "drmquality.h"
#include <QSettings>
#include <QEvent>
#include <QMovie>
#include <QTimer>

class QMenu;
class QAction;
class jp2IO;

class imageViewer : public QLabel
{
  Q_OBJECT
  /*! thumbnail type */
public:
  enum thumbType
  {
    RXIMG, /*!< just for receiver */
    TXIMG, /*!< just for transmitter */
    RXSSTVTHUMB, /*!< thumbnail for receiver. */
    RXDRMTHUMB, /*!< thumbnail for receiver. */
    TXSSTVTHUMB,/*!< thumbnail for transmitter. */
    TXDRMTHUMB,/*!< thumbnail for transmitter. */
    TXSTOCKTHUMB,/*!< thumbnail for transmitter. */
    TEMPLATETHUMB, /*!< thumbnail for template. */
    PREVIEW, /*!< preview tx. */
    EXTVIEW /*!< extViewer. */
  };
  imageViewer(QWidget *parent=0);
  ~imageViewer();


  void init(thumbType tp);
  Qt::TransformationMode scaleMode() const;
  bool openImage(QString &filename, QString start, bool ask, bool showMessage, bool temitSignal, bool fromCache, bool background);
  bool openImage(QString &filename, bool showMessage, bool emitSignal, bool fromCache,bool background);
  bool openImage(QImage im);
  bool openImage(QByteArray *ba);
  void setParam(QString templateFn,bool usesTemplate,int width=0,int height=0);
  void clear();
  bool reload();


  //  void scale( int w, int h);
  QImage * getImagePtr() {return &sourceImage;}
  bool hasValidImage();
  void setValidImage(bool v)
  {
    validImage=v;
  }

  int diplayedImageBytecount();

  void createImage(QSize sz, QColor fill, bool scale);
  QRgb *getScanLineAddress(int line);
  /** the confidence map of a received picture (issue #218): one byte per pixel, 0 = nothing received there, 255 = clean; made by createImage(),
      written row by row by the mode (modeBase::rxRow). Null for any other picture. */
  uchar *confidenceRow(int line) {return (line>=0 && line<confidence.height())?confidence.scanLine(line):nullptr;}
  const QImage &confidenceMap() const {return confidence;}
  //  void copy(imageViewer *src);
  void setType(thumbType t);
  QString getFilename() {return imageFileName;}
  void setFilename(const QString &fn) {imageFileName=fn;}   // link an in-memory image to the file it was saved to
  QString getCompressedFilename() {return compressedFilename;}
  void enablePopup(bool en) {popupEnabled=en;}
  void displayImage();
  QPoint mapToImage(const QPoint &pos);
  void zoom(QPoint centre, int dlevel);
  void save(QString fileName, QString fmt, bool convertRGB, bool source);
  bool copyToBuffer(QByteArray *ba);
  enum drmEncodingType {ENCJPEG2000,ENCAVIF};
  void setEncoding(int enc) {drmEncoding=enc;}   // DRM picture codec; the caller re-applies the size afterwards
  int encoding() const {return drmEncoding;}
  //  int calcSize(int &sizeRatio);
  uint setSize(int tcommpressSize,bool usesCompression);   // byte target: the repeater and --encode (JPEG2000 ratio from it, AVIF quality searched)
  // The DRM Quality slider and the resolution box (#219): step 1..20 (utils/drmquality) and the divisor of the picture size (0 = Auto).
  // The size follows from them. The newest of setSize() and setQuality() decides how the picture is compressed.
  uint setQuality(int step,int scaleDivisor,bool usesCompression);
  bool qualityModeOn() const {return qualityMode;}
  bool resolutionFixed() const {return gridActive() || templateInUse();}   // a template or a grid sets the picture size: the resolution box has no say
  void setAsyncEncode(bool on) {asyncEncode=on;}   // setSize() runs the DRM encode (AVIF or JPEG2000) in a worker thread; compressionReady() follows
  bool encodePending() const {return encodeJob!=nullptr;}
  enum fitModeType {FITSTRETCH,FITCROP,FITFIT,FITFREE};
  void setFitMode(int mode);   // framing of the active image / grid cell: Stretch, Crop, Fit or Free (zoom/pan)
  void setDefaultFit(int mode);   // the framing of every grid cell, before any picture is loaded (the saved setting)
  int fitMode() const {return segFit.value(curSlot());}
  // touch framing (the Android Transmit screen): the same zoom/pan as the wheel and the drag, set from outside
  bool drmSingleImage() const {return drmSingle();}   // a single DRM picture: Free is its only framing
  int activeFit() const {return fitOf(curSlot());}   // the framing in force (Free for a single DRM picture)
  bool freeFraming() const;   // Free framing with a picture loaded: zoom/pan have an effect
  bool framingMoved() const {return isFramed(curSlot());}   // zoom/pan differ from the whole picture, centered
  void resetFreeFraming() {slotResetFraming();}   // the whole picture, centered
  // The zoom and pan of the active image: openImage() resets them, so a caller that puts another picture in for a moment (a calibration, the test
  // picture) keeps them here and sets them again after it has put the user's picture back.
  void framingState(double &zoom,QPointF &pan) const {zoom=segZoom.value(curSlot(),1.0); pan=segPan.value(curSlot());}
  void setFramingState(double zoom,const QPointF &pan) {const int s=curSlot(); if(s>=0 && s<segZoom.size() && s<segPan.size()) {segZoom[s]=zoom; segPan[s]=pan;}}
  // A gesture of two fingers or one: zoom by scale about focus (a point of the frame, 0..1 of its width and height), then move by shift (the same
  // units), both from the framing at the start of the gesture. Every step is drawn from the whole picture (not from the frame as it was), the
  // picture of an analog mode with its template at once, a digital one through freePreview() while it is encoded once at the end.
  void beginFreeGesture();
  bool setFreeGesture(double scale,const QPointF &focus,const QPointF &shift);   // false when nothing changed
  void endFreeGesture();   // the picture with the final framing, in full size (a digital one is encoded again)
  QImage freePreview(int maxSide);   // a single digital picture as the framing now is: from a smaller copy, the template over it, not encoded
  bool adjustFree(double scale,const QPointF &focus,const QPointF &shift);   // the three in one step
  static QString saveToStock(const QImage &im);   // a picture without a file (pasted, dropped): written to the TX stock folder, returns its path (empty: not saved)
  int getFileSize(){return fileSize;}
  QString toCall;
  QString toOperator;
  QString rsv;
  QString comment1;
  QString comment2;
  QString comment3;
  QString latitude;       // signed decimal degrees as shown on the TX tab (%a), empty when not set
  /*!
    The position the picture that is sent was drawn with, the one of the last applyTemplate() (the transmitters send what that made):
    false when it had none or it is not a position. The Mic-E burst after the picture reports it, so that both say the same place
    however long the picture takes to prepare and however the boxes follow the GPS in the meantime.
  */
  bool renderedPosition(double &lat,double &lon) const;
  QString longitude;      // %b
  QString place;          // city and state as shown on the TX tab (%g)
  bool stretch;
  void getOrgSize(int &w,int &h) {w=orgWidth; h=orgHeight;}
  QImage *getDisplayedImage();
private:
  QString renderedLatitude,renderedLongitude;   //!< latitude and longitude as applyTemplate() last rendered them
  QImage confidence;
public:


  int applyTemplate();
  /** TXIMG only: a picture shown over the one that is to be sent (JB31: how it would be received), with a line of text at the bottom. It is only painted:
   *  the picture that is sent is not touched. */
  void setReceptionPreview(const QImage &img,const QString &caption);
  void clearReceptionPreview();
  void setReceptionPreviewBusy(bool busy);   //!< what is shown is out of date: it is made again (shown dimmed, with a note)
  bool hasReceptionPreview() const {return !receptionPreview.isNull();}
  QString receptionPreviewCaption() const {return receptionCaption;}
  const QImage &receptionPreviewImage() const {return receptionPreview;}
  bool receptionPreviewBusy() const {return receptionBusy;}
  bool setLiveFrame(const QImage &frame);   // TXIMG only: show a camera picture with the template over it, without encoding or loading it
  void setGrid(int cols,int rows);   // TXIMG only: stitch cols x rows separately loaded segments
  int loadSegments(const QStringList &files);   // TXIMG grid: fill segments 0.. with the first files, returns how many were loaded
  void setSelected(bool sel);   // gallery thumbnails: multi-selection highlight
  bool isSelected() const {return selected;}
  int firstEmptySegment() const;   // TXIMG grid: first empty segment, else 0 (-1 if no grid)
  bool loadSegment(const QString &fn,int seg);   // TXIMG grid: load fn into one segment
  int gridColumns() const {return gridCols;}
  int gridRowCount() const {return gridRows;}


protected:
  void resizeEvent(QResizeEvent *);
  void keyPressEvent(QKeyEvent *e);
  void wheelEvent(QWheelEvent *e);
  void mouseMoveEvent(QMouseEvent *e);
  void mouseReleaseEvent(QMouseEvent *e);
  void focusInEvent(QFocusEvent *e);
  void focusOutEvent(QFocusEvent *e);
  void paintEvent(QPaintEvent *e);
  // pictures dragged from a file manager or the desktop onto the TX picture (#230)
  void dragEnterEvent(QDragEnterEvent *e);
  void dragMoveEvent(QDragMoveEvent *e);
  void dragLeaveEvent(QDragLeaveEvent *e);
  void dropEvent(QDropEvent *e);

public slots:
  void slotToTX();
  void slotToTXSegment(QAction *a);
  void slotEdit();

private slots:
  void slotDelete();
  void slotClear();
  void slotLoad();
  void slotNew();
  void slotUploadFTP();
  void slotProperties();
  void slotCopy();
  void slotDenoise();
  void slotPaste();
  void slotResetFraming();

  void slotView();
  void slotBGColorChanged();
  void slotZoomIn();
  void slotZoomOut();
  void slotLeftClick();
  void slotFramingApply();
  void slotJp2ImageDone(bool success, bool fromCache);


signals:
  void thumbClicked(imageViewer *iv,Qt::KeyboardModifiers mods);   // gallery thumbnails: selection click
  void deleteSelected();   // Delete on a selected thumbnail: matrix deletes the whole selection
  void toTxSelected(int seg);     // To TX on a selected thumbnail: matrix sends the whole selection
  void layoutChanged();
  void imageChanged();
  void liveFrameShown();   // a live camera picture (setLiveFrame) is on show: nothing else changed, and nothing may re-encode it
  void compressionReady();   // a background encode finished and displayedImage / the compressed data are current
  void fitModeChanged(int mode);   // the selected grid cell changed to one with another framing mode
  void picturesDropped(const QStringList &files,int segment);   // TXIMG: picture files dropped on it; segment is the grid cell under the pointer (0 without a grid)

private:
  QImage displayedImage;
  QImage sourceImage;
  QImage compressedImage;
  QByteArray compressedImageData;


  void mousePressEvent( QMouseEvent *e );
  bool validImage;
  QString imageFileName;
  QString compressedFilename;
  QString imageFilePath;
  thumbType ttype;
  bool popupEnabled;
  bool selected;
  bool dragging;      // EXTVIEW: left-drag panning while zoomed
  bool dragMoved;
  QRect dragView;     // view when the drag started
  QPoint dragImagePt; // image point under the cursor when the drag started
  void updateFrame();
  void editInExternalEditor();                    // TX picture / stock picture: edit a copy in the user's picture editor
  void loadEditedCopy(const QString &copy);      // the editor saved the copy: use it as the TX picture
  bool isGalleryThumb() const {return ttype==RXSSTVTHUMB||ttype==RXDRMTHUMB||ttype==TXSSTVTHUMB||ttype==TXDRMTHUMB||ttype==TXSTOCKTHUMB||ttype==TEMPLATETHUMB;}

  QMenu *popup;
  void toTx(int seg);
  QAction *newAct;
  QAction *loadAct;
  QAction *toTXAct;
  QMenu *toTXMenu;
  QAction *editAct;
  QAction *uploadAct;
  QAction *deleteAct;
  QAction *clearAct;
  QAction *viewAct;
  QAction *propertiesAct;
  QAction *zoomInAct;
  QAction *zoomOutAct;
  QAction *resetFramingAct;
  QAction *copyAct;
  QAction *denoiseAct;
  QAction *pasteAct;
  QImage clipboardImage();
  void clearTxImage();

  int gridCols;
  int gridRows;
  int activeSeg;
  QVector<QImage> segImages;
  QVector<QString> segFiles;
  QVector<int> segFit;          // per slot framing mode (fitModeType)
  QVector<double> segZoom;      // Free mode: 1.0 = whole image fitted in the cell
  QVector<QPointF> segPan;      // Free mode: image centre offset from the cell centre, in cell sizes
  int curSlot() const {return gridActive() ? activeSeg : 0;}
  Qt::AspectRatioMode slotAspect(int slot) const;
  void resetFraming(int slot);
  const QImage &slotImage(int slot) const;
  QRect cellRect(int slot,const QSize &frame) const;
  QPointF clampPan(int slot,const QSize &cell,const QPointF &pan,double zoom=-1) const;   // zoom -1: the one of the slot
  void framingFrom(int slot,double zoom0,const QPointF &pan0,double scale,const QPointF &focus,const QPointF &shift,double &zoom,QPointF &pan) const;
  double gestureZoom;           // the framing at the start of a touch gesture
  QPointF gesturePan;
  QImage gestureSource;         // the picture smaller (a large photo is drawn many times during a gesture); null: the picture itself
  void drawCell(QPainter &painter,const QImage &img,const QRect &cell,int slot);
  QImage frameSingle(int tw,int th);
  bool templateInUse() const;
  QImage renderTemplated(int tWidth,int tHeight);
  bool freeSlotAt(const QPoint &pos,int &slot);
  bool drmSingle() const;
  int fitOf(int slot) const;
  bool isFramed(int slot) const;
  void framingChanged(int slot);
  void previewFraming(int slot);
  int dragSlot;
  QPoint dragStartPt;
  QPointF dragStartPan;
  bool gridActive() const {return (ttype==TXIMG) && (gridCols*gridRows>1);}
  int segmentAt(const QPoint &pos);
  QRect pictureRect();   // where the picture is inside the widget (the same rectangle mapToImage() works from)
  int dropCell=-1;   // TXIMG: while a drag is over it, the grid cell (0 without a grid) that a drop fills, else -1
  void selectSegment(int seg);
  void captureSegment(const QImage &im,const QString &fn);
  QImage composeGrid(int w=0,int h=0);
  QPixmap withGridOverlay(const QPixmap &pm);

  //  double psizeRatio;
  int compressSize=5000;   // target size of compressed image (the byte target; in quality mode worked out from the step and the pixels of each render)
  bool qualityMode=false;   // compress by quality step and resolution (setQuality()) instead of a byte target
  int qualityStep=DRMQUALITYDEFAULT;
  int scaleDiv=0;   // 0 = Auto
  uint renderForCompression(bool usesCompression);   // setSize() and setQuality(): render (and for DRM compress) with the settings now held
  bool avifWanted() const;   // AVIF is the codec asked for and this build can write it
  int drmEncoding=ENCJPEG2000;
  QString compressedExt="jp2";   // extension of compressedImageData's codec
  QByteArray encodeCompressed(const QImage &rgb,QImage &decoded,int &size,int ratio);
  int finishCompression(bool framedSingle,int compRatio,int fileSize);
  struct EncodeJob
  {
    QImage rgb;
    int target=0,hint=0,compRatio=0;
    bool framedSingle=false;
    std::atomic_bool cancel{false};
    QThread *thread=nullptr;
    QByteArray data;   // result, written by the worker before QThread::finished
    QImage decoded;
    int quality=0;
    int size=0;                 // size of data
    bool wantAvif=false;        // the codec asked for; the worker falls back to JPEG2000 when AVIF fails
    bool avifUsed=false;        // data is AVIF (else JPEG2000)
    bool avifFailed=false;      // AVIF was asked for but the worker had to use JPEG2000
  };
  std::shared_ptr<EncodeJob> encodeJob;   // the newest background encode, null when none is outstanding
  //! noise reduction of the saved picture (#218): a worker reads the file, cleans it and writes <name>_clean.<ext>; the viewer is not needed when it ends
  struct DenoiseJob
  {
    QString in,out,error;
    QThread *thread=nullptr;
  };
  bool canDenoise() const;
  bool canDenoiseView() const;   //!< the viewer window may offer its Denoise check box for this picture
  quint64 imageGeneration=0;     //!< counts the pictures started here (clear()): a result for an older picture is not shown
public:
  static void startDenoise(const QString &file);   //!< clean the saved picture <file> in a worker thread, result <name>_clean.<ext>
  //! "Denoise (image chain)" of the Receive tab: the picture that has just been received is cleaned in a worker thread; the result is saved next to rawFile
  //! (when there is a file) and shown here in place of the picture, unless a new picture has been started by then
  void denoiseReceived(const QString &rawFile);
  //! the steps of the chain changed (the image boxes under Quality Enhance (exp)): a picture shown denoised here is denoised again from the
  //! picture as received, shown, and its <name>_clean copy saved again; nothing when the picture shown is not a denoised one
  void redenoise();
private:
  void startReceivedDenoise();
  QImage denoiseSource,denoiseConf;   //!< the received picture that was denoised and its confidence map (for redenoise)
  QString denoiseRawFile;             //!< its saved file (empty when it was not saved)
  bool showingDenoised=false;         //!< the picture shown is the denoised denoiseSource
  int denoiseRunning=0;               //!< jobs of denoiseReceived/redenoise still working
  bool denoiseAgain=false;            //!< the steps changed while a job was working: run once more when it ends
  quint64 denoiseRequest=0;           //!< only the newest job is shown
private:
  bool asyncEncode=false;
  int lastAvifQuality=0;   // warm start for the next quality search
  void startAsyncEncode(const QImage &rgb,int compRatio,bool framedSingle);
  void cancelPendingEncode();
  void finishPendingEncode();
  void slotEncodeDone();
  int fileSize;
  QString format;
  QMovie qm;
  bool activeMovie;
  bool useCompression;
  QString templateFileName;
  bool useTemplate;
  int targetWidth;
  int targetHeight;
  int orgWidth;
  int orgHeight;
  QRect view;
  QPoint clickPos;
  QTimer clickTimer;
  QTimer framingTimer;
  QImage receptionPreview;          // see setReceptionPreview()
  QString receptionCaption;
  bool receptionBusy=false;
  QImage previewBase;               // last rendered frame shrunk to the window (live DRM zoom/pan preview)
  QVector<double> renderedZoom;     // framing of the last render, per slot
  QVector<QPointF> renderedPan;
  QThread *threadIm;
  jp2IO *jp2Ptr;
  bool cacheHit;
  QString tempFilename;
  QImage tempImage;
  bool emitSignal;
  QString cacheFileName;
  QString cachePath;
  bool  processImageDisplay(bool success, bool showMessage, bool fromCache);



};

#endif
