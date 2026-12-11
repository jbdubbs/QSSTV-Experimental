#!/bin/bash
# The receive gain per input device (issue #238): tests/devicegains/build.sh   (compiles devicegains.cpp alone, in a scratch directory)
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SRC=$HERE/../../src
SCRATCH=$(mktemp -d); trap 'rm -rf "$SCRATCH"' EXIT
# soundconfig.h is only needed for its extern declarations: a stand-in with the same two
mkdir -p "$SCRATCH/inc"
cat > "$SCRATCH/inc/soundconfig.h" <<'EOT2'
#include <QString>
extern double rxGainDb;
extern QString inputAudioDevice;
EOT2
# a copy next to it, so that the quoted include finds the stand-in first
cp "$SRC/config/devicegains.cpp" "$SRC/config/devicegains.h" "$SCRATCH/inc/"
c++ -std=c++17 -fPIC $(pkg-config --cflags Qt6Core) -I"$SCRATCH/inc" \
  "$HERE/test.cpp" "$SCRATCH/inc/devicegains.cpp" -o "$SCRATCH/test" $(pkg-config --libs Qt6Core)
"$SCRATCH/test"
