#!/bin/bash
# The noise reduction in the real application objects (main window, receive tab, picture viewer), offscreen: tests/nr/gui.cpp (issue #218).
# Links the object files of an existing build: tests/nr/gui.sh [build-dir]   (default: build-cmake)
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
B=${1:-$HERE/../../build-cmake}
cd "$B"
SCRATCH=$(mktemp -d); trap 'rm -rf "$SCRATCH"' EXIT
FLAGS=$(grep '^CXX_DEFINES' CMakeFiles/qsstv.dir/flags.make | cut -d= -f2-)
INCS=$(grep '^CXX_INCLUDES' CMakeFiles/qsstv.dir/flags.make | cut -d= -f2-)
CXXF=$(grep '^CXX_FLAGS' CMakeFiles/qsstv.dir/flags.make | cut -d= -f2-)
eval /usr/bin/c++ $CXXF $FLAGS $INCS -isystem /usr/include/qt6/QtTest -fPIC -c "$HERE/gui.cpp" -o "$SCRATCH/gui.o"
LINK=$(sed "s# CMakeFiles/qsstv.dir/main.cpp.o # $SCRATCH/gui.o #; s#-o qsstv-experimental#-o $SCRATCH/gui#; s#-Wl,--dependency-file=CMakeFiles/qsstv.dir/link.d##" CMakeFiles/qsstv.dir/link.txt)
eval $LINK /usr/lib64/libQt6Test.so
rc=0
run() {
  if [ -n "$GDB" ]; then gdb -batch -ex run -ex bt --args "$SCRATCH/gui" "$@" || rc=1; else timeout 120 "$SCRATCH/gui" "$@" || rc=1; fi
}
mkdir -p "$SCRATCH/home"
run "$SCRATCH/home"
exit $rc
