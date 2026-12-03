#!/bin/sh
# Build and run the noise reduction test (pure C++, no Qt). Needs the weights (tools/nr/export_weights.py) and golden files (tools/nr/export_golden.py).
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../../src/nr"
g++ -O3 -std=gnu++17 -Wall -pthread -I"$SRC" -o "$HERE/nrtest" "$HERE/nrtest.cpp" "$SRC/nrnet.cpp" "$SRC/nrpost.cpp"
"$HERE/nrtest" "$SRC/weights.bin" "$HERE/golden" "$SRC/corr.bin"
