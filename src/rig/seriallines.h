#ifndef SERIALLINES_H
#define SERIALLINES_H

#include <QString>

/*!
  The RTS and DTR lines of a serial port, for keying a transmitter with them (Configuration > CAT > Special Serial Port).
  A port of the system (QSerialPort) on a desktop; on a phone a USB adapter ("usb:..." names, src/android/usbportname.h),
  which has no device node to open.
*/
class serialLines
{
public:
  virtual ~serialLines() = default;
  //! opens the port; false with \a why
  virtual bool open(QString &why) = 0;
  //! false when the port is not open (it was unplugged, say) or refuses the change; lastError() says why
  virtual bool setDtr(bool on) = 0;
  virtual bool setRts(bool on) = 0;
  //! still open and without an error, so that the lines can be set
  virtual bool isOpen() const = 0;
  //! the reason of the last open() or setDtr()/setRts() that failed
  QString lastError() const {return lastWhy;}
  //! what to try when the port cannot be opened (the sentence that follows the reason in the message)
  virtual QString advice() const = 0;
  //! the right kind for \a portName
  static serialLines *create(const QString &portName);
protected:
  QString lastWhy;
};

#endif // SERIALLINES_H
