/**************************************************************************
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

#include "supportfunctions.h"
#include "maclook.h"
#include "appglobal.h"
#include "avifenc.h"
#include "jp2io.h"
#include "pictureposition.h"
#include <QDateTime>
#include <QDebug>
#include <QImageReader>
#include <QImageWriter>
#include <QFile>
#include <QFileInfo>
#include <QMimeData>
#include <QDropEvent>
#include <QUrl>
#include <QSet>
#include <QToolButton>
#include <QApplication>
#include <QMessageBox>
#include <QMainWindow>
#include <QPointer>
#include <QHash>
#include <stdarg.h>
#include "dirdialog.h"
#include "uimode.h"
#include "qmlui.h"


QString lastPath("");

/*!
  A warning that stays on the screen until it is closed, and that nothing waits for: the transmission, the receiver and the
  beacon go on behind it. (An exec() box would hold up the caller, and a beacon timer firing inside its event loop would start
  the next picture under it.) The same message is shown once: a second one raises the box that is open. Call from the GUI thread.
*/
void showProblem(const QString &title,const QString &text)
{
  if(uiMode::qml())
    {
      qmlUi::problem(title,text);   // the Qt Quick interface says it in a dialog of its own
      return;
    }
  static QHash<QString,QPointer<QMessageBox> > shown;
  QPointer<QMessageBox> &box=shown[title+QLatin1Char('\n')+text];
  if(box)
    {
      box->raise();
      return;
    }
  QWidget *parent=nullptr;
  const QList<QWidget *> tops=QApplication::topLevelWidgets();
  for(QWidget *w:tops)
    {
      if(qobject_cast<QMainWindow *>(w))
        {
          parent=w;
          break;
        }
    }
  box=new QMessageBox(QMessageBox::Warning,title,text,QMessageBox::Ok,parent);
  box->setAttribute(Qt::WA_DeleteOnClose);
  box->setWindowModality(Qt::NonModal);
  box->show();
}

bool getValue(int &val, QLineEdit* input)
{
	bool ok;
	QString s;
	s=input->text();
	val=s.toInt(&ok,0); // allow ayutomatic conversion from hex to decimal in the classic C++ way : 0x is hex other are decimal
	return ok;
}

bool getValue(double &val, QLineEdit* input)
{
	bool ok;
	QString s;
	s=input->text();
	val=s.toDouble(&ok);
	return ok;
}

bool getValue(int &val, QString input)
{
	bool ok;
	val=input.toInt(&ok);
	return ok;
}
bool getValue(double &val, QString input)
{
	bool ok;
	val=input.toDouble(&ok);
	return ok;
}

void getValue(bool &val, QCheckBox *input)
{
	val=input->isChecked();
}

void getValue(int &val, QSpinBox *input)
{
	val=input->value();
}

void getValue(uint &val, QSpinBox *input)
{
  val=input->value();
}

void getValue(double &val, QDoubleSpinBox *input)
{
  val=input->value();
}

void getValue(QString &s, QLineEdit *input)
{
	s=input->text();
}

void getValue(QString &s, QPlainTextEdit *input)
{
  s=input->toPlainText();
}



void getValue(int &s, QComboBox *input)
{
	s=input->currentText().toInt();
}

void getIndex(int &s, QComboBox *input)
{
  s=input->currentIndex();
}

void getValue(QString &s, QComboBox *input)
{
	s=input->currentText();
}

void getValue(bool &val, QPushButton *input)
{
  val=input->isChecked();
}


void getValue(int &s, QButtonGroup *input)
{
	s=input->checkedId();
}

void getValue(bool &s, QRadioButton *input)
{
	s=input->isChecked();
}

void getValue(int &val, QSlider *input)
{
  val=input->value();
}

void getValue(uint &val, QSlider *input)
{
  val=input->value();
}

void setValue(int val, QLineEdit* output)
{
	output->setText(QString::number(val));
}
 
void setValue(double val, QLineEdit* output)
{
	output->setText(QString::number(val));
}
/**
	\brief sets double number in a QlineEdit
	\param val  the value to set
	\param output pointer to QLineEdit
	\param prec the required precision
*/
 
void setValue(double val, QLineEdit* output,int prec)
{
	output->setText(QString::number(val,'g',prec));
}

void setValue(bool val, QCheckBox *input)
{
	input->setChecked(val);
}

void setValue(int val, QSpinBox *input)
{
	input->setValue(val);
}

void setValue(uint val, QSpinBox *input)
{
  input->setValue(val);
}

void setValue(double val, QDoubleSpinBox *input)
{
  input->setValue(val);
}

void setValue(QString s, QLineEdit *input)
{
	input->setText(s);
}

void setValue(QString s, QPlainTextEdit *input)
{
  input->setPlainText(s);
}

void setValue(int s, QComboBox *input)
{
	int i;
	for(i=0;i<input->count();i++)
		{
			if(input->itemText(i).toInt()==s)
				{
					input->setCurrentIndex(i);
					return;
				}
		}
	input->setCurrentIndex(0);
}

void setIndex(int s, QComboBox *input)
{
  input->setCurrentIndex(s);
}

void setValue(QString s, QComboBox *input)
{
	int i;
	for(i=0;i<input->count();i++)
		{
			if(input->itemText(i)==s)
				{
					input->setCurrentIndex(i);
					return;
				}
		}
	input->setCurrentIndex(0);
}

void setValue(bool s, QPushButton *input)
{
  input->setChecked(s);
}

void setValue(int s, QButtonGroup *input)
{
	input->button(s)->setChecked(true);
}

void setValue(bool s, QRadioButton *input)
{
	input->setChecked(s);
}

void setValue(int val, QSlider *input)
{
  input->setValue(val);
}


bool browseGetFile(QLineEdit *le,QString deflt, const QString &filter)
{
    dirDialog d((QWidget *)le,"Browse");
    QString s=d.openFileName(deflt,filter);
  if (s.isNull()) return false;
	if (s.isEmpty()) return false;
	le->setText(s);
	return true;
}

bool browseDir(QLineEdit *le,QString deflt)
{
    dirDialog d((QWidget *)le,"Browse");
    QString s=d.openDirName(deflt);
  if (s.isNull()) return false;
	if (s.isEmpty()) return false;
	le->setText(s);
	return true;
}




bool trash(QString filename,bool forceDelete)
{
  // QFile::moveToTrash() (Qt 5.15+) replaces the freedesktop-trash-spec code this used to
  // hand-roll (~/.local/share/Trash, XDG_DATA_HOME): that only ever worked on Linux, while
  // this is portable and uses the real Recycle Bin on Windows and Trash on macOS too.
  // the receiver's confidence map of a received picture (<dir>/.confidence/<name>.png, noiseReduce::confidenceName, issue #218) goes with it:
  // it only describes that picture, so it is deleted, not trashed
  const QFileInfo fi(filename);
  const QString map=fi.path()+"/.confidence/"+fi.completeBaseName()+".png";
  // the position that came with it (<file>.json, the Mic-E burst of #84) as well
  if(QFile::moveToTrash(filename)) {QFile::remove(map); picturePosition::remove(filename); return true;}
  errorOut() << QString("Could not move %1 to the trash").arg(filename);
  if(forceDelete && QFile::remove(filename)) {QFile::remove(map); picturePosition::remove(filename);}
  return false;
}


timingAnalyser::timingAnalyser()
{

}

timingAnalyser::~timingAnalyser()
{
}
void timingAnalyser::start()
{
  tm.start();
}

unsigned long timingAnalyser::result()
{
  return tm.elapsed();
}







/*!
   \brief filter for dialogs that pick a picture to view or transmit: images plus the
   templates and JPEG 2000 files that imageViewer loads through its own paths
*/
QString pictureNameFilter()
{
  return imageNameFilter("*.templ *.qtempl *.jp2 *.j2k");
}

bool isPictureFile(const QString &path)
{
  const QFileInfo fi(path);
  if(!fi.isFile()) return false;
  static const QStringList suffixes=[]
    {
      QStringList l=commonImageFormats();
      l<<"jp2"<<"j2k";
      foreach(QByteArray fmt,QImageReader::supportedImageFormats()) l<<QString::fromLatin1(fmt).toLower();
      return l;
    }();
  if(suffixes.contains(fi.suffix().toLower())) return true;
  return !QImageReader::imageFormat(path).isEmpty();
}

bool pictureReadable(const QString &path)
{
  if(QImageReader(path).canRead()) return true;
  jp2IO jp2;
  if(jp2.check(path)) return true;
  QFile f(path);
  if(!f.open(QIODevice::ReadOnly)) return false;
  return avifSniff(f.read(16));
}

QStringList droppedTemplateFiles(const QMimeData *md)
{
  QStringList files;
  if(!md || !md->hasUrls()) return files;
  foreach(QUrl u,md->urls())
    {
      if(!u.isLocalFile()) continue;
      const QFileInfo fi(u.toLocalFile());
      const QString suffix=fi.suffix().toLower();
      if(fi.isFile() && (suffix=="qtempl" || suffix=="templ" || suffix=="mtm")) files<<fi.filePath();
    }
  return files;
}

void acceptDropAsCopy(QDropEvent *e)
{
  if(e->possibleActions()&Qt::CopyAction)
    {
      e->setDropAction(Qt::CopyAction);
      e->accept();
    }
  else e->acceptProposedAction();
}

QStringList droppedPictureFiles(const QMimeData *md)
{
  QStringList files;
  if(!md || !md->hasUrls()) return files;
  foreach(QUrl u,md->urls())
    {
      if(u.isLocalFile() && isPictureFile(u.toLocalFile())) files<<u.toLocalFile();
    }
  return files;
}

/*!
   \brief QFileDialog filter for images, built from the formats the installed Qt plugins can read
   \param extra additional patterns for the first group (e.g. "*.templ")

   Entries: common formats (only those actually readable here), every readable format, all files.
*/
QStringList commonImageFormats()
{
  return QStringList()<<"png"<<"jpg"<<"jpeg"<<"gif"<<"bmp"<<"webp"<<"avif"<<"heic"<<"heif";
}

QStringList writableImageFormats()
{
  QStringList l;
  foreach(QByteArray fmt,QImageWriter::supportedImageFormats()) l<<QString::fromLatin1(fmt).toLower();
  // libavif is linked for DRM anyway; the Qt AVIF plugin (KDE kimageformats) is missing on Android and in some source builds
  if(avifWriteSupported() && !l.contains("avif")) l<<"avif";
  return l;
}

bool saveImageFile(const QImage &im, const QString &fileName, const QString &fmt)
{
  if(fmt.compare("avif",Qt::CaseInsensitive)==0 && avifWriteSupported()) return avifWriteFile(im,fileName);
  return im.save(fileName,fmt.toUpper().toLatin1().data());
}

/*!
  Windows 10 draws raised tool buttons with the grey (225) button face, which looks dark against the white tab page.
  Its style takes that colour from the visual theme, not QPalette::Button, so force a lighter face with a
  stylesheet (state colours mimic the native Windows 10 buttons). Other platforms keep their native look.
*/
QString toolButtonSheet()
{
  return
    "QToolButton{background-color:white;border:1px solid #adadad;border-radius:2px;}"
    "QToolButton:hover{background-color:#e5f1fb;border-color:#0078d7;}"
    "QToolButton:pressed{background-color:#cce4f7;border-color:#005499;}"
    "QToolButton:disabled{background-color:#f4f4f4;border-color:#d0d0d0;}";
}

void styleToolButtons(QWidget *parent)
{
#ifdef Q_OS_WIN
  const QString css=toolButtonSheet();
  foreach(QToolButton *b,parent->findChildren<QToolButton *>()) b->setStyleSheet(css);
#else
  macLook::toolButtons(parent);
#endif
}

void startStopButtonLook(QToolButton *b,bool running,const QString &startTip,const QString &stopTip)
{
  // called every 250 ms by the Receive tab: nothing is changed when the button already has the look
  const QVariant now=b->property("startStopRunning");
  if(now.isValid() && now.toBool()==running) return;
  b->setProperty("startStopRunning",running);
  b->setIcon(running ? macLook::toolIcon(":/icons/tb_stop.png",QColor(255,59,48)) : macLook::toolIcon(":/icons/tb_start.png",QColor(40,180,70)));
  b->setToolTip(running ? stopTip : startTip);
  b->setStatusTip(running ? stopTip : startTip);
}

bool loadImageAutoRotate(QImage &im, const QString &fileName)
{
  QImageReader r(fileName);
  r.setAutoTransform(true);
  im=r.read();
  if(im.isNull() && avifWriteSupported())
    {
      // no AVIF plugin (Android): libavif reads it. A rotation tag in the file is not applied on this path.
      QFile f(fileName);
      if(f.open(QIODevice::ReadOnly))
        {
          const QByteArray data=f.readAll();
          if(avifSniff(data)) im=avifDecode(data);
        }
    }
  if(im.isNull())
    {
      // no JPEG2000 plugin (Android has none, only OpenJPEG): a picture received over DRM is a .jp2 file (#197)
      jp2IO jp2;
      if(jp2.check(fileName)) im=jp2.decode(fileName);
    }
  return !im.isNull();
}

bool loadImageAutoRotate(QImage &im, QIODevice *device)
{
  QImageReader r(device);
  r.setAutoTransform(true);
  im=r.read();
  return !im.isNull();
}

QString imageNameFilter(const QString &extra)
{
  const QStringList common=commonImageFormats();
  QSet<QString> readable;
  QStringList all;
  QStringList readers;
  foreach(QByteArray fmt,QImageReader::supportedImageFormats()) readers<<QString::fromLatin1(fmt).toLower();
  if(avifWriteSupported()) readers<<"avif";   // libavif opens it without the Qt plugin
  foreach(QString f,readers)
    {
      if(readable.contains(f)) continue;
      readable.insert(f);
      all.append("*."+f);
    }
  QStringList common_;
  foreach(QString c,common)
    {
      if(readable.contains(c)) common_.append("*."+c);
    }
  if(!extra.isEmpty()) common_.append(extra);
  QStringList groups;
  groups.append("Images ("+common_.join(' ')+")");
  groups.append("All supported image formats ("+all.join(' ')+(extra.isEmpty()?"":" "+extra)+")");
  groups.append("All files (*)");
  return groups.join(";;");
}

#ifdef Q_OS_WIN
#include <windows.h>     // last: its macros stay out of the rest of the file
bool runningElevated()
{
  HANDLE token=nullptr;
  if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token)) return false;
  TOKEN_ELEVATION te;
  DWORD size=sizeof(te);
  const bool ok=GetTokenInformation(token,TokenElevation,&te,sizeof(te),&size) && te.TokenIsElevated;
  CloseHandle(token);
  return ok;
}
#else
bool runningElevated() {return false;}
#endif
