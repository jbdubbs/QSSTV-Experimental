#!/bin/sh
# Tests of the serial KISS output for APRS programs (#241): src/aprs/kissserial.cpp against a pseudo terminal pair (see test.cpp).
# Builds a small standalone binary; needs Qt6 Core and SerialPort headers.
#   tests/kissserial/run.sh
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../../src"
QT=${QT_INCLUDE:-/usr/include/qt6}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
cd "$OUT"
MOC=${MOC:-/usr/lib64/qt6/libexec/moc}
"$MOC" -I"$QT" -I"$QT/QtCore" "$SRC/aprs/kissserial.h" -o "$OUT/moc_kissserial.cpp"
g++ -O2 -fPIC -std=gnu++17 -Wall -Wextra -Wno-unused-parameter -I"$SRC/aprs" -I"$OUT" \
    -isystem "$QT" -isystem "$QT/QtCore" -isystem "$QT/QtSerialPort" -isystem "$QT/QtTest" \
    -o "$OUT/kissserialtest" "$HERE/test.cpp" "$SRC/aprs/ax25.cpp" "$SRC/aprs/mice.cpp" "$SRC/aprs/kissserial.cpp" "$OUT/moc_kissserial.cpp" \
    -lQt6Core -lQt6SerialPort -lQt6Test
"$OUT/kissserialtest"
