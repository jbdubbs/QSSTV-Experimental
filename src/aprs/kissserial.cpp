#include "kissserial.h"
#include "ax25.h"
#include <QSerialPort>

static const int RETRY_MS=3000;
static const qint64 MAX_QUEUE=65536;   //!< a port nobody reads must not make the program grow

kissSerial::kissSerial(QObject *parent) : QObject(parent)
{
  retry.setSingleShot(true);
  connect(&retry,&QTimer::timeout,this,&kissSerial::slotRetry);
}

kissSerial::~kissSerial()
{
  closePort();
}

kissSerial &kissSerial::instance()
{
  static kissSerial s;
  return s;
}

bool kissSerial::isOpen() const
{
  return port!=nullptr && port->isOpen();
}

void kissSerial::closePort()
{
  if(port==nullptr) return;
  port->disconnect(this);
  if(port->isOpen()) port->close();
  delete port;
  port=nullptr;
}

bool kissSerial::openPort()
{
  closePort();
  port=new QSerialPort(portName,this);
  port->setBaudRate(baud);
  port->setDataBits(QSerialPort::Data8);
  port->setParity(QSerialPort::NoParity);
  port->setStopBits(QSerialPort::OneStop);
  port->setFlowControl(QSerialPort::NoFlowControl);
  if(!port->open(QIODevice::ReadWrite))
    {
      error=tr("Cannot open %1: %2").arg(portName,port->errorString());
      closePort();
      return false;
    }
  connect(port,&QSerialPort::readyRead,this,[this](){port->readAll();});   // not for us
  connect(port,&QSerialPort::errorOccurred,this,&kissSerial::slotError);
  error.clear();
  return true;
}

bool kissSerial::configure(bool enabled,const QString &name,int rate)
{
  const QString nm=name.trimmed();
  if(enabled==wanted && (!enabled || (nm==portName && rate==baud))) return isOpen();
  retry.stop();
  closePort();
  wanted=enabled;
  portName=nm;
  baud=rate;
  error.clear();
  if(wanted)
    {
      if(portName.isEmpty()) error=tr("No port chosen");
      else if(!openPort()) retry.start(RETRY_MS);
    }
  emit statusChanged();
  return isOpen();
}

void kissSerial::slotRetry()
{
  if(!wanted || portName.isEmpty()) return;
  const bool wasOk=error.isEmpty();
  if(!openPort()) retry.start(RETRY_MS);
  if(wasOk || error.isEmpty()) emit statusChanged();
}

// the port went away (an adapter pulled out): let go of it and try again every few seconds
void kissSerial::slotError()
{
  if(port==nullptr || port->error()==QSerialPort::NoError) return;
  if(port->error()==QSerialPort::NotOpenError || port->error()==QSerialPort::TimeoutError) return;
  error=tr("%1: %2").arg(portName,port->errorString());
  closePort();
  retry.start(RETRY_MS);
  emit statusChanged();
}

bool kissSerial::send(const QByteArray &frame)
{
  if(!isOpen()) return false;
  if(port->bytesToWrite()>MAX_QUEUE) port->clear(QSerialPort::Output);
  const QByteArray data=kissEncode(frame);
  return port->write(data)==data.size();
}

QString kissSerial::statusText() const
{
  if(!wanted) return tr("Off");
  if(isOpen()) return tr("Open %1 at %2 baud").arg(portName).arg(baud);
  if(portName.isEmpty()) return error;
  return tr("Not open: %1 (trying again)").arg(error);
}
