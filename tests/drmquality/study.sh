#!/bin/sh
# Build and run the DRM Quality calibration study (#219). Needs Qt6 Core/Gui, libopenjp2, libavif; ssimulacra2 for study.py.
#   tests/drmquality/study.sh <outdir> <image> [image ...]
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../../src"
QT=${QT_INCLUDE:-/usr/include/qt6}
BIN=${TMPDIR:-/tmp}/drmquality-study.$$
MOC=${MOC:-$(command -v moc-qt6 || echo /usr/lib64/qt6/libexec/moc)}
trap 'rm -f "$BIN" "$BIN.moc.cpp"' EXIT
cd "$SRC"
"$MOC" utils/jp2io.h -o "$BIN.moc.cpp"
g++ -O2 -fPIC -std=gnu++17 -w -I"$HERE/../jp2io/stubs" -Iutils -I"$QT" -I"$QT/QtCore" -I"$QT/QtGui" \
    -DHAVE_LIBAVIF $(pkg-config --cflags libopenjp2 libavif) \
    -o "$BIN" "$HERE/study.cpp" utils/avifenc.cpp utils/jp2io.cpp utils/color.cpp "$BIN.moc.cpp" \
    $(pkg-config --libs libopenjp2 libavif) -lQt6Gui -lQt6Core
QT_QPA_PLATFORM=offscreen "$BIN" "$@"
