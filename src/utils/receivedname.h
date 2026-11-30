#ifndef RECEIVEDNAME_H
#define RECEIVEDNAME_H

// Names and sizes that arrive from the air (issue #220). A DRM transmitter chooses the file name of the object it sends; the receiver
// joins it onto the receive directory, so a name such as "../../.config/app/app.conf" wrote outside that directory. Every name from
// a received header goes through receivedFileName() first, and the result is only ever a plain file name.

#include <QDir>
#include <QFileInfo>
#include <QString>

// The longest object accepted from the air, and the longest file name.
static const int RECEIVED_MAX_OBJECT_BYTES = 16 * 1024 * 1024;
static const int RECEIVED_MAX_NAME_CHARS = 128;

// A received name reduced to a plain file name: whatever follows the last '/' or '\', without control characters, ':' or a
// leading dot (a hybrid transmission's ".de" prefix is the one dot that stays). Empty when nothing usable is left.
inline QString receivedFileName(const QString &raw)
{
  QString name = raw;
  const int cut = qMax(name.lastIndexOf(QLatin1Char('/')), name.lastIndexOf(QLatin1Char('\\')));
  if (cut >= 0) name = name.mid(cut + 1);
  QString out;
  out.reserve(name.size());
  for (const QChar c : name)
    {
      if (c.unicode() < 0x20 || c.unicode() == 0x7f || c == QLatin1Char(':') || c == QChar(0xfffd)) continue;
      out.append(c);
    }
  out = out.trimmed();
  if (!out.startsWith(QLatin1String(".de"))) while (out.startsWith(QLatin1Char('.'))) out.remove(0, 1);
  if (out == QLatin1String("..") || out == QLatin1String(".")) return QString();
  return out.left(RECEIVED_MAX_NAME_CHARS);
}

// True when path, joined onto dir, stays inside dir.
inline bool receivedPathInside(const QString &dir, const QString &path)
{
  const QString d = QDir::cleanPath(QDir(dir).absolutePath());
  const QString p = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
  return p.startsWith(d + QLatin1Char('/'));
}

#endif // RECEIVEDNAME_H
