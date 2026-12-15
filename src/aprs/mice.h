#ifndef MICE_H
#define MICE_H

#include "ax25.h"

#include <QString>

/*!
  APRS Mic-E (APRS 1.0.1, chapter 10): a position, a message code and a symbol packed into the destination address and the
  first bytes of the information field of an AX.25 UI packet. The standard messages only; the custom ones are read, not sent.
*/

//! The eight standard Mic-E messages, in the order of the radios: M0 .. M6 and Emergency
enum miceMessage
{
  MICE_OFFDUTY,MICE_ENROUTE,MICE_INSERVICE,MICE_RETURNING,MICE_COMMITTED,MICE_SPECIAL,MICE_PRIORITY,MICE_EMERGENCY,
  MICE_CUSTOM,      //!< a custom message C0 to C6 (the number is in miceInfo::customNumber)
  MICE_UNKNOWN      //!< standard and custom bits mixed
};

QString miceMessageName(int message,int customNumber=0);

//! A symbol the picker offers: table character and code (APRS symbol set), with a name
struct miceSymbol
{
  const char *name;
  char table;
  char code;
};
extern const miceSymbol miceSymbols[];
extern const int miceSymbolCount;

#define MICE_DEFAULT_SYMBOL "/>"   //!< a car; the symbol is two characters: the table (or overlay) character, then the symbol character

//! A symbol that can go in a packet: the table character is / or \\ or an overlay character 0-9 / A-Z, the symbol character any printable one
bool miceSymbolValid(char table,char code);
//! the index in miceSymbols of a symbol, -1 when it is not one of them
int miceSymbolIndexOf(char table,char code);
//! the two characters that the old setting "miceSymbol" (an index in a shorter list) stood for
QString miceLegacySymbolChars(int index);

struct miceInfo
{
  ax25Address source;        //!< the station
  QList<ax25Address> path;
  double lat=0;              //!< signed degrees, hundredths of a minute
  double lon=0;
  int speedKnots=0;
  int courseDegrees=0;       //!< 0 = unknown
  int message=MICE_INSERVICE;
  int customNumber=0;
  char symbolTable='/';
  char symbolCode='>';
  QString text;              //!< status text (what follows the symbol bytes, without the telemetry / type byte)
  bool hasType=false;        //!< the byte after the symbol was a device type indicator: ' _ > ] `
  char typeByte=0;
};

/*!
  A Mic-E packet for \a info (source, path, position, message, symbol, text; the speed is sent as 0 and the course as unknown
  when both are 0). false with \a err set when the call sign or the path cannot be sent, or the position is out of range.
*/
bool miceEncode(const miceInfo &info,QByteArray &frame,QString *err=nullptr);

//! Reads a received packet; false when it is not a Mic-E packet (data type ` or ' and a destination that is a valid Mic-E position)
bool miceDecode(const ax25Packet &p,miceInfo &info);

/*!
  Empty when \a callsign can be the source of a Mic-E packet (an SSID typed with it is ignored: the SSID is a setting), else a short
  sentence that says why not, for the person who has to fix it. One text for the transmitter, Configuration > GPS and the phone's settings.
*/
QString miceCallsignProblem(const QString &callsign);

#endif // MICE_H
