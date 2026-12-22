# QSSTV-Experimental

<p align="center">
  <img src="src/icons/qsstvsplash.png" alt="QSSTV-Experimental splash screen" width="560">
</p>

QSSTV-Experimental is an amateur-radio program for sending and receiving **SSTV** (slow-scan television) and **HAMDRM / DSSTV**
(digital SSTV) pictures using a sound card. It is compatible with most of MMSSTV and EasyPal.  Substantial changes have been made versus upstream QSSTV.

It is a fork of **QSSTV 9.5.11**, written by **Johan Maes, ON4QZ** (copyright 2000-2019, <https://www.qsl.net/o/on4qz>).
The HAMDRM software in QSSTV is based on RX/TXAMADRM by **PA0MBO**. Further contributions to the Qt6/macOS/FreeBSD
porting and fixes came from Jörg Wunsch (DL8DTL), Daniele Forsi, hspil, Ruxton, AsciiWolf, Barry de Graaff, Greg Tangey and
Sam Saccone.

The credits of the original QSSTV (<https://www.qsl.net/o/on4qz/qsstv/faq.html#Credits>) also thank VK4AES (Erik) for his
program EasyPal, which Johan Maes used extensively during testing: BSR and Hybrid mode were made compatible with EasyPal.
They thank David (KI6ZHD), Guido (ON4BAG), Franco (IW2DHW), Richard (KF5OIM),
Gilles (VE2GQF), Murry (VE9MB), Claude (F5BAI), Al (W2ADS), David (F4BPP) for the installation tutorials, all users of QSSTV, and
everyone who packages it for a distribution or suggested a feature. We add our thanks.

This program is based in part on QSSTV and, like it, is released under the GNU GPL v3 (see `COPYING` and `LICENSE`).

## Original QSSTV Features

- Receive and transmit SSTV in the common mode families: Martin, Scottie, Robot, PD, Wraase SC2, Pasokon, AVT, BW, FAX480, and the MP/MR/ML/MC families
- HAMDRM (DSSTV) receive and transmit
- Image gallery for received and transmitted pictures
- Image viewer for gallery pictures
- TX templates with macros, text and image items; stock and template libraries
- Image import and export in PNG, JPEG, GIF, BMP and JPEG 2000
- Rig control through Hamlib, CAT, serial (RTS/DTR), CM108 GPIO (Linux, Windows, macOS) and VOX PTT, and XML-RPC remote control
- CW identification, FSK ID, and a waterfall / spectrum / scope display

## Changes versus upstream QSSTV 9.5.11

### Platforms

- **Windows** (64-bit, 10 1809 or later, or 11)
- **Linux AppImage** (x86_64/arm64 - Ubuntu 24.04, Fedora 40 or similar and later; needs glibc 2.39 or newer)
- **Linux .deb and .rpm** (x86_64/arm64 - Debian 13, Ubuntu 26.04 LTS, Fedora 41 and later; they use the distribution's own Qt 6, so older releases such as Ubuntu 24.04 use the AppImage)
- **macOS** (macOS 15 or later, Intel or Apple Silicon; tested by several users and working. Bug reports are welcome)
- **Android** (10 or later)

### What's New?

#### Receive

- **Much better receiver** - weak pictures start far more often (VIS and sync-pulse detection), fading and noise no longer split or invent pictures; matches or exceeds MMSSTV 1.13
- **Noise reduction (experimental)** - saves a denoised copy of the received SSTV image.  Fast (built-in) or Quality (SCUNet) modes.
- **Quality Enhance options** - noise blanker, averaged-phase demodulator and a selectable Picture filter (Standard / Sharp / Sharpest)
- **Auto slant** - corrects a sound clock or transmitter off by up to 4%, as MMSSTV does
- **Sample-rate calibration** - from WWV time ticks, NTP, or the slant of a received picture
- **Decode from audio files** - WAV, MP3, FLAC, OGG, AAC, at about 10x real time, from the GUI (*File > Decode SSTV From File...*) or headless
- **Automatic Picture Reporting Network** - Transmissions can carry GPS info in the form of a packet mic-e burst, which is received and stored with the image, as well as relayed to APRS mapping programs like PinPoint, UIView, or YAAC.  Described by WA8LMF.

#### Transmit

- **New Experimental SSTV modes** - *JB60* (~61 s, 640x496 color) and *PD120W* (16:9 widescreen PD120)
- **Grids, pan and zoom** - 1x2, 2x1 and 2x2 stitched pictures on the larger modes and DRM, with exact framing before sending
- **WA8LMF Beacon** - sends a webcam picture (or the picture on the tab) at an interval, with Pause/Resume and Send now
- **GPS in templates** - a serial GPS fills in coordinates, grid square and an internet city/state lookup; optional Mic-E position burst after each transmission
- **CM108 GPIO PTT** - push-to-talk through a CM108 or CM119 USB interface (Allscan URI, Masters Communications DRA, etc)
- **Drag and drop** - pictures onto the TX picture and TX Stock, templates onto the Templates page

#### DRM (digital SSTV)

- **Progressive reception** - previews as the picture arrives, improving over time
- **AVIF encoding** - shorter transmissions at higher quality
- **4.8 kHz bandwidth** - for VHF/UHF FM data-port radios (not for HF)

#### Templates, gallery and images

- **New template editor** - undo/redo, snapping, gradients, shadows, layers, text that shrinks to fit, macro palette, starter templates and a size preview on every mode; imports MMSSTV templates
- **Gallery and viewer** - multi-select, zoom and pan, clipboard copy and paste
- **WebP, AVIF and HEIC** - with EXIF orientation applied on import

#### Platforms and everything around the program

- **Android app** - receive, transmit, gallery, template editor, DRM, GPS and CAT on a phone or tablet. 90% of desktop functionality.
- **All desktop platforms**, Windows x86, Linux x86 + arm, MacOS x86 + Apple Silicon; the program announces new releases
- **Command line** - `--listen`, `--batch`, `--encode`, `--denoise` and `--audio-info` for headless use and scripting
- **ADIF logbook broadcast over UDP**, a separate FSK ID check box (Configuration > ID), desktop theme support, and the User's Guide built in and online

#### And more...

Dozens of bug fixes (audio levels, preamble and postamble tones, CW ID after DRM, crashes when an audio device fails and more), the move from Qt 5/qmake to Qt 6/CMake, new splash and icons, and the full history are on the [Releases page](https://github.com/jbdubbs/QSSTV-Experimental/releases).

## Download a pre-built release

Ready-to-run builds are published on the [Releases page](https://github.com/jbdubbs/QSSTV-Experimental/releases):

- **Linux:** download the `.AppImage`, make it executable (`chmod +x QSSTV-Experimental-*.AppImage`) and run it. DEB and RPM packages require Debian 13 and Fedora 41 due to Qt version.  WILL NOT work on an older distro.  Use the AppImage instead.
- **Windows:** download and run the `-win64.exe` installer. The installer is unsigned, so Windows SmartScreen may warn: choose "More info", then "Run anyway".
- **macOS (experimental):** Released for Intel/Apple Silicon but no testing hardware.  Give it a try, and file an issue if it doesn't work. MacOS 15 or later.
- **Android:** download and side-load the APK from the releases page.  Android 10 or higher.
## User's Guide

The guide is built into the app (**Help > Users Guide**) and also published online at <https://jbdubbs.github.io/QSSTV-Experimental/>.

## Building

See [BUILDING.md](BUILDING.md) for building from source on Linux, Windows and macOS, the AppImage build, and the image-format plugin requirements.

## AI-assisted development disclosure

The original QSSTV by Johan Maes, ON4QZ, contains no AI-generated material. QSSTV-Experimental, this fork, was developed
with extensive AI involvement: AI tools (Anthropic's Claude, via Claude Code) generated or assisted with the
fork's new and changed code, documentation, build/packaging scripts and metadata. Every change has been tested by humans, and
the result was quality-controlled by multiple individuals involved in the project; nothing is released on the basis of AI
output alone.

## License and attribution

QSSTV-Experimental is free software under the GNU GPL v3 (`COPYING`, `LICENSE`). It contains code from QSSTV (Johan Maes, ON4QZ),
RXAMADRM (PA0MBO), the Dream DRM software, Phil Karn's Reed-Solomon codec and others, and bundles Qt, Hamlib, FFTW and image libraries
in binary releases. See [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md) for the full list with licenses; it is also shown in
*Help > About > Third-party licenses...* and installed with every release.

## Thank you!

I'd like to record a special thank you to all the testers of QSSTV-Experimental:

- Stephen WA8LMF (http://wa8lmf.net/) (Extensive Windows SSTV and DRM testing of nearly every test release)
- Rick KC8LOQ (Testing and feedback on several Windows releases)
- Finn KF8GTK (Testing and feedback on Linux releases)
- Jason KF8APM (Testing and feedback on Windows releases)
- ploeffler (Testing, PRs, and ideas)
- barnburner6503 (Testing and bug reports)
