#include "extviewer.h"
#include "ui_extviewer.h"
#include "noisereduce.h"
#include "pictureposition.h"
#include <QApplication>
#include <QCheckBox>
#include <QThread>
#include <memory>
#include <QFileInfo>
#include <QDebug>
#include <QSettings>
#include <QScreen>

extViewer::extViewer(QWidget *parent) :   QDialog(parent),   ui(new Ui::extViewer)
{
  ui->setupUi(this);
  activeMovie=false;
  ui->denoiseCheckBox->setVisible(false);
  connect(ui->denoiseCheckBox,&QCheckBox::toggled,this,&extViewer::slotDenoise);
  setModal(false);
  setWindowFlags(windowFlags() | Qt::WindowMaximizeButtonHint | Qt::WindowMinimizeButtonHint | Qt::WindowCloseButtonHint);
}

extViewer::~extViewer()
{
  delete ui;
}


void extViewer::setup(QString fn)
{
  int fw,fh;
  // we want the original image
  ui->imViewer->stretch=true;
  ui->imViewer->setType(imageViewer::EXTVIEW);
  // synchronous load so the size is known (background decode leaves the image null)
  ui->imViewer->openImage(fn,false,false,false,false);
  fileName=fn;
  QFileInfo fi(fn);
  fw=ui->imViewer-> getImagePtr()->width();
  fh=ui->imViewer->getImagePtr()->height();
  baseText=QString("%1 %2x%3").arg(fi.fileName()).arg(fw).arg(fh);
  ui->lineEdit->setText(baseText);
  // under the name and size: where the picture was sent from, when a Mic-E burst came with it (#84)
  const QString position=picturePosition::oneLine(fn);
  ui->positionEdit->setText(position);
  ui->positionEdit->setCursorPosition(0);
  ui->positionEdit->setToolTip(position.isEmpty() ? QString() : tr("Where the picture was sent from: the Mic-E position burst that followed it")+"\n\n"+picturePosition::lines(fn).join('\n'));
  ui->positionEdit->setVisible(!position.isEmpty());
  original=*ui->imViewer->getImagePtr();
  restoreSize(fw,fh);
}

void extViewer::setup(const QImage &img,const QString &title)
{
  ui->imViewer->stretch=true;
  ui->imViewer->setType(imageViewer::EXTVIEW);
  ui->imViewer->openImage(img);
  fileName.clear();
  baseText=QString("%1 %2x%3").arg(title).arg(img.width()).arg(img.height());
  ui->lineEdit->setText(baseText);
  ui->positionEdit->setVisible(false);
  original=img;
  restoreSize(img.width(),img.height());
}

void extViewer::setDenoisable(bool on)
{
  ui->denoiseCheckBox->setVisible(on && noiseReduce::available() && !original.isNull());
}

/**
  The check box under the picture: a noise-reduced version of the picture is made (in a worker thread, the window stays alive) and shown in
  place of the original; unchecking shows the original again. The denoised picture lives in this window only: it is never written to a file and goes
  away when the window is closed. A permanent copy is made with Denoise (image chain) on the Receive tab or in the Gallery's menu.
*/
void extViewer::slotDenoise(bool on)
{
  if(!on)
    {
      showPicture(false);
      return;
    }
  if(!denoised.isNull())
    {
      showPicture(true);
      return;
    }
  if(denoising) return;
  denoising=true;
  ui->denoiseCheckBox->setEnabled(false);
  ui->lineEdit->setText(baseText+tr(" - denoising ..."));
  struct Job {QImage in,conf,out;};
  auto job=std::make_shared<Job>();
  job->in=original;
  if(!fileName.isEmpty()) job->conf=noiseReduce::loadConfidence(fileName,original.size());
  QThread *t=QThread::create([job]() {job->out=noiseReduce::clean(job->in,job->conf);});
  connect(t,&QThread::finished,this,[this,job]()      // the window may be gone by now: the connection goes with it
    {
      denoising=false;
      ui->denoiseCheckBox->setEnabled(true);
      if(denoiseAgain)          // the steps changed meanwhile: this result is already out of date
        {
          denoiseAgain=false;
          if(ui->denoiseCheckBox->isChecked()) {slotDenoise(true); return;}
          return;
        }
      if(job->out.isNull())
        {
          ui->denoiseCheckBox->blockSignals(true);
          ui->denoiseCheckBox->setChecked(false);
          ui->denoiseCheckBox->blockSignals(false);
          showPicture(false);
          return;
        }
      denoised=job->out;
      showPicture(ui->denoiseCheckBox->isChecked());   // unchecked while it was working: the original stays
    });
  connect(t,&QThread::finished,t,&QObject::deleteLater);
  t->start();
}

void extViewer::stepsChanged()
{
  denoised=QImage();                       // made with the old steps
  if(denoising) {denoiseAgain=true; return;}
  if(!ui->denoiseCheckBox->isHidden() && ui->denoiseCheckBox->isChecked()) slotDenoise(true);   // isHidden: also a window not on screen yet
}

void extViewer::stepsChangedAll()
{
  for(QWidget *w:QApplication::topLevelWidgets())
    if(extViewer *v=qobject_cast<extViewer *>(w)) v->stepsChanged();
}

void extViewer::showPicture(bool denoisedVersion)
{
  const QImage &im=denoisedVersion ? denoised : original;
  if(im.isNull()) return;
  ui->imViewer->openImage(im);
  ui->lineEdit->setText(denoisedVersion ? baseText+tr(" - denoised (experimental)") : baseText);
}

void extViewer::restoreSize(int fw,int fh)
{
  QSettings qSettings;
  qSettings.beginGroup("EXTVIEWER");
  int sw=qSettings.value("width",-1).toInt();
  int sh=qSettings.value("height",-1).toInt();
  bool maximized=qSettings.value("maximized",false).toBool();
  qSettings.endGroup();
  if ((sw>0) && (sh>0))
    {
      resize(sw,sh);
    }
  else
    {
      QRect avail=screen()->availableGeometry();
      resize(qMin(fw,avail.width()),qMin(fh,avail.height()));
    }
  if (maximized) setWindowState(Qt::WindowMaximized);
}

void extViewer::done(int r)
{
  denoised=QImage();   // the temporary denoised picture goes with the window
  original=QImage();
  QSettings qSettings;
  qSettings.beginGroup("EXTVIEWER");
  QSize sz=isMaximized() ? normalGeometry().size() : size();
  if (sz.isValid() && !sz.isEmpty())
    {
      qSettings.setValue("width",sz.width());
      qSettings.setValue("height",sz.height());
    }
  qSettings.setValue("maximized",isMaximized());
  qSettings.endGroup();
  QDialog::done(r);
}

