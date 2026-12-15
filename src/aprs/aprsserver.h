#ifndef APRSSERVER_H
#define APRSSERVER_H

#include <QObject>
#include <QByteArray>
#include <QMap>
#include <QString>

class QTcpServer;
class QTcpSocket;

/*!
  What the outputs for APRS programs have in common (#241): a TCP server on 127.0.0.1 (only this computer can connect), the programs that
  are connected, and a one-line status for the settings pages. A subclass says what is spoken to a program: kissServer (a KISS TNC) and
  agwServer (the AGW packet engine). Lives in the thread of the window.
*/
class aprsServer : public QObject
{
  Q_OBJECT
public:
  ~aprsServer() override;

  //! Listens on \a port when \a enabled, else not. The same values again change nothing. false with lastError() set when the port cannot be opened.
  bool configure(bool enabled,int port);
  bool isListening() const;
  int port() const {return listenPort;}
  //! the programs connected now
  int clientCount() const {return clients.size();}
  //! why the port could not be opened ("The address is already in use"), empty when it could
  QString lastError() const {return error;}
  //! the same with the port, for a log or a message that is not next to the port box: "Port 29001: The address is already in use"
  QString lastProblem() const;
  //! very short, for the settings pages (the port is in the box beside it): "Off", "Listening", "Listening, 2 connected" or the reason
  QString statusText() const;

  //! A received AX.25 frame (no FCS) to every connected program in the form it speaks; returns how many got something.
  int send(const QByteArray &frame);

signals:
  void statusChanged();

protected:
  explicit aprsServer(QObject *parent=nullptr);
  struct clientState
  {
    QByteArray in;     //!< what the program sent and was not used yet
    int flags=0;       //!< for the subclass
  };
  //! a program connected (it may be written to)
  virtual void clientConnected(QTcpSocket *s,clientState &c) {Q_UNUSED(s);Q_UNUSED(c);}
  //! the program sent something, it is in c.in; take what is used out of it; false lets the program go
  virtual bool received(QTcpSocket *s,clientState &c) {Q_UNUSED(s);c.in.clear();return true;}
  //! the frame to one program; false when this program is not given it (or the write failed)
  virtual bool sendTo(QTcpSocket *s,clientState &c,const QByteArray &frame) = 0;

private slots:
  void slotNewConnection();

private:
  void drop(QTcpSocket *s);
  QTcpServer *server=nullptr;
  QMap<QTcpSocket*,clientState> clients;
  int listenPort=0,requestedPort=0;
  QString error;
};

#endif // APRSSERVER_H
