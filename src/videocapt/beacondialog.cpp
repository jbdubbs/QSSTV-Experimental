#include "beacondialog.h"
#include "cameradialog.h"
#include <QMediaDevices>
#include <QRadioButton>
#include <QSpinBox>
#include <QPushButton>
#include <QDialogButtonBox>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QSettings>

beaconDialog::beaconDialog(QWidget *parent):
  QDialog(parent)
{
  setWindowTitle("WA8LMF Beacon Mode");
  const bool haveCamera=!QMediaDevices::videoInputs().isEmpty();
  QVBoxLayout *layout=new QVBoxLayout(this);
  layout->addWidget(new QLabel("Send repeatedly:",this));
  pictureButton=new QRadioButton("The picture on the Transmit tab",this);
  pictureButton->setToolTip("The picture, with the template and settings of the tab, is sent each time");
  cameraButton=new QRadioButton("The webcam",this);
  cameraButton->setToolTip("A new camera picture, with the template and settings of the tab, is sent each time");
  cameraButton->setEnabled(haveCamera);
  layout->addWidget(pictureButton);
  QHBoxLayout *cameraRow=new QHBoxLayout();
  cameraRow->addWidget(cameraButton);
  cameraRow->addStretch();
  settingsButton=new QPushButton("Camera settings...",this);
  settingsButton->setToolTip("Camera, pixel format and resolution");
  cameraRow->addWidget(settingsButton);
  layout->addLayout(cameraRow);
  QHBoxLayout *intervalRow=new QHBoxLayout();
  intervalRow->addWidget(new QLabel("Beacon every",this));
  intervalSpinBox=new QSpinBox(this);
  intervalSpinBox->setRange(1,60);
  intervalSpinBox->setSuffix(" min");
  intervalRow->addWidget(intervalSpinBox);
  intervalRow->addStretch();
  layout->addLayout(intervalRow);
  QDialogButtonBox *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,this);
  layout->addWidget(buttons);
  connect(buttons,&QDialogButtonBox::accepted,this,&beaconDialog::accept);
  connect(buttons,&QDialogButtonBox::rejected,this,&beaconDialog::reject);
  connect(cameraButton,&QRadioButton::toggled,this,&beaconDialog::slotSourceChanged);
  connect(settingsButton,&QPushButton::clicked,this,&beaconDialog::slotCameraSettings);

  QSettings qSettings;
  qSettings.beginGroup("BEACON");
  // the interval used to be kept by the camera dialog
  int minutes=qSettings.value("interval",QSettings().value("CAMERA/beaconInterval",6)).toInt();
  const bool camera=qSettings.value("source","camera").toString()=="camera";
  qSettings.endGroup();
  intervalSpinBox->setValue(qBound(1,minutes,60));
  (camera && haveCamera ? cameraButton : pictureButton)->setChecked(true);
  slotSourceChanged();
}

beaconDialog::~beaconDialog()
{
}

bool beaconDialog::useCamera() const
{
  return cameraButton->isChecked();
}

int beaconDialog::minutes() const
{
  return intervalSpinBox->value();
}

void beaconDialog::slotSourceChanged()
{
  settingsButton->setEnabled(cameraButton->isChecked());
}

// the camera dialog keeps what is chosen in it for the beacon camera when it is accepted
void beaconDialog::slotCameraSettings()
{
  cameraDialog camera(this);
  camera.exec();
}

void beaconDialog::accept()
{
  QSettings qSettings;
  qSettings.beginGroup("BEACON");
  qSettings.setValue("interval",intervalSpinBox->value());
  qSettings.setValue("source",cameraButton->isChecked() ? "camera" : "picture");
  qSettings.endGroup();
  QDialog::accept();
}
