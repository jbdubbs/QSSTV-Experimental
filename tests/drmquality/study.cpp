// Calibration study for the DRM Quality slider (#219): for each picture, scaled to 640 px and 1280 px wide, encode with
// AVIF at many qualities and JPEG 2000 by ratio (a PSNR target was tried too and rejected: no more even across pictures, harsh on dark ones); write every decoded result as a PNG plus a manifest, so a
// perceptual metric (ssimulacra2) can be run over them afterwards (tests/drmquality/study.py).
//   study <outdir> <image> [image ...]
#include "jp2io.h"
#include "avifenc.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <cstdio>

int main(int argc, char **argv)
{
  QCoreApplication app(argc, argv);
  if (argc < 3 || !avifWriteSupported()) { printf("usage: study <outdir> <image>...  (needs libavif)\n"); return 1; }
  QDir out(argv[1]);
  out.mkpath(".");
  FILE *man = fopen(qPrintable(out.filePath("manifest.tsv")), "w");
  fprintf(man, "case\tsource\tcodec\tparam\tbytes\tw\th\tms\tref\tdec\n");
  const int widths[] = {640, 1280};
  QVector<int> avifQ = {2, 5, 8, 12, 16, 20, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70, 75, 80, 85, 90, 95};
  const bool fine = qEnvironmentVariableIsSet("STUDY_FINE");   // AVIF only, every even quality: the table of the Quality slider is read off this
  if (fine) {avifQ.clear(); for (int q = 2; q <= 96; q += 2) avifQ << q;}
  const int ratios[] = {300, 200, 150, 120, 100, 80, 60, 50, 40, 30, 25, 20, 16, 12, 10, 8, 6, 5, 4, 3, 2};
  int n = 0;
  for (int a = 2; a < argc; a++) {
    QImage full = QImage(argv[a]).convertToFormat(QImage::Format_RGB32);
    if (full.isNull()) { fprintf(stderr, "cannot load %s\n", argv[a]); continue; }
    for (int w : widths) {
      if (full.width() < w && w != widths[0]) continue;
      QImage src = full.width() > w ? full.scaledToWidth(w, Qt::SmoothTransformation) : full;
      QString tag = QString("%1_%2").arg(QFileInfo(argv[a]).completeBaseName()).arg(src.width());
      QString ref = out.filePath(tag + "_ref.png");
      src.save(ref);
      auto rec = [&](const char *codec, double param, const QByteArray &data, const QImage &dec, qint64 ms) {
        if (data.isEmpty() || dec.isNull()) return;
        QString f = out.filePath(QString("c%1.png").arg(n));
        dec.convertToFormat(QImage::Format_RGB32).save(f);
        fprintf(man, "c%d\t%s\t%s\t%g\t%d\t%d\t%d\t%lld\t%s\t%s\n", n, qPrintable(tag), codec, param, (int)data.size(),
                src.width(), src.height(), (long long)ms, qPrintable(ref), qPrintable(f));
        fflush(man);
        n++;
      };
      QElapsedTimer t;
      for (int q : avifQ) {
        t.start();
        QByteArray d = avifEncodeQuality(src, q, src.width() * src.height() > 200000 ? 6 : 5, 444);
        qint64 ms = t.elapsed();
        rec("avif", q, d, avifDecode(d), ms);
      }
      for (int r : ratios) {
        if (fine) break;
        jp2IO jp; QImage dec; int sz = 0;
        t.start();
        QByteArray d = jp.encode(src, dec, sz, r);
        rec("jp2ratio", r, d, dec, t.elapsed());
      }
      fprintf(stderr, "done %s\n", qPrintable(tag));
    }
  }
  fclose(man);
  return 0;
}
