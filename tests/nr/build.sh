#!/bin/sh
# Build and run the noise reduction network test (pure C++, no Qt). Needs the weights and golden files made by tools/nr/export_weights.py.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../../src/nr"
g++ -O3 -std=gnu++17 -Wall -pthread -I"$SRC" -o "$HERE/nrtest" "$HERE/nrtest.cpp" "$SRC/nrnet.cpp"
"$HERE/nrtest" "$SRC/weights.bin" "$HERE/golden"
