#!/bin/bash
# Our AFSK receiver (the program's input filter and src/aprs/afskrx) against Dire Wolf's atest, on audio made by gen.py:
# packets decoded per scenario, at 1200 and 300 baud. Needs direwolf (atest), python3 with numpy, g++ and the Qt6 headers.
#   tests/mice/compare/run.sh [--count N] [--only 1200|300]
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../../../src"
QT=${QT_INCLUDE:-/usr/include/qt6}
command -v atest >/dev/null || { echo "atest not found (dnf install direwolf)"; exit 2; }
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
g++ -O2 -fPIC -std=gnu++17 -I"$SRC/aprs" -I"$SRC/dsp" -I"$SRC/utils" -I"$SRC" -I"$SRC/sound" -I"$SRC/config" \
    -isystem "$QT" -isystem "$QT/QtCore" -isystem "$QT/QtGui" -isystem "$QT/QtWidgets" \
    -o "$OUT/ourdec" "$HERE/ourdec.cpp" "$SRC/aprs/afskrx.cpp" "$SRC/aprs/ax25.cpp" "$SRC/dsp/downsamplefilter.cpp" -lQt6Core -lQt6Gui
mkdir -p "$OUT/wav"
OURDEC="$OUT/ourdec" python3 "$HERE/compare.py" --keep "$OUT/wav" "$@"
