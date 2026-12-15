#ifndef MICERECEIVER_H
#define MICERECEIVER_H

#include <QObject>
#include <QString>
#include "afskrx.h"
#include "mice.h"

/*!
  Listens to the audio of the SSTV receiver (12 kHz) for a Mic-E packet, at 1200 baud and at 300 baud, such as the burst this program can send
  after a picture (Configuration > GPS), and reports it in words. Frames that are not Mic-E packets are dropped. A packet heard again within ten
  seconds of audio (the receiver reads the first seconds of a picture twice) is reported once.
*/
class micEReceiver : public QObject
{
  Q_OBJECT
public:
  micEReceiver();
  //! one stripe of audio at the sample rate of the SSTV receiver
  void process(const float *audio,int count);
  void reset();
  //! The burst in words, one line for each part: "Mic-E W1AW-7", "En Route", "33 25.64N 112 07.74W", the speed and course when there are some, the text
  static QString describe(const miceInfo &m);

signals:
  /*!
    \a call the call sign without the SSID, \a text the lines of describe(), \a record the burst for the file next to the picture
    (picturePosition::record, #84), \a frame the AX.25 frame as heard, without the FCS (for the KISS port, #241). Emitted from the
    thread that calls process().
  */
  void micEReceived(QString call,QString text,QByteArray record,QByteArray frame);

private:
  afskRx rx1200;              //!< VHF / UHF FM
  afskRx rx300;               //!< HF single sideband
  QByteArray lastFrame;
  unsigned long long samples=0,lastAt=0;
};

#endif // MICERECEIVER_H
