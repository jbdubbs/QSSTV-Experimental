#!/bin/bash
# Dire Wolf's kissutil (an independent KISS client) connects to the KISS port and must show the Mic-E packet.
#   tests/kiss/run-kissutil.sh      (needs the direwolf package for kissutil)
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../../src"
QT=${QT_INCLUDE:-/usr/include/qt6}
OUT=$(mktemp -d)
trap 'kill $(jobs -p) 2>/dev/null; rm -rf "$OUT"' EXIT
MOC=${MOC:-/usr/lib64/qt6/libexec/moc}
for h in aprsserver kissserver; do "$MOC" -I"$QT" -I"$QT/QtCore" "$SRC/aprs/$h.h" -o "$OUT/moc_$h.cpp"; done
g++ -O2 -fPIC -std=gnu++17 -I"$SRC/aprs" -I"$OUT" -isystem "$QT" -isystem "$QT/QtCore" -isystem "$QT/QtNetwork" \
    -o "$OUT/sender" "$HERE/sender.cpp" "$SRC/aprs/ax25.cpp" "$SRC/aprs/mice.cpp" "$SRC/aprs/aprsserver.cpp" "$SRC/aprs/kissserver.cpp" "$OUT/moc_aprsserver.cpp" "$OUT/moc_kissserver.cpp" -lQt6Core -lQt6Network
PORT=$((20000+RANDOM%9000))
mkdir -p "$OUT/rx" "$OUT/tx"
"$OUT/sender" $PORT 2>"$OUT/sender.log" &
SENDER=$!
until grep -q listening "$OUT/sender.log" 2>/dev/null; do sleep 0.1; done
( cd "$OUT" && timeout 6 kissutil -h 127.0.0.1 -p $PORT -v -o "$OUT/rx" -f "$OUT/tx" > "$OUT/kissutil.out" 2>&1 ) || true
wait $SENDER || { echo "FAIL: sender ended with $?"; cat "$OUT/sender.log"; exit 1; }
cat "$OUT/kissutil.out"
if grep -q "W1AW-7>SS2UVT" "$OUT/kissutil.out" || grep -rq "W1AW-7>SS2UVT" "$OUT/rx"; then echo "ok   kissutil received the Mic-E packet from W1AW-7"; else echo "FAIL: kissutil did not show the packet"; exit 1; fi
