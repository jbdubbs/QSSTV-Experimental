#ifndef NOISEREDUCE_H
#define NOISEREDUCE_H

/**
  \file noisereduce.h
  \brief noise reduction for received analog SSTV pictures (issue #218), the Qt side of nrnet

  A small neural network (src/nr/nrnet.h, weights in the resource :/nr/weights.bin) that was trained on pictures of our own transmitter with the
  kind of noise a weak signal gives (tools/nr). It runs on the CPU, in a fraction of a second to a few seconds for the largest pictures, and
  is meant for a picture that is already saved: the saved picture is never changed, the result is a copy named <name>_clean.<ext>.
  The strength follows the noise measured in the picture itself, a clean picture comes out as it went in.
*/

#include <QImage>
#include <QString>

namespace noiseReduce
{
/** the network is part of the program: false only if the resource is damaged */
bool available();

/** the cleaned copy of a picture (any QImage format; the result is RGB32 and as large as the picture). Blocks, so call it from a worker thread;
    it uses up to 4 threads of its own. A null image if the picture is null or too small (under 4 pixels a side) or the network is missing. */
QImage clean(const QImage &src);

/** noise level (standard deviation, 0..1) of the picture, as the network sees it; 0.01 is a good picture, 0.05 a poor one, 0.1 very noisy */
double noiseLevel(const QImage &src);

/** the name of the cleaned copy of a picture: dir/name_clean.ext (the same name if it already ends in _clean) */
QString cleanedName(const QString &fileName);

/** clean the picture in inFile and save it as outFile (format from the suffix); empty string when it worked, else the reason it did not */
QString cleanFile(const QString &inFile,const QString &outFile);
}

#endif
