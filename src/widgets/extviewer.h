#ifndef EXTVIEWER_H
#define EXTVIEWER_H

#include <QDialog>
#include <QImage>
#include <QMovie>

namespace Ui {
class extViewer;
}

class extViewer : public QDialog
{
  Q_OBJECT
  
public:
  explicit extViewer(QWidget *parent = 0);
  ~extViewer();
  void setup(QString fn);
  void setup(const QImage &img,const QString &title);
  void done(int r) override;
  //! show the "Denoise (settings on receive tab)" check box (a received analog picture); the denoised picture is made in memory only and dies with the window
  void setDenoisable(bool on);
  //! the steps of the denoise chain changed (Quality Enhance (exp)): the denoised picture is made again if it is shown
  void stepsChanged();
  //! stepsChanged() for every viewer window that is open
  static void stepsChangedAll();

private slots:
  void slotDenoise(bool on);

private:
  void restoreSize(int fw,int fh);
  void showPicture(bool denoisedVersion);
  Ui::extViewer *ui;
  int w,h;
  int labelWidth,labelHeight;
  QString fileName;
  QMovie qm;
  QImage im;
  bool activeMovie;
  QImage original;       //!< the picture as it was opened
  QImage denoised;       //!< the noise-reduced version, once made; never written to a file
  QString baseText;      //!< the line under the picture without the note about the denoising
  bool denoising=false;
  bool denoiseAgain=false;   //!< the steps changed while denoising: make it once more when that ends
};

#endif // EXTVIEWER_H
