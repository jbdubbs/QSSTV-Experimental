#include "kissserver.h"
#include "ax25.h"
#include <QTcpServer>
#include <QTcpSocket>
#include <QHostAddress>

kissServer::kissServer(QObject *parent) : QObject(parent)
{
}

kissServer::~kissServer()
{
  configure(false,0);
}

kissServer &kissServer::instance()
{
  static kissServer s;
  return s;
}

bool kissServer::isListening() const
{
  return server!=nullptr && server->isListening();
}

bool kissServer::configure(bool enabled,int port)
{
  if(!enabled)
    {
      const bool changed=server!=nullptr || !error.isEmpty() || !clients.isEmpty();
      for(QTcpSocket *s:clients) {s->disconnect(this);s->disconnectFromHost();s->deleteLater();}
      clients.clear();
      delete server;
      server=nullptr;
      listenPort=0;
      error.clear();
      if(changed) emit statusChanged();
      return true;
    }
  if(isListening() && listenPort==port) return true;
  configure(false,0);
  server=new QTcpServer(this);
  connect(server,&QTcpServer::newConnection,this,&kissServer::slotNewConnection);
  if(port<1 || port>65535 || !server->listen(QHostAddress::LocalHost,(quint16)port))
    {
      error=port<1 || port>65535 ? tr("Port %1 is not a valid TCP port").arg(port) : tr("Port %1: %2").arg(port).arg(server->errorString());
      delete server;
      server=nullptr;
      emit statusChanged();
      return false;
    }
  listenPort=port;
  emit statusChanged();
  return true;
}

void kissServer::slotNewConnection()
{
  while(server && server->hasPendingConnections())
    {
      QTcpSocket *s=server->nextPendingConnection();
      clients.append(s);
      // what a program sends to the TNC is not used: read it so that it does not pile up
      connect(s,&QTcpSocket::readyRead,s,[s](){s->readAll();});
      connect(s,&QTcpSocket::disconnected,this,[this,s](){drop(s);});
      emit statusChanged();
    }
}

void kissServer::drop(QTcpSocket *s)
{
  if(clients.removeAll(s)==0) return;
  s->deleteLater();
  emit statusChanged();
}

int kissServer::send(const QByteArray &frame)
{
  if(clients.isEmpty()) return 0;
  const QByteArray data=kissEncode(frame);
  int n=0;
  for(QTcpSocket *s:clients)
    {
      if(s->write(data)==data.size()) n++;
    }
  return n;
}

QString kissServer::statusText() const
{
  if(!error.isEmpty()) return error;
  if(!isListening()) return tr("Off");
  const int n=clients.size();
  const QString who=n==0 ? tr("no program connected") : n==1 ? tr("1 program connected") : tr("%1 programs connected").arg(n);
  return tr("Listening on 127.0.0.1:%1, %2").arg(listenPort).arg(who);
}
