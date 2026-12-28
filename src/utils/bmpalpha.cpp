#include "bmpalpha.h"

#include <QByteArray>
#include <QFile>
#include <QtEndian>

namespace
{
const qint64 maxPixels = 64LL * 1024 * 1024;

//! the bit position of a mask that covers exactly one byte of the pixel, -1 for any other mask
int byteShift(quint32 mask)
{
  for (int shift = 0; shift < 32; shift += 8)
    if (mask == (0xffu << shift)) return shift;
  return -1;
}
}

QImage readBmp32(const QString &fileName)
{
  QFile f(fileName);
  if (!f.open(QIODevice::ReadOnly)) return QImage();
  // file header (14 bytes), then the info header, which may be followed by the color masks
  const QByteArray head = f.read(14 + 124 + 16);
  if (head.size() < 14 + 40 || !head.startsWith("BM")) return QImage();
  const uchar *d = reinterpret_cast<const uchar *>(head.constData());
  auto u32 = [d](int at) { return qFromLittleEndian<quint32>(d + at); };

  const qint64 dataOffset = u32(10);
  const quint32 headerSize = u32(14);
  if (headerSize != 40 && headerSize != 52 && headerSize != 56 && headerSize != 108 && headerSize != 124) return QImage();
  const qint64 width = qint32(u32(18));
  const qint64 signedHeight = qint32(u32(22));
  const bool topDown = signedHeight < 0;
  const qint64 height = topDown ? -signedHeight : signedHeight;
  const quint16 bits = qFromLittleEndian<quint16>(d + 28);
  const quint32 compression = u32(30);   // 0 = none, 3 = color masks, 6 = color and alpha masks
  if (bits != 32 || (compression != 0 && compression != 3 && compression != 6)) return QImage();
  if (width <= 0 || height <= 0 || width > maxPixels / height) return QImage();

  quint32 red = 0x00ff0000u, green = 0x0000ff00u, blue = 0x000000ffu, alpha = 0;
  if (compression != 0)
    {
      // the masks follow a 40-byte header, or are fields at the same place in a longer one
      if (head.size() < 14 + 40 + 16) return QImage();
      red = u32(14 + 40);
      green = u32(14 + 44);
      blue = u32(14 + 48);
      if (headerSize >= 56 || compression == 6) alpha = u32(14 + 52);
    }
  const int rs = byteShift(red), gs = byteShift(green), bs = byteShift(blue);
  if (rs < 0 || gs < 0 || bs < 0 || (red | green | blue) != (red ^ green ^ blue)) return QImage();
  // where the file names no alpha mask, the byte that holds no color is the alpha
  if (alpha == 0 && (compression == 0 || headerSize < 56)) alpha = ~(red | green | blue);
  const int as = alpha ? byteShift(alpha) : -1;
  if (alpha && (as < 0 || (alpha & (red | green | blue)))) return QImage();

  const qint64 rowBytes = width * 4;
  if (dataOffset < 14 + qint64(headerSize) || dataOffset + rowBytes * height > f.size() || !f.seek(dataOffset)) return QImage();
  QImage img(int(width), int(height), QImage::Format_ARGB32);
  if (img.isNull()) return QImage();
  bool anyAlpha = false;
  for (int row = 0; row < height; row++)
    {
      QRgb *out = reinterpret_cast<QRgb *>(img.scanLine(topDown ? row : int(height) - 1 - row));
      if (f.read(reinterpret_cast<char *>(out), rowBytes) != rowBytes) return QImage();
      for (int x = 0; x < width; x++)
        {
          const quint32 v = qFromLittleEndian<quint32>(out + x);
          const int a = as < 0 ? 0 : int((v >> as) & 0xff);
          anyAlpha |= a != 0;
          out[x] = qRgba((v >> rs) & 0xff, (v >> gs) & 0xff, (v >> bs) & 0xff, a);
        }
    }
  if (!anyAlpha)
    for (int row = 0; row < height; row++)
      {
        QRgb *out = reinterpret_cast<QRgb *>(img.scanLine(row));
        for (int x = 0; x < width; x++) out[x] |= 0xff000000u;
      }
  return img;
}
