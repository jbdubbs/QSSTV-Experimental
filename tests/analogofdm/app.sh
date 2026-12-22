#!/bin/bash
# JB31 in the real application objects, offscreen, with a throw-away HOME: the Transmit tab (mode, Length, Preview of the reception, which must not touch
# the picture that is sent), and what a restart keeps. Phase "set" ends without a clean quit; phase "check" is the next start.
# Links the object files of an existing build: tests/analogofdm/app.sh [build-dir]   (default: build-cmake); PICTURE=file.png for another picture.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
B=${1:-$HERE/../../build-cmake}
cd "$B"
SCRATCH=$(mktemp -d); trap 'rm -rf "$SCRATCH"' EXIT
FLAGS=$(grep '^CXX_DEFINES' CMakeFiles/qsstv.dir/flags.make | cut -d= -f2-)
INCS=$(grep '^CXX_INCLUDES' CMakeFiles/qsstv.dir/flags.make | cut -d= -f2-)
CXXF=$(grep '^CXX_FLAGS' CMakeFiles/qsstv.dir/flags.make | cut -d= -f2-)
eval /usr/bin/c++ $CXXF $FLAGS $INCS -isystem /usr/include/qt6/QtTest -fPIC -c "$HERE/app.cpp" -o "$SCRATCH/app.o"
LINK=$(sed "s# CMakeFiles/qsstv.dir/main.cpp.o # $SCRATCH/app.o #; s#-o qsstv-experimental#-o $SCRATCH/app#; s#-Wl,--dependency-file=CMakeFiles/qsstv.dir/link.d##" CMakeFiles/qsstv.dir/link.txt)
eval $LINK /usr/lib64/libQt6Test.so
rc=0
run() {
  if [ -n "$GDB" ]; then gdb -batch -ex run -ex bt --args "$SCRATCH/app" "$@" || rc=1; else timeout 300 "$SCRATCH/app" "$@" || rc=1; fi
}
PIC=${PICTURE:-$HERE/../jb60_loopback/images/card.png}
mkdir -p "$SCRATCH/home"
run "$SCRATCH/home" set "$PIC"
echo
echo "== restart on the same settings"
run "$SCRATCH/home" check "$PIC"
exit $rc
