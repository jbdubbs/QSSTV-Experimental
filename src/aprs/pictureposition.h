#ifndef PICTUREPOSITION_H
#define PICTUREPOSITION_H

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QStringList>
#include "mice.h"

/*!
  The position of a received picture (#84): the Mic-E burst that follows a picture, kept in a small JSON file right next to it,
  <picture file name>.json (Martin2_20261210_123456.png.json). The picture itself is not touched, so this works for every format
  (a DRM picture is the file that was sent). The Gallery does not list it (it only lists pictures), deleting the picture deletes it,
  and a noise-reduced copy gets a copy of it.
*/
namespace picturePosition
{
//! the file that goes with \a picture
QString sidecarName(const QString &picture);
//! the JSON of a burst heard at \a heard (UTC): the station, message, position, speed, course, symbol and text
QByteArray record(const miceInfo &m,const QDateTime &heard);
//! reads a record; false when it is not one
bool parse(const QByteArray &record,miceInfo &m,QDateTime &heard);
//! writes \a record next to \a picture (replaces an older one)
bool write(const QString &picture,const QByteArray &record);
//! the burst that goes with \a picture; false when there is none
bool read(const QString &picture,miceInfo &m,QDateTime &heard);
bool exists(const QString &picture);
//! deletes the file of \a picture itself
void remove(const QString &picture);
//! gives \a copy the position of \a picture (a noise-reduced copy, for example); nothing when \a picture has none.
//! read() and exists() also find the file of the picture a noise-reduced copy (name_clean.png) was made from.
void copy(const QString &picture,const QString &copy);
/*!
  The burst of \a picture in words, one entry for each part: the station with its SSID, the message, the position (in the format of
  Configuration > GPS), the speed and course when there are some, the text, and when it was heard. Empty when there is none.
*/
QStringList lines(const QString &picture);
//! lines() on one line, the parts separated by "  |  "
QString oneLine(const QString &picture);
}

#endif // PICTUREPOSITION_H
