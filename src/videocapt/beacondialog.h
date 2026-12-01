#ifndef BEACONDIALOG_H
#define BEACONDIALOG_H

// The question of the Beacon button (#160): what WA8LMF Beacon Mode sends (the picture on the Transmit tab, or the webcam) and how often.
// The choices are remembered; the beacon itself is always off when the program starts.

#include <QDialog>

class QRadioButton;
class QSpinBox;
class QPushButton;

class beaconDialog : public QDialog
{
  Q_OBJECT

public:
  explicit beaconDialog(QWidget *parent=nullptr);
  ~beaconDialog();
  //! true: the live webcam; false: the picture on the Transmit tab
  bool useCamera() const;
  int minutes() const;

public slots:
  void accept() override;

private slots:
  void slotCameraSettings();
  void slotSourceChanged();

private:
  QRadioButton *pictureButton;
  QRadioButton *cameraButton;
  QSpinBox *intervalSpinBox;
  QPushButton *settingsButton;
};

#endif // BEACONDIALOG_H
