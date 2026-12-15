#ifndef KISSSERIAL_H
#define KISSSERIAL_H

#include <QObject>
#include <QByteArray>
#include <QString>
#include <QTimer>

class QSerialPort;

/*!
  KISS frames to a serial port for APRS programs that want a TNC on a COM port (#241): the position of a received picture is written to
  the port as a KISS data frame, as a hardware TNC would hand it to the computer. The program that reads it is on the other end of a
  virtual null-modem cable (com0com on Windows, socat on Linux) or of a real one. The port is kept open while the output is on, and
  opened again every few seconds when it cannot be opened or goes away; what the other end sends is read and dropped.
  Lives in the thread of the window.
*/
class kissSerial : public QObject
{
  Q_OBJECT
public:
  explicit kissSerial(QObject *parent=nullptr);
  ~kissSerial();
  static kissSerial &instance();

  /*!
    Writes to \a portName at \a baud (8N1, no flow control) when \a enabled, else not at all. The same values again change nothing.
    Returns whether the port is open now; if it is not, statusText() says why, and it is tried again by itself.
  */
  bool configure(bool enabled,const QString &portName,int baud);
  bool isOpen() const;
  //! why the port is not open, empty when it is (or when the output is off)
  QString lastError() const {return error;}
  //! very short, for the settings page (the port and the baud rate are in the boxes beside it): "Off", "Open", "Not open: <reason>" (it is tried again by itself)
  QString statusText() const;

  //! the AX.25 frame (no FCS) as a KISS frame to the port; false when the port is not open (nothing is kept for later)
  bool send(const QByteArray &frame);

signals:
  void statusChanged();

private slots:
  void slotRetry();
  void slotError();

private:
  bool openPort();
  void closePort();
  QSerialPort *port=nullptr;
  QTimer retry;
  bool wanted=false;
  QString portName;
  int baud=9600;
  QString error;
};

#endif // KISSSERIAL_H
