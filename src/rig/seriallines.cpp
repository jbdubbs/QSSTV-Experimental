#include "seriallines.h"

#include <QSerialPort>

#ifdef Q_OS_ANDROID
#include "androidusb.h"
#include "usbportname.h"
#endif

namespace
{

class portLines : public serialLines
{
public:
  explicit portLines(const QString &name) : port(name) {}
  bool open(QString &why) override
  {
    if(port.open(QIODevice::ReadWrite))
      {
        // the lines are the only thing this port is for: no flow control that would hold RTS, and no stale error from a
        // port that was open before
        port.setFlowControl(QSerialPort::NoFlowControl);
        port.clearError();
        return true;
      }
    why=lastWhy=reason(port.errorString());
    return false;
  }
  bool setDtr(bool on) override
  {
    if(!ready()) return false;
    if(port.setDataTerminalReady(on)) return true;
    return failed("DTR");
  }
  bool setRts(bool on) override
  {
    if(!ready()) return false;
    if(port.setRequestToSend(on)) return true;
    return failed("RTS");
  }
  bool isOpen() const override
  {
    if(!port.isOpen()) return false;
    const QSerialPort::SerialPortError e=port.error();   // the device was unplugged or went away under the open port
    return e!=QSerialPort::ResourceError && e!=QSerialPort::DeviceNotFoundError;
  }
  QString advice() const override
  {
    return "Check that the port is not in use by something else (the CAT connection, another program) and that you have read and write permission on it, or switch Serial PTT off if you have no such port.";
  }
private:
  static QString reason(const QString &qtText)
  {
    return qtText.isEmpty() ? QStringLiteral("unknown error") : qtText;
  }
  bool ready()
  {
    if(isOpen()) return true;
    lastWhy="the port is not open any more (was it unplugged?)";
    return false;
  }
  bool failed(const char *line)
  {
    lastWhy=QString("the port refused the %1 line: %2").arg(line,reason(port.errorString()));
    return false;
  }
  QSerialPort port;   // closes the port too, if still open
};

#ifdef Q_OS_ANDROID
class usbLines : public serialLines
{
public:
  explicit usbLines(const QString &name) : portName(name) {}
  ~usbLines() override {if(opened) androidUsbClose(portName);}
  bool open(QString &why) override
  {
    if(!androidUsbAllow(portName,30,why))
      {
        lastWhy=why;
        return false;
      }
    opened=androidUsbOpenLines(portName,why);
    if(!opened) lastWhy=why;
    return opened;
  }
  bool setDtr(bool on) override {return line(-1,on ? 1 : 0,"DTR");}
  bool setRts(bool on) override {return line(on ? 1 : 0,-1,"RTS");}
  bool isOpen() const override {return opened;}
  QString advice() const override
  {
    return "Check that the adapter is plugged in and that the program may use it (the system asks), or switch Serial PTT off.";
  }
private:
  bool line(int rts,int dtr,const char *name)
  {
    if(!opened)
      {
        lastWhy="the adapter is not open any more";
        return false;
      }
    if(androidUsbSetLines(portName,rts,dtr)) return true;
    lastWhy=QString("the adapter refused the %1 line").arg(name);
    return false;
  }
  QString portName;
  bool opened=false;
};
#endif

}

serialLines *serialLines::create(const QString &portName)
{
#ifdef Q_OS_ANDROID
  if(isUsbPortName(portName)) return new usbLines(portName);
#endif
  return new portLines(portName);
}
