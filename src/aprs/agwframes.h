#ifndef AGWFRAMES_H
#define AGWFRAMES_H

#include <QByteArray>
#include <QList>
#include <QString>
#include <QTime>

/*!
  The frames of the AGW packet engine's TCP/IP interface (AGWPE), as much as an APRS program needs to receive a position (#241): a header of
  36 bytes (port, kind, PID, call from, call to, the length of the data that follows; little endian), then the data. A program asks
  with R (version), G (ports), g (a port's capabilities), X (register a call sign), y (frames waiting), m and k (each switches the
  monitor text or the raw frames on and off); this side answers and sends U (monitor text of a UI frame) and K (the raw frame).
  Pure functions, no sockets (agwserver.h does the talking).
*/

const int AGW_HEADER_SIZE=36;
const int AGW_MAX_DATA=65536;   //!< a request with more data than this is not from an APRS program

struct agwHeader
{
  quint8 port=0;
  char kind=0;
  quint8 pid=0;
  QByteArray callFrom;   //!< without the padding
  QByteArray callTo;
  quint32 dataLen=0;
};

struct agwRequest
{
  agwHeader h;
  QByteArray data;
};

//! header and data as they go on the wire
QByteArray agwBuild(const agwHeader &h,const QByteArray &data);

/*!
  The requests in the bytes that arrived, as they come: \a pending keeps what is not a whole request yet. \a bad is set when the header
  says there is more data than AGW_MAX_DATA (the connection is not an AGWPE client); \a pending is cleared then.
*/
QList<agwRequest> agwParseRequests(QByteArray &pending,const QByteArray &incoming,bool &bad);

/*!
  The answer to R, G, g, X or y (all bytes, empty for any other request, and for the ones that need none: x, P). m and k are not answered,
  the server keeps those states.
*/
QByteArray agwAnswer(const agwRequest &r);

//! The raw frame of a received AX.25 frame (no FCS) for a program that sent k: kind K, the port byte, the frame. Empty when it is not an AX.25 UI frame.
QByteArray agwRawFrame(const QByteArray &frame);

//! The monitor text of a received UI frame for a program that sent m: kind U, with the time of day in it. Empty when it is not an AX.25 UI frame.
QByteArray agwMonitorFrame(const QByteArray &frame,const QTime &when);

//! just the text of agwMonitorFrame: " 1:Fm W1AW-7 To SS2UVT Via WIDE1-1 <UI pid=F0 Len=22 >[12:34:56]\r" + the information field + "\r"
QByteArray agwMonitorText(const QByteArray &frame,const QTime &when);

#endif // AGWFRAMES_H
