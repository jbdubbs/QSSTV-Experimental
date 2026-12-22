# Analog OFDM image modes

Work in progress on the `analog-ofdm` branch. Nothing in the application calls this module yet (phase 1 of the integration: the module and
its tests are in the build, the receive and transmit paths are not hooked up).

A picture is sent as the values of the coefficients of a lapped transform (MLT) on OFDM carriers: no bits, no constellation, the values are
the amplitudes of the I and Q parts of the carriers. The picture gets better the longer the transmission lasts, so the length is the
operator's choice and a receiver shows a usable picture early. Two modes: **SSB** (300 to 2675 Hz) and **FM** (300 to 2875 Hz, for the
audio of an FM radio). There is no header besides the usual SSTV leader and VIS code (an extended 16 bit code) and two training symbols.

## Files

| file | what it holds |
|---|---|
| `aofdm.h` | the interface (plain C++17, no Qt; FFTW3 double) |
| `aofdm_sched.cpp` | the mode configurations and the **scheduler**: which coefficient goes on which carrier in which symbol, and with how much power |
| `aofdm_image.cpp` | picture <-> coefficients (4:2:0, lapped transform of 8x8 blocks) and the smooth (total variation) decoder |
| `aofdm_modem.cpp` | OFDM symbols, VIS header, clipping and filtering, and the receiver: leader, VIS, training, tracking, equalizer, combining, estimates |
| `aofdm_profile.h` | the power profile (192 numbers). Made by `tools/aofdm-profile.py` |

## What is the on-air format

Change any of these and old and new versions can no longer receive each other:

* the numbers in `aofdm_profile.h`, the configurations in `aofdm_sched.cpp` (carriers, design SNR, clip level, pilot amplitude, VIS codes)
* the scheduler, bit for bit: it uses only `+ - * / sqrt` on doubles, with ties broken by index and a fixed pseudo-random factor, and
  `aofdm_sched.cpp` is compiled with `-ffp-contract=off`. `tests/analogofdm/run.sh` checks golden checksums of the schedule
* the symbol layout (FFT 480, cyclic prefix 60 at 12 kHz, pilots on every 8th carrier, the comb shifting by 4 each symbol) and the
  training symbols (two identical chirps)
* the transform and the coefficient order

The receiver's estimator (the prior, the smooth decoder) is not part of the format: it can get better without a new mode.

## Tests

`tests/analogofdm/run.sh` builds `tests/analogofdm/build/ofdmloop` and runs about 25 checks in about a minute: carrier offset, late start,
sound card clock error, HF fading, SNR, progressive order, block structure, the FM chain with a deviation limiter, golden checksums, and
that the application itself decodes nothing from this audio.

The VIS codes (`0x1923`, `0x1A23`) are provisional.
