#include "aprsserver.h"
#include <QTcpServer>
#include <QTcpSocket>
#include <QHostAddress>

aprsServer::aprsServer(QObject *parent) : QObject(parent)
{
}

aprsServer::~aprsServer()
{
  configure(false,0);
}

bool aprsServer::isListening() const
{
  return server!=nullptr && server->isListening();
}

bool aprsServer::configure(bool enabled,int port)
{
  if(!enabled)
    {
      const bool changed=server!=nullptr || !error.isEmpty() || !clients.isEmpty();
      const QList<QTcpSocket*> open=clients.keys();
      clients.clear();
      for(QTcpSocket *s:open) {s->disconnect(this);s->disconnectFromHost();s->deleteLater();}
      delete server;
      server=nullptr;
      listenPort=0;
      error.clear();
      if(changed) emit statusChanged();
      return true;
    }
  if(isListening() && listenPort==port) return true;
  configure(false,0);
  requestedPort=port;
  server=new QTcpServer(this);
  connect(server,&QTcpServer::newConnection,this,&aprsServer::slotNewConnection);
  if(port<1 || port>65535 || !server->listen(QHostAddress::LocalHost,(quint16)port))
    {
      error=port<1 || port>65535 ? tr("Not a valid port") : server->errorString();
      delete server;
      server=nullptr;
      emit statusChanged();
      return false;
    }
  listenPort=port;
  emit statusChanged();
  return true;
}

void aprsServer::slotNewConnection()
{
  while(server && server->hasPendingConnections())
    {
      QTcpSocket *s=server->nextPendingConnection();
      clientState &c=clients[s];
      connect(s,&QTcpSocket::readyRead,this,[this,s]()
        {
          if(!clients.contains(s)) return;
          clientState &st=clients[s];
          st.in+=s->readAll();
          if(!received(s,st)) {s->disconnectFromHost();drop(s);}
        });
      connect(s,&QTcpSocket::disconnected,this,[this,s](){drop(s);});
      clientConnected(s,c);
      emit statusChanged();
    }
}

void aprsServer::drop(QTcpSocket *s)
{
  if(clients.remove(s)==0) return;
  s->deleteLater();
  emit statusChanged();
}

int aprsServer::send(const QByteArray &frame)
{
  int n=0;
  const QList<QTcpSocket*> open=clients.keys();   // a write can end a connection
  for(QTcpSocket *s:open)
    {
      if(clients.contains(s) && sendTo(s,clients[s],frame)) n++;
    }
  return n;
}

QString aprsServer::lastProblem() const
{
  return error.isEmpty() ? QString() : tr("Port %1: %2").arg(requestedPort).arg(error);
}

QString aprsServer::statusText() const
{
  if(!error.isEmpty()) return error;
  if(!isListening()) return tr("Off");
  return clients.isEmpty() ? tr("Listening") : tr("Listening, %1 connected").arg(clients.size());
}
