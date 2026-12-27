#!/bin/bash
# The window does not wait for the radio: the real application, offscreen, with a throw-away HOME, and NET rigctl to a rigctld that is
# frozen in the middle of the session. Takes about a quarter of an hour: Hamlib's time-outs are what is waited out.
# Links the object files of an existing build: tests/catthread/app.sh [build-dir]   (default: build-cmake)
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
mkdir -p "$SCRATCH/home"
ROOT=$(sed -n 's/^HAMLIB_ROOT:PATH=//p' CMakeCache.txt)
RIGCTLD=$([ -x "$ROOT/bin/rigctld" ] && echo "$ROOT/bin/rigctld" || command -v rigctld)
timeout 1800 "$SCRATCH/app" "$SCRATCH/home" "$RIGCTLD" $((20000 + RANDOM % 20000))
