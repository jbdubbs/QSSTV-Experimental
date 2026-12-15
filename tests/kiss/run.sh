#!/bin/sh
# Tests of the KISS port for APRS programs (#241): the KISS framing and the TCP server with real sockets (see test.cpp).
# Builds a small standalone binary; needs Qt6 Core and Network headers.
#   tests/kiss/run.sh
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../../src"
QT=${QT_INCLUDE:-/usr/include/qt6}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
cd "$OUT"
moc -I"$SRC/aprs" -I"$QT" -I"$QT/QtCore" "$SRC/aprs/kissserver.h" -o "$OUT/moc_kissserver.cpp" 2>/dev/null || /usr/lib64/qt6/libexec/moc -I"$QT" -I"$QT/QtCore" "$SRC/aprs/kissserver.h" -o "$OUT/moc_kissserver.cpp"
g++ -O2 -fPIC -std=gnu++17 -Wall -Wextra -Wno-unused-parameter -I"$SRC/aprs" -I"$OUT" \
    -isystem "$QT" -isystem "$QT/QtCore" -isystem "$QT/QtNetwork" \
    -o "$OUT/kisstest" "$HERE/test.cpp" "$SRC/aprs/ax25.cpp" "$SRC/aprs/mice.cpp" "$SRC/aprs/kissserver.cpp" "$OUT/moc_kissserver.cpp" -lQt6Core -lQt6Network
"$OUT/kisstest"
