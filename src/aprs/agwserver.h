#ifndef AGWSERVER_H
#define AGWSERVER_H

#include "aprsserver.h"

/*!
  The AGW packet engine's TCP/IP interface for APRS programs (#241): YAAC ("AGWPE Port"), UI-View32 (host mode AGWPE) and others connect to
  127.0.0.1 as to AGWPE and are handed every received Mic-E burst that goes with a picture, in the form they asked for: the monitor text
  (m) and / or the raw frame (k). Nothing is transmitted; requests that would transmit are read and dropped.
*/
class agwServer : public aprsServer
{
  Q_OBJECT
public:
  explicit agwServer(QObject *parent=nullptr);
  static agwServer &instance();

  enum {MONITOR=1,RAW=2};   //!< what a program asked for (clientState::flags)

protected:
  bool received(QTcpSocket *s,clientState &c) override;
  bool sendTo(QTcpSocket *s,clientState &c,const QByteArray &frame) override;
};

#endif // AGWSERVER_H
