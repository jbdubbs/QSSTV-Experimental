#ifndef DEVICEGAINS_H
#define DEVICEGAINS_H

#include <QString>

/*!
  The receive gain of each sound input device (issue #238), Android.

  A phone microphone wants a positive digital gain, a hot USB interface a negative one. The global rxGainDb (config/soundconfig.h)
  stays the gain in use; this table remembers the gain chosen for each input device name, so choosing a device brings its gain
  back. QSettings array DEVICEGAINS/rx (device, gain): an array, because a device name may hold characters a settings key cannot.
  A device at 0 dB has no entry.
*/

const double rxGainMinDb=-30.0;   //!< the range of the receive gain
const double rxGainMaxDb=30.0;

//! true if a gain is inside the range
bool gainOk(double db);
//! the stored gain of this input device in dB, 0 if none
double deviceGain(const QString &device);
//! remembers the gain of this input device; a gain outside the range is not stored, 0 dB forgets the device
void storeDeviceGain(const QString &device,double db);
//! sets rxGainDb from the input device now selected (inputAudioDevice): 0 dB where none is stored
void loadDeviceGain();
//! once, when the table is new: the gain in use belongs to the input device now selected
void migrateDeviceGains();

#endif
