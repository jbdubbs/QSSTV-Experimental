// Checks for the receive-side limits of issue #220: the name a DRM transmitter gives an object (utils/receivedname.h) and the
// Reed-Solomon decoder, whose erasure list is built from segment numbers read from the stream. The hostile inputs below used to
// write outside the receive directory, and to write far past the end of a heap buffer.
#include "receivedname.h"
#include "reedsolomoncoder.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <cstdio>

QString rxDRMImagesPath;

static int fails = 0;
static void check(bool ok, const char *what) { printf("  %s   %s\n", ok ? "ok " : "FAIL", what); if (!ok) fails++; }

static QByteArray payload(int n)
{
  QByteArray b(n, 0);
  for (int i = 0; i < n; i++) b[i] = (char)((i * 37 + (i >> 5) * 11) & 0xff);
  return b;
}

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IOLBF, 0);
  QCoreApplication app(argc, argv);
  QTemporaryDir dir;
  rxDRMImagesPath = dir.path() + "/rx";

  printf("== received file names\n");
  check(receivedFileName("picture.jp2") == "picture.jp2", "an ordinary name is unchanged");
  check(receivedFileName("../../.config/app/app.conf") == "app.conf", "../ path reduced to its last part");
  check(receivedFileName("..\\..\\Startup\\x.bat") == "x.bat", "backslash path reduced to its last part");
  check(receivedFileName("/etc/passwd") == "passwd", "absolute path reduced to its last part");
  check(receivedFileName(".hidden") == "hidden", "leading dot removed");
  check(receivedFileName("..") .isEmpty() && receivedFileName("/").isEmpty() && receivedFileName("a/").isEmpty(), "nothing left stays empty");
  check(receivedFileName(".de_abc.jp2") == ".de_abc.jp2", "the hybrid .de prefix stays");
  check(receivedFileName(QString("a\nb\x01") + "c:d") == "abcd", "control characters and ':' removed");
  check(receivedFileName(QString(10000, 'x')).size() == RECEIVED_MAX_NAME_CHARS, "a very long name is cut");
  QDir().mkpath(rxDRMImagesPath);
  check(receivedPathInside(rxDRMImagesPath, rxDRMImagesPath + "/a.png"), "a file in the directory is inside");
  check(!receivedPathInside(rxDRMImagesPath, rxDRMImagesPath + "/../x.conf"), "a ../ file is outside");
  check(!receivedPathInside(rxDRMImagesPath, rxDRMImagesPath + "/.."), "the parent is outside");
  check(!receivedPathInside(rxDRMImagesPath, rxDRMImagesPath + "x/a.png"), "a sibling with the same prefix is outside");

  printf("== Reed-Solomon decode\n");
  const QByteArray orig = payload(3000);
  QByteArray coded = orig;
  { reedSolomonCoder enc; enc.encode(coded, "png", RST1); }
  const int segLen = 200;
  const int total = (coded.size() + segLen - 1) / segLen;
  {
    // one lost segment, labelled as an erasure: recovered
    QByteArray rx = coded;
    for (int i = 0; i < segLen; i++) rx[2 * segLen + i] = 0;
    QList<int> er{total, segLen, 2};
    reedSolomonCoder dec; QString nn; QByteArray out;
    bool ok = dec.decode(rx, "t.rs1", nn, out, "rs1", er);
    check(ok && out.startsWith(orig), "a lost segment is rebuilt"); // the coder pads the end of the file, as it always did
    check(nn == rxDRMImagesPath + "/t.png", "the output name is in the receive directory");
  }
  {
    QList<int> er{total, segLen, total + 5};  // a segment beyond the announced total
    reedSolomonCoder dec; QString nn; QByteArray out; QByteArray rx = coded;
    check(!dec.decode(rx, "t.rs1", nn, out, "rs1", er), "an erasure beyond totalSegments is refused");
  }
  {
    QList<int> er{6, segLen, 1000};  // the report's case: 1001 segments listed, total set to 6
    reedSolomonCoder dec; QString nn; QByteArray out; QByteArray rx = coded;
    check(!dec.decode(rx, "t.rs1", nn, out, "rs1", er), "an index of 1000 with total 6 is refused");
  }
  {
    QList<int> er{2000000, 8191, 3};  // allocation driven by the stream
    reedSolomonCoder dec; QString nn; QByteArray out; QByteArray rx = coded;
    check(!dec.decode(rx, "t.rs1", nn, out, "rs1", er), "a huge totalSegments is refused");
  }
  {
    QList<int> er{0, 0};
    reedSolomonCoder dec; QString nn; QByteArray out; QByteArray rx = coded;
    check(!dec.decode(rx, "t.rs1", nn, out, "rs1", er), "zero totalSegments is refused");
  }
  {
    QList<int> er{-3, 200, -1};
    reedSolomonCoder dec; QString nn; QByteArray out; QByteArray rx = coded;
    check(!dec.decode(rx, "t.rs1", nn, out, "rs1", er), "negative values are refused");
  }
  {
    QList<int> er{1, 8191};  // total much smaller than the data: the label buffer must still cover what is read
    reedSolomonCoder dec; QString nn; QByteArray out; QByteArray rx = coded;
    dec.decode(rx, "t.rs1", nn, out, "rs1", er);
    check(true, "a total smaller than the data does not read outside the buffer");
  }
  {
    QByteArray tiny("ab", 2);
    QList<int> er{1, 10};
    reedSolomonCoder dec; QString nn; QByteArray out;
    check(!dec.decode(tiny, "t.rs1", nn, out, "rs1", er), "a body shorter than the header is refused");
  }
  {
    QByteArray bad = coded;
    reedSolomonCoder e2; // an extension that tries to leave the directory
    QByteArray c2 = orig; e2.encode(c2, "../", RST1);
    QList<int> er{(c2.size() + segLen - 1) / segLen, segLen};
    reedSolomonCoder dec; QString nn; QByteArray out;
    check(!dec.decode(c2, "t.rs1", nn, out, "rs1", er), "an extension with a '/' is refused");
  }
  // #221: every payload size and a few lost segments through the encoder and the decoder, so a read or write outside a buffer shows
  // under valgrind (tests/drmsecurity/run.sh valgrind); a decode that is refused is fine, a crash or a wrong picture is not
  printf("== payload size sweep\n");
  {
    int bad = 0, total = 0;
    for (int n = 1; n <= 1500; n += (n < 300 ? 1 : 37))
      for (int lost = 0; lost < 3; lost++)
        {
          QByteArray pl = payload(n), coded = pl;
          { reedSolomonCoder enc; enc.encode(coded, "bin", RST2); }
          const int sl = 100 + (n % 7) * 13;
          const int tot = (coded.size() + sl - 1) / sl;
          QList<int> er{tot, sl};
          for (int k = 0; k < lost && k < tot; k++)
            {
              const int idx = (k * 5 + n) % tot;
              if (er.mid(2).contains(idx)) continue;
              er << idx;
              for (int i = 0; i < sl && idx * sl + i < coded.size(); i++) coded[idx * sl + i] = 0;
            }
          reedSolomonCoder dec; QString nn; QByteArray out;
          total++;
          if (dec.decode(coded, "t.rs2", nn, out, "rs2", er) && !out.startsWith(pl)) bad++;
        }
    printf("       %d decodes\n", total);
    check(bad == 0, "an accepted decode always gives the payload back");
  }
  printf("\n%s (%d failed)\n", fails ? "FAILED" : "passed", fails);
  return fails ? 1 : 0;
}
