#!/bin/bash
# The route the issue described, end to end: our serial KISS output -> a relay (the virtual null-modem cable) -> Dire Wolf's kissutil (an
# independent KISS program on the other port) must show the Mic-E packet.
#   tests/kissserial/run-kissutil.sh              (needs the direwolf package for kissutil)
#   RELAY=socat tests/kissserial/run-kissutil.sh  (the cable made with socat, as the User's Guide says; needs socat)
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../../src"
QT=${QT_INCLUDE:-/usr/include/qt6}
OUT=$(mktemp -d)
trap 'kill $(jobs -p) 2>/dev/null; rm -rf "$OUT"' EXIT
MOC=${MOC:-/usr/lib64/qt6/libexec/moc}
"$MOC" -I"$QT" -I"$QT/QtCore" "$SRC/aprs/kissserial.h" -o "$OUT/moc_kissserial.cpp"
g++ -O2 -fPIC -std=gnu++17 -I"$SRC/aprs" -I"$OUT" -isystem "$QT" -isystem "$QT/QtCore" -isystem "$QT/QtSerialPort" \
    -o "$OUT/sender" "$HERE/sender.cpp" "$SRC/aprs/ax25.cpp" "$SRC/aprs/mice.cpp" "$SRC/aprs/kissserial.cpp" "$OUT/moc_kissserial.cpp" -lQt6Core -lQt6SerialPort
if [ "$RELAY" = socat ]; then
  # the recipe of the User's Guide: socat -d -d pty,raw,echo=0,link=A pty,raw,echo=0,link=B
  socat -d -d pty,raw,echo=0,link="$OUT/ttyA" pty,raw,echo=0,link="$OUT/ttyB" 2>"$OUT/socat.log" &
  until [ -e "$OUT/ttyA" ] && [ -e "$OUT/ttyB" ]; do sleep 0.1; done
  END1=$OUT/ttyA; END2=$OUT/ttyB
else
  python3 -I "$HERE/relay.py" > "$OUT/relay.txt" &
  until [ "$(wc -l < "$OUT/relay.txt" 2>/dev/null)" = 2 ]; do sleep 0.1; done
  END1=$(sed -n 1p "$OUT/relay.txt"); END2=$(sed -n 2p "$OUT/relay.txt")
fi
mkdir -p "$OUT/rx" "$OUT/tx"
( cd "$OUT" && timeout 8 kissutil -p "$END2" -s 9600 -v -o "$OUT/rx" -f "$OUT/tx" > "$OUT/kissutil.out" 2>&1 ) &
KU=$!
sleep 1
"$OUT/sender" "$END1" 9600 2>"$OUT/sender.log" || { echo "FAIL: sender ended with $?"; cat "$OUT/sender.log"; exit 1; }
wait $KU || true
cat "$OUT/sender.log"; cat "$OUT/kissutil.out"
if grep -q "W1AW-7>SS2UVT" "$OUT/kissutil.out"; then echo "ok   kissutil received the Mic-E packet from W1AW-7 through the serial ports"; else echo "FAIL: kissutil did not show the packet"; exit 1; fi
