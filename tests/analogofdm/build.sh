#!/bin/sh
# Builds ./build/ofdmloop: the analog OFDM modes (src/analogofdm) with the test harness, the receive downsampler of the application and
# the metrics and stubs of tests/jb60_loopback.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
OUT=${OUT:-$HERE/build}
mkdir -p "$OUT"
QT=${QT_INCLUDE:-/usr/include/qt6}
nice -n 19 g++ -O2 -fPIC -std=gnu++17 -w -ffp-contract=off -DQT_NO_DEBUG -DIMAGE_DIR="\"$REPO/tests/jb60_loopback/images\"" \
    -I"$REPO/src/analogofdm" -I"$HERE" -I"$REPO/tests/jb60_loopback" -I"$REPO/tests/jb60_loopback/stubs" \
    -I"$REPO/src" -I"$REPO/src/utils" -I"$REPO/src/dsp" -I"$REPO/src/config" \
    -I"$QT" -I"$QT/QtCore" -I"$QT/QtGui" -I"$QT/QtWidgets" \
    -o "$OUT/ofdmloop" "$HERE/ofdmloop.cpp" "$HERE/transform_test.cpp" \
    "$REPO/src/analogofdm/aofdm_sched.cpp" "$REPO/src/analogofdm/aofdm_image.cpp" "$REPO/src/analogofdm/aofdm_modem.cpp" "$REPO/src/analogofdm/aofdm_preview.cpp" \
    "$REPO/src/dsp/downsamplefilter.cpp" \
    -lQt6Widgets -lQt6Gui -lQt6Core -lfftw3
echo "built $OUT/ofdmloop"
