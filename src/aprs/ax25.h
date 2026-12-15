#ifndef AX25_H
#define AX25_H

#include <QByteArray>
#include <QList>
#include <QString>
#include <QVector>

/*!
  Just enough AX.25 for APRS: a UI frame (control 0x03, PID 0xF0) with source, destination and up to 8 digipeaters, the frame check
  sequence, and the HDLC bit stream of a frame for a 1200 baud AFSK modem. Used by the Mic-E burst at the end of a transmission
  (mice.h) and by the receiver of such a burst (afskrx.h).
*/

struct ax25Address
{
  QString call;      //!< upper case, 1 to 6 characters A-Z 0-9
  int ssid=0;        //!< 0 to 15
  bool repeated=false;   //!< the has-been-repeated bit of a digipeater
  QString text() const {return ssid? call+"-"+QString::number(ssid) : call;}
};

struct ax25Packet
{
  ax25Address destination;
  ax25Address source;
  QList<ax25Address> path;
  int control=0x03;
  int pid=0xF0;
  QByteArray info;
};

//! CRC-16/X.25 (the AX.25 frame check sequence) of the bytes
quint16 ax25Crc(const QByteArray &data);

//! A call sign of 1 to 6 letters and digits with an SSID of 0 to 15 (the call as typed may carry "-N" itself: use ax25ParseAddress)
bool ax25ValidAddress(const ax25Address &a);

//! "CALL" or "CALL-N" (an SSID of 0 to 15), spaces ignored, upper-cased
bool ax25ParseAddress(const QString &text,ax25Address &a);

//! Digipeater path as typed: "WIDE1-1,WIDE2-1" (comma or blank separated, at most 8). Empty text is an empty path.
bool ax25ParsePath(const QString &text,QList<ax25Address> &path);

//! The frame without flags and without the FCS; false for an invalid address (err says which)
bool ax25Build(const ax25Packet &p,QByteArray &frame,QString *err=nullptr);

/*!
  A received frame without flags; the FCS has been checked and removed by the receiver. false when it is not a UI frame with an
  address field of the right form.
*/
bool ax25Parse(const QByteArray &frame,ax25Packet &p);

/*!
  The tones of a frame for a 1200 baud AFSK modem: one entry per bit, false = 1200 Hz (mark), true = 2200 Hz (space). \a preambleFlags
  flags come first (about 6.7 per 40 ms of transmitter delay), then the stuffed frame with its FCS, then \a tailFlags flags. NRZI is
  applied: a 0 bit changes the tone, a 1 bit keeps it. The first tone is 1200 Hz.
*/
QVector<bool> ax25Tones(const QByteArray &frame,int preambleFlags=45,int tailFlags=3);

/*!
  A frame as a KISS TNC hands it to a program (#241): FEND, command 0x00 (data frame for port 0), the frame without its FCS with
  FEND and FESC escaped, FEND.
*/
QByteArray kissEncode(const QByteArray &frame);

/*!
  Takes the data frames out of KISS bytes as they come (a client sending to the TNC, or a test): \a pending keeps what is not a
  whole frame yet. Frames of any port; commands other than data frames are dropped.
*/
QList<QByteArray> kissDecode(QByteArray &pending,const QByteArray &incoming);

#endif // AX25_H
