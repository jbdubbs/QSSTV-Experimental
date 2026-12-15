#include "agwserver.h"
#include "agwframes.h"
#include <QTcpSocket>

agwServer::agwServer(QObject *parent) : aprsServer(parent)
{
}

agwServer &agwServer::instance()
{
  static agwServer s;
  return s;
}

bool agwServer::received(QTcpSocket *s,clientState &c)
{
  bool bad=false;
  const QList<agwRequest> requests=agwParseRequests(c.in,QByteArray(),bad);   // c.in holds what has arrived
  if(bad) return false;
  for(const agwRequest &r:requests)
    {
      if(r.h.kind=='m') c.flags^=MONITOR;        // both are switches, not commands
      else if(r.h.kind=='k') c.flags^=RAW;
      else
        {
          const QByteArray answer=agwAnswer(r);
          if(!answer.isEmpty()) s->write(answer);
        }
    }
  return true;
}

bool agwServer::sendTo(QTcpSocket *s,clientState &c,const QByteArray &frame)
{
  bool sent=false;
  if(c.flags&RAW)
    {
      const QByteArray b=agwRawFrame(frame);
      sent=!b.isEmpty() && s->write(b)==b.size();
    }
  if(c.flags&MONITOR)
    {
      const QByteArray b=agwMonitorFrame(frame,QTime::currentTime());
      sent=(!b.isEmpty() && s->write(b)==b.size()) || sent;
    }
  return sent;
}
