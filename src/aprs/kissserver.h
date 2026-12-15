#ifndef KISSSERVER_H
#define KISSSERVER_H

#include <QObject>
#include <QByteArray>
#include <QList>
#include <QString>

class QTcpServer;
class QTcpSocket;

/*!
  A KISS TNC over TCP for APRS programs (#241): an APRS mapping program connects to 127.0.0.1 and this program hands it every
  received Mic-E burst that goes with a picture, as a KISS data frame, the way Dire Wolf does on its KISS port. The program on the
  other side is told nothing else, and what it sends is read and dropped (this is a receive-only TNC). Only this computer can
  connect. Lives in the thread of the window.
*/
class kissServer : public QObject
{
  Q_OBJECT
public:
  explicit kissServer(QObject *parent=nullptr);
  ~kissServer();
  static kissServer &instance();

  //! Listens on \a port when \a enabled, else not. Calling it again with the same values changes nothing. false with lastError() set when the port cannot be opened.
  bool configure(bool enabled,int port);
  bool isListening() const;
  int port() const {return listenPort;}
  //! the programs connected now
  int clientCount() const {return clients.size();}
  //! why the port could not be opened, empty when it could
  QString lastError() const {return error;}
  //! one-line summary for the settings pages: "Listening on 127.0.0.1:29001, 1 program connected", the error, or "Off"
  QString statusText() const;

  //! the AX.25 frame (no FCS) to every connected program; returns how many got it
  int send(const QByteArray &frame);

signals:
  void statusChanged();

private slots:
  void slotNewConnection();

private:
  void drop(QTcpSocket *s);
  QTcpServer *server=nullptr;
  QList<QTcpSocket*> clients;
  int listenPort=0;
  QString error;
};

#endif // KISSSERVER_H
