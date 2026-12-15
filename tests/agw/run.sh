#!/bin/sh
# Tests of the AGWPE output for APRS programs (#241): the frames and the server with real sockets (see test.cpp).
# Builds a small standalone binary; needs Qt6 Core and Network headers.
#   tests/agw/run.sh
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../../src"
QT=${QT_INCLUDE:-/usr/include/qt6}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
cd "$OUT"
MOC=${MOC:-/usr/lib64/qt6/libexec/moc}
for h in aprsserver agwserver; do "$MOC" -I"$QT" -I"$QT/QtCore" "$SRC/aprs/$h.h" -o "$OUT/moc_$h.cpp"; done
g++ -O2 -fPIC -std=gnu++17 -Wall -Wextra -Wno-unused-parameter -I"$SRC/aprs" -I"$OUT" \
    -isystem "$QT" -isystem "$QT/QtCore" -isystem "$QT/QtNetwork" \
    -o "$OUT/agwtest" "$HERE/test.cpp" "$SRC/aprs/ax25.cpp" "$SRC/aprs/mice.cpp" "$SRC/aprs/agwframes.cpp" "$SRC/aprs/aprsserver.cpp" "$SRC/aprs/agwserver.cpp" \
    "$OUT/moc_aprsserver.cpp" "$OUT/moc_agwserver.cpp" -lQt6Core -lQt6Network
"$OUT/agwtest"
