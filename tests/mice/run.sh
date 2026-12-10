#!/bin/sh
# Tests of src/aprs: the Mic-E encoder and decoder and the 1200 baud AFSK receiver (see test.cpp). Builds a small standalone binary;
# needs Qt6 Core headers.
#   tests/mice/run.sh
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../../src"
QT=${QT_INCLUDE:-/usr/include/qt6}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
g++ -O2 -fPIC -std=gnu++17 -Wall -Wextra -Wno-unused-parameter -I"$SRC/aprs" \
    -isystem "$QT" -isystem "$QT/QtCore" \
    -o "$OUT/micetest" "$HERE/test.cpp" "$SRC/aprs/ax25.cpp" "$SRC/aprs/mice.cpp" "$SRC/aprs/afskrx.cpp" -lQt6Core
"$OUT/micetest"
