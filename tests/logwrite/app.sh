#!/bin/bash
# The log gets an entry the moment it is logged (issue #233): the real logFile class, compiled here with -DQSSTV_FORCE_LOGGING
# (a Release build has no log), offscreen, with a throw-away HOME. The file is read through a second handle while the log is open.
# Uses the generated ui_loggingform.h of an existing build: tests/logwrite/app.sh [build-dir]   (default: build-cmake)
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SRC=$HERE/../../src
B=${1:-$HERE/../../build-cmake}
SCRATCH=$(mktemp -d); trap 'rm -rf "$SCRATCH"' EXIT
QT=/usr/include/qt6
INCS="-I$SRC/utils -I$B/qsstv_autogen/include -isystem $QT -isystem $QT/QtCore -isystem $QT/QtGui -isystem $QT/QtWidgets"
/usr/bin/c++ -std=c++17 -fPIC -DQSSTV_FORCE_LOGGING -DQT_WIDGETS_LIB $INCS \
  "$HERE/app.cpp" "$SRC/utils/logging.cpp" "$SRC/utils/loggingparams.cpp" \
  -o "$SCRATCH/app" -lQt6Widgets -lQt6Gui -lQt6Core
mkdir -p "$SCRATCH/home"
QT_QPA_PLATFORM=offscreen timeout 120 "$SCRATCH/app" "$SCRATCH/home"
