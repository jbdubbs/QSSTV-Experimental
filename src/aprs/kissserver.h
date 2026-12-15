#ifndef KISSSERVER_H
#define KISSSERVER_H

#include "aprsserver.h"

/*!
  A KISS TNC over TCP for APRS programs (#241): an APRS mapping program connects to 127.0.0.1 and this program hands it every
  received Mic-E burst that goes with a picture, as a KISS data frame, the way Dire Wolf does on its KISS port. The program on the
  other side is told nothing else, and what it sends is read and dropped (this is a receive-only TNC).
*/
class kissServer : public aprsServer
{
  Q_OBJECT
public:
  explicit kissServer(QObject *parent=nullptr);
  static kissServer &instance();

protected:
  bool sendTo(QTcpSocket *s,clientState &c,const QByteArray &frame) override;
};

#endif // KISSSERVER_H
