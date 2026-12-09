#ifndef NOISEREDUCE_H
#define NOISEREDUCE_H

/**
  \file noisereduce.h
  \brief noise reduction for received analog SSTV pictures (issue #218), the Qt side of nrnet/nrpost

  The chain of src/nr/nrpost.h: a small neural network (weights :/nr/weights.bin, trained on pictures of our own transmitter with the noise of a
  weak signal, with the outputs of SCUNet as targets), a bilateral filter against the blotches it leaves, and a second small network
  (:/nr/corr.bin) that sharpens edges and text only where a strict edge gate lets it (tools/nr). It runs on the CPU, in a fraction of a second
  to about a second for the largest pictures, and is meant for a picture that is already saved: the saved picture is never changed, the result
  is a copy named <name>_clean.<ext>. The strength of the networks follows the noise measured in the picture itself.
*/

#include "nrpost.h"

#include <QImage>
#include <QString>

namespace noiseReduce
{
/** the network is part of the program: false only if the resource is damaged */
bool available();

/** the cleaned copy of a picture (any QImage format; the result is RGB32 and as large as the picture). Blocks, so call it from a worker thread;
    it uses up to 4 threads of its own. A null image if the picture is null or too small (under 4 pixels a side) or the network is missing.
    confidence: the receiver's confidence map of the picture (Grayscale8, as large as the picture; 0 = not trusted, 255 = trusted), which
    tells the network where the signal faded or static hit; a null image or one of another size = not known. */
QImage clean(const QImage &src,const QImage &confidence=QImage());

/** the saved confidence map of a picture file (confidenceName), or a null image when there is none or it does not fit the picture */
QImage loadConfidence(const QString &pictureFile,const QSize &pictureSize);

/** which steps of the chain after the first network run (the (exp) check boxes on the Receive tab): clean() and cleanFile() use them from
    then on, in every thread. Until it is called they come from the saved settings (stepsFromSettings), so the command line and the phone
    follow what was chosen on the Receive tab. */
void setSteps(const nr::Steps &steps);
nr::Steps steps();
/** the steps as saved in the settings (group RX: nrSmoothing, nrEdgeSharpen, nrLineFill, nrFlatClean, nrTintFix); when not saved, Smoothing
    is off and the other four are on */
nr::Steps stepsFromSettings();

/** the quality of the image chain (desktop only, issue #236): 0 = Fast, the chain above; 1 = High Quality, the downloadable SCUNet module
    (src/nr/scunetmodule.h). clean() uses High Quality only while the module is installed, and falls back to the fast chain when the module
    fails. Until setQualityMode() is called the mode comes from the saved setting RX/qualityMode. Android is always Fast. */
void setQualityMode(int mode);
int qualityMode();
/** true when clean() would use SCUNet now: High Quality chosen and the module installed */
bool usingHighQuality();
/** the reason the last High Quality run fell back to the fast chain, empty when it did not (for a message to the person) */
QString lastHighQualityError();

/** noise level (standard deviation, 0..1) of the picture, as the network sees it; 0.01 is a good picture, 0.05 a poor one, 0.1 very noisy */
double noiseLevel(const QImage &src);

/** the name of the cleaned copy of a picture: dir/name_clean.ext (the same name if it already ends in _clean) */
QString cleanedName(const QString &fileName);

/** the confidence map that goes with a received picture: dir/.confidence/name.png (a hidden folder, so the Gallery does not list it) */
QString confidenceName(const QString &pictureFile);

/** save the confidence map of a received picture next to it (confidenceName); nothing when the map is empty or was never written (all 0) */
bool saveConfidence(const QImage &map,const QString &pictureFile);

/** clean the picture in inFile and save it as outFile (format from the suffix); empty string when it worked, else the reason it did not.
    Uses the confidence map given, else the one saved with the picture (loadConfidence), if any. */
QString cleanFile(const QString &inFile,const QString &outFile,const QImage &confidence=QImage());
}

#endif
