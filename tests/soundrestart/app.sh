#!/bin/bash
# A sound device restart asked for during a restart (issue #256): the real application objects, offscreen, with a throw-away
# HOME and no sound server (tests/soundrestart/app.cpp). REAL=1 also runs it on the computer's sound server.
# Links the object files of an existing build: tests/soundrestart/app.sh [build-dir]   (default: build-cmake)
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
  mkdir -p "$1"
  if [ -n "$GDB" ]; then gdb -batch -ex run -ex bt --args "$SCRATCH/app" "$@" || rc=1; else timeout 120 "$SCRATCH/app" "$@" || rc=1; fi
}
run "$SCRATCH/home"
if [ -n "$REAL" ]; then
  echo
  echo "== on the computer's sound server"
  run "$SCRATCH/home-real" real
fi
exit $rc
