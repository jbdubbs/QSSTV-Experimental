// Direct JPEG 2000 check for utils/jp2io.cpp: encode -> decode round trip (RGB) and truncated-stream
// partial decode, and a one-component (grayscale) file (#220: it used to read comps[1] and comps[2] that do not exist).
// Guards the OpenJPEG API usage (e.g. the bpp -> prec cleanup, #112).
#include "jp2io.h"
#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>
#include <cmath>
#include <cstring>
#include <openjpeg.h>
#include <cstdio>

static int fails = 0;
static void check(bool ok, const char *what) { printf("  %s   %s\n", ok ? "ok " : "FAIL", what); if (!ok) fails++; }

static double psnr(const QImage &a, const QImage &b)
{
  if (a.size() != b.size()) return -1;
  QImage x = a.convertToFormat(QImage::Format_RGB32), y = b.convertToFormat(QImage::Format_RGB32);
  double se = 0;
  for (int j = 0; j < x.height(); j++)
    for (int i = 0; i < x.width(); i++) {
      QRgb p = x.pixel(i, j), q = y.pixel(i, j);
      double d[3] = {double(qRed(p) - qRed(q)), double(qGreen(p) - qGreen(q)), double(qBlue(p) - qBlue(q))};
      for (double v : d) se += v * v;
    }
  se /= 3.0 * x.width() * x.height();
  return se == 0 ? 99 : 10 * std::log10(255.0 * 255.0 / se);
}

// A grayscale (one component) JPEG 2000 file made straight with OpenJPEG: jp2IO::encode always writes color.
static bool writeGrayJp2(const QString &fn, int w, int h)
{
  opj_cparameters_t params;
  opj_set_default_encoder_parameters(&params);
  params.tcp_numlayers = 1;
  params.cp_disto_alloc = 1;
  params.tcp_rates[0] = 1;
  opj_image_cmptparm_t cmp;
  memset(&cmp, 0, sizeof(cmp));
  cmp.dx = cmp.dy = 1; cmp.w = w; cmp.h = h; cmp.prec = 8; cmp.sgnd = 0;
  opj_image_t *img = opj_image_create(1, &cmp, OPJ_CLRSPC_GRAY);
  if (!img) return false;
  img->x0 = img->y0 = 0; img->x1 = w; img->y1 = h;
  for (int i = 0; i < w * h; i++) img->comps[0].data[i] = ((i % w) * 255) / (w - 1);
  opj_codec_t *c = opj_create_compress(OPJ_CODEC_JP2);
  bool ok = opj_setup_encoder(c, &params, img);
  opj_stream_t *st = opj_stream_create_default_file_stream(fn.toLocal8Bit().constData(), OPJ_FALSE);
  ok = ok && st && opj_start_compress(c, img, st) && opj_encode(c, st) && opj_end_compress(c, st);
  if (st) opj_stream_destroy(st);
  opj_destroy_codec(c);
  opj_image_destroy(img);
  return ok;
}

int main(int argc, char **argv)
{
  QCoreApplication app(argc, argv);
  QTemporaryDir dir;
  const int W = 160, H = 120;
  QImage src(W, H, QImage::Format_RGB32);
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++)
      src.setPixel(x, y, qRgb(x * 255 / (W - 1), y * 255 / (H - 1), (x / 16 + y / 16) % 2 ? 200 : 40));

  printf("== RGB encode/decode\n");
  jp2IO jp;
  QImage enc; int size = 0;
  QByteArray data = jp.encode(src, enc, size, 4);
  check(size > 0 && data.size() == size, "encode produced a stream");
  check(data.startsWith(QByteArray("\x00\x00\x00\x0cjP  ", 8)), "stream has the JP2 signature box");
  check(enc.size() == src.size(), "encode's own re-decode has the source size");
  double p = psnr(src, enc);
  printf("       PSNR (encode's re-decode) %.1f dB\n", p);
  check(p > 30, "PSNR > 30 dB at ratio 4");

  QString fn = dir.filePath("t.jp2");
  QFile f(fn); f.open(QIODevice::WriteOnly); f.write(data); f.close();
  jp2IO jd;
  check(jd.check(fn), "check() recognises the file");
  QImage dec = jd.decode(fn);
  p = psnr(src, dec);
  printf("       PSNR (file decode) %.1f dB\n", p);
  check(p > 30, "decode() from file matches the source");
  check(psnr(enc, dec) > 90, "file decode identical to encode's re-decode");

  printf("== higher compression is smaller\n");
  QImage e2; int s2 = 0;
  jp2IO j2; j2.encode(src, e2, s2, 30);
  check(s2 > 0 && s2 < size, "ratio 30 stream smaller than ratio 4");
  p = psnr(src, e2);
  printf("       PSNR (ratio 30) %.1f dB\n", p);
  check(p > 20 && p < 98, "ratio 30 is lossy but still close to the source");

  printf("== truncated stream (partial DRM reception)\n");
  QString tr = dir.filePath("trunc.jp2");
  QFile t(tr); t.open(QIODevice::WriteOnly); t.write(data.left(data.size() * 3 / 4)); t.close();
  jp2IO jt;
  QImage part = jt.decodePartial(tr);
  check(!part.isNull() && part.size() == src.size(), "decodePartial returns a picture of the right size");
  jp2IO jt2;
  check(jt2.decode(tr).isNull(), "strict decode() of the truncated file fails");

  printf("== grayscale (one component) file (#220)\n");
  QString gf = dir.filePath("gray.jp2");
  check(writeGrayJp2(gf, 64, 48), "made a one-component JP2 with OpenJPEG");
  jp2IO jg;
  check(jg.check(gf), "check() recognizes the gray file");
  QImage gray = jg.decode(gf);
  printf("       decoded %dx%d\n", gray.width(), gray.height());
  check(!gray.isNull() && gray.size() == QSize(64, 48), "decode() returns a 64x48 picture instead of crashing");
  if (!gray.isNull())
    {
      QRgb a = gray.pixel(0, 10), b = gray.pixel(63, 10);
      check(qRed(a) == qGreen(a) && qGreen(a) == qBlue(a) && qRed(b) == qGreen(b) && qGreen(b) == qBlue(b), "gray pixels have R = G = B");
      check(qRed(b) > 240 && qRed(a) < 10, "the gradient is intact");
    }
  jp2IO jg2;
  QImage gp = jg2.decodePartial(gf);
  check(!gp.isNull(), "decodePartial() of the gray file works");

  printf("\n%s (%d failed)\n", fails ? "FAILED" : "passed", fails);
  return fails ? 1 : 0;
}
