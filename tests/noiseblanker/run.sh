#!/bin/sh
# The noise blanker of the receiver (issue #218): build and run tests/noiseblanker/nbtest.cpp (pure C++, no Qt)
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../../src/dsp"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
g++ -O2 -std=gnu++17 -Wall -I"$SRC" -o "$T/nbtest" "$HERE/nbtest.cpp" "$SRC/noiseblanker.cpp"
"$T/nbtest"
