#ifndef BMPALPHA_H
#define BMPALPHA_H

#include <QImage>
#include <QString>

/*!
  Reads a 32-bit BMP with its alpha channel (#254).

  Qt gives transparency only for the newer BMP headers (V4, V5). Many programs put the alpha in the fourth byte of a
  BMP with the plain 40-byte header, which Qt reads as fully opaque, and Qt cannot read the 56-byte header at all.

  A file whose fourth bytes are all zero has no alpha channel and comes out opaque.

  Returns a null image for every other file (not a BMP, not 32 bits, unusual color masks, damaged): use QImageReader.
*/
QImage readBmp32(const QString &fileName);

#endif
