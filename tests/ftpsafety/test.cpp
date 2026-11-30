// Checks for the FTP client of the Hybrid receive (utils/qftp.cpp, issue #221), against a small FTP server that runs in this program:
//  - the data connection goes to the machine that holds the command connection, not to the address in the 227 reply (a server could
//    name any host, and the program would connect to it);
//  - a name with a line break in it does not put a second command on the control channel.
#include "qftp.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <cstdio>

static int fails = 0;
static void check(bool ok, const char *what) { printf("  %s   %s\n", ok ? "ok " : "FAIL", what); if (!ok) fails++; }

// the server: records every line it is sent, answers like an FTP server, and offers a data port on 127.0.0.1
struct FakeServer : QObject
{
  QTcpServer control, data;
  QTcpSocket *client = nullptr, *dataClient = nullptr;
  QStringList lines;
  QByteArray buf;
  QString pasvHost = "10.255.255.1";   // the address the 227 reply names: not reachable, and not this machine
  bool dataConnected = false;

  FakeServer()
  {
    control.listen(QHostAddress::LocalHost, 0);
    data.listen(QHostAddress::LocalHost, 0);
    connect(&control, &QTcpServer::newConnection, this, [this] {
      client = control.nextPendingConnection();
      connect(client, &QTcpSocket::readyRead, this, &FakeServer::onRead);
      client->write("220 fake\r\n");
    });
    connect(&data, &QTcpServer::newConnection, this, [this] {dataConnected = true; dataClient = data.nextPendingConnection();});
  }
  void onRead()
  {
    buf += client->readAll();
    int i;
    while ((i = buf.indexOf("\r\n")) >= 0)
      {
        const QString l = QString::fromLatin1(buf.left(i));
        buf.remove(0, i + 2);
        lines << l;
        if (l.startsWith("USER")) client->write("331 password\r\n");
        else if (l.startsWith("PASS")) client->write("230 in\r\n");
        else if (l.startsWith("TYPE")) client->write("200 ok\r\n");
        else if (l.startsWith("PASV"))
          {
            const quint16 p = data.serverPort();
            client->write(QString("227 Entering Passive Mode (%1,%2,%3)\r\n").arg(pasvHost.replace('.', ',')).arg(p >> 8).arg(p & 255).toLatin1());
          }
        else if (l.startsWith("LIST"))
          {
            client->write("150 here it comes\r\n");
            QTest::qWait(200);
            if (dataClient) {dataClient->write("-rw-r--r-- 1 u g 1 Jan 1 00:00 a.txt\r\n"); dataClient->disconnectFromHost();}
            client->write("226 done\r\n");
          }
        else if (l.startsWith("DELE")) client->write("250 deleted\r\n");
        else client->write("200 ok\r\n");
      }
  }
};

static bool waitFor(std::function<bool()> f, int ms)
{
  QElapsedTimer t; t.start();
  while (!f() && t.elapsed() < ms) QTest::qWait(20);
  return f();
}

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IOLBF, 0);
  QCoreApplication app(argc, argv);

  printf("== the data connection of a passive transfer\n");
  {
    FakeServer srv;
    QFtp ftp;
    bool listed = false;
    QObject::connect(&ftp, &QFtp::listInfo, [&](const QUrlInfo &) {listed = true;});
    ftp.connectToHost("127.0.0.1", srv.control.serverPort());
    ftp.login("u", "p");
    ftp.list();
    check(waitFor([&] {return srv.dataConnected;}, 5000), "the data connection comes to this machine although the 227 reply names another host");
    check(waitFor([&] {return listed;}, 5000), "and the listing arrives");
    ftp.close();
  }

  printf("== a name with a line break\n");
  {
    FakeServer srv;
    QFtp ftp;
    int removeId = -1;
    bool removeFailed = false, removeDone = false;
    QObject::connect(&ftp, &QFtp::commandFinished, [&](int id, bool err) {if (id == removeId) {removeDone = true; removeFailed = err;}});
    ftp.connectToHost("127.0.0.1", srv.control.serverPort());
    ftp.login("u", "p");
    check(waitFor([&] {return srv.lines.contains("PASS p");}, 5000), "logged in");
    removeId = ftp.remove(QString("a.txt\r\nDELE important.txt"));
    check(waitFor([&] {return removeDone;}, 5000), "the command with a line break finishes");
    check(removeFailed, "with an error");
    QTest::qWait(300);
    bool dele = false;
    for (const QString &l : srv.lines) if (l.startsWith("DELE")) dele = true;
    check(!dele, "and the server was sent no DELE at all");
    removeDone = false; removeFailed = true;
    removeId = ftp.remove(QString("fine.txt"));
    check(waitFor([&] {return removeDone;}, 5000) && !removeFailed, "an ordinary name still works");
    check(srv.lines.contains("DELE fine.txt"), "and is sent as one line");
    ftp.close();
  }
  printf("\n%s (%d failed)\n", fails ? "FAILED" : "passed", fails);
  return fails ? 1 : 0;
}
