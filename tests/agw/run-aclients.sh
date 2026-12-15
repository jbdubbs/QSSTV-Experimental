#!/bin/bash
# Dire Wolf's aclients (an independent AGWPE program) connects to the AGWPE port and must show the Mic-E packet.
#   tests/agw/run-aclients.sh      (needs the direwolf package for aclients)
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../../src"
QT=${QT_INCLUDE:-/usr/include/qt6}
OUT=$(mktemp -d)
trap 'kill $(jobs -p) 2>/dev/null; rm -rf "$OUT"' EXIT
MOC=${MOC:-/usr/lib64/qt6/libexec/moc}
for h in aprsserver agwserver; do "$MOC" -I"$QT" -I"$QT/QtCore" "$SRC/aprs/$h.h" -o "$OUT/moc_$h.cpp"; done
g++ -O2 -fPIC -std=gnu++17 -I"$SRC/aprs" -I"$OUT" -isystem "$QT" -isystem "$QT/QtCore" -isystem "$QT/QtNetwork" \
    -o "$OUT/sender" "$HERE/sender.cpp" "$SRC/aprs/ax25.cpp" "$SRC/aprs/mice.cpp" "$SRC/aprs/agwframes.cpp" "$SRC/aprs/aprsserver.cpp" "$SRC/aprs/agwserver.cpp" \
    "$OUT/moc_aprsserver.cpp" "$OUT/moc_agwserver.cpp" -lQt6Core -lQt6Network
PORT=$((20000+RANDOM%9000))
"$OUT/sender" $PORT 2>"$OUT/sender.log" &
SENDER=$!
until grep -q listening "$OUT/sender.log" 2>/dev/null; do sleep 0.1; done
( cd "$OUT" && timeout 7 aclients 127.0.0.1:$PORT=QSSTV > "$OUT/aclients.out" 2>&1 ) || true
wait $SENDER || { echo "FAIL: sender ended with $?"; cat "$OUT/sender.log"; exit 1; }
cat "$OUT/aclients.out"
if grep -q "W1AW-7" "$OUT/aclients.out"; then echo "ok   aclients showed the Mic-E packet from W1AW-7"; else echo "FAIL: aclients did not show the packet"; exit 1; fi
