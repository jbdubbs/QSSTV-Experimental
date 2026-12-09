#ifndef SUPPORTFUNCTIONS_H
#define SUPPORTFUNCTIONS_H

#include <QString>
#include <QImage>
#include <QIODevice>
#include <QLineEdit>
#include <QCheckBox>
#include <QComboBox>
#include <QButtonGroup>
#include <QSpinBox>
#include <QFileDialog>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QPlainTextEdit>
#include <QElapsedTimer>

class QToolButton;
class QMimeData;
class QDropEvent;


/** \file */

#define OK true



/** get int value from a QLinedit */ 
bool getValue(int &val, QLineEdit *input);
/** get double value from a QLinedit */ 
bool getValue(double &val, QLineEdit *input);
/** get int value from a QString */ 
bool getValue(int &val, QString input);
bool getValue(double &val, QString input);
void getValue(bool &val, QCheckBox *input);
void getValue(int &val, QSpinBox *input);
void getValue(uint &val, QSpinBox *input);
void getValue(double &val, QDoubleSpinBox *input);
void getValue(QString &s, QLineEdit *input);
void getValue(QString &s, QPlainTextEdit *input);

void getValue(int &s, QComboBox *input);
void getIndex(int &s, QComboBox *input);
void getValue(QString &s, QComboBox *input);
void getValue(bool &val, QPushButton *input);

void getValue(int &s, QButtonGroup *input);

void getValue(bool &val, QRadioButton *input);
void getValue(int &val, QSlider *input);
void getValue(uint &val, QSlider *input);

void setValue(int val, QLineEdit* output);
void setValue(double val, QLineEdit* output);
void setValue(double val, QLineEdit* output,int prec);
void setValue(bool val, QCheckBox *input);
void setValue(int val, QSpinBox *input);
void setValue(uint val, QSpinBox *input);
void setValue(double val, QDoubleSpinBox *input);
void setValue(QString s, QLineEdit *input);
void setValue(QString s, QPlainTextEdit *input);
void setValue(int s, QComboBox *input);
void setIndex(int s, QComboBox *input);
void setValue(QString s, QComboBox *input);
void setValue(bool val, QPushButton *input);
void setValue(int s, QButtonGroup *input);
void setValue(bool val, QRadioButton *input);
void setValue(int val, QSlider *input);



bool browseGetFile(QLineEdit *le,QString deflt,const QString &filter="*");
bool browseDir(QLineEdit *le, QString deflt);
QStringList commonImageFormats();
/** formats a picture can be saved in: what the Qt image plugins write, plus AVIF whenever libavif is built in (Android has no AVIF plugin) */
QStringList writableImageFormats();
/** save a picture in the format fmt (png, jpg, avif ...); AVIF goes through libavif directly, the rest through Qt. False when it could not be written */
bool saveImageFile(const QImage &im, const QString &fileName, const QString &fmt);
QString toolButtonSheet();   //!< the style sheet styleToolButtons() gives every tool button on Windows
void styleToolButtons(QWidget *parent);
/**
  The Play/Stop button of the Transmit and Receive tabs (#200): a green triangle while the transmitter/receiver is off, a red square
  while it is on (the icon and the tooltip change, the face of the button stays as it is). Cheap to call again with the same state.
*/
void startStopButtonLook(QToolButton *b,bool running,const QString &startTip,const QString &stopTip);
QString imageNameFilter(const QString &extra=QString());
/** load an image applying its EXIF/HEIF orientation (QImage::load() ignores it) */
bool loadImageAutoRotate(QImage &im, const QString &fileName);
bool loadImageAutoRotate(QImage &im, QIODevice *device);
QString pictureNameFilter();
/** a local file that looks like a picture: the suffix of a readable format (or jp2/j2k), or content the picture reader recognizes (#230) */
bool isPictureFile(const QString &path);
/** the file can be opened as a picture: a format Qt reads (judged by its content), JPEG 2000 or AVIF. A file cut short or damaged inside still passes, the load itself tells */
bool pictureReadable(const QString &path);
/** the local files of a drag or paste that look like pictures (isPictureFile), in order; web addresses are left out */
QStringList droppedPictureFiles(const QMimeData *md);
/** accept a drag as a copy: the files stay where they are. Windows File Explorer and the desktop propose Move on the same drive and then expect the
    target to have moved the file; when Copy is among the possible actions it is chosen, otherwise the proposed one is taken (#230) */
void acceptDropAsCopy(QDropEvent *e);
/** Windows: the program runs with administrator rights (an elevated process gets no drops from a normal Explorer window, UIPI); false elsewhere */
bool runningElevated();
/** the local files of a drag that are templates by their suffix: .qtempl, the legacy .templ and MMSSTV's .mtm (case does not matter) */
QStringList droppedTemplateFiles(const QMimeData *md);

bool trash(QString filename,bool forceDelete);
/** a warning box that stays until it is closed and holds nothing up (non-modal); the same text is shown once; GUI thread only */
void showProblem(const QString &title,const QString &text);





class timingAnalyser
{
public:
  timingAnalyser();
  ~timingAnalyser();
  void start();
  unsigned long result();
private:
  QElapsedTimer tm;
};



#endif

