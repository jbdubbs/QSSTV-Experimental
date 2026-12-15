#include "kissserver.h"
#include "ax25.h"
#include <QTcpSocket>

kissServer::kissServer(QObject *parent) : aprsServer(parent)
{
}

kissServer &kissServer::instance()
{
  static kissServer s;
  return s;
}

bool kissServer::sendTo(QTcpSocket *s,clientState &c,const QByteArray &frame)
{
  Q_UNUSED(c);
  const QByteArray data=kissEncode(frame);
  return s->write(data)==data.size();
}
