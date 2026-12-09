#!/bin/sh
# Builds ./response: the transfer function of the real receive video filter (see response.cpp). Same recipe as tests/jb60_loopback/build.sh.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../../src"
QT=${QT_INCLUDE:-/usr/include/qt6}
cd "$SRC"
g++ -O2 -fPIC -std=gnu++17 -w -DQT_NO_DEBUG \
    -I"$HERE/../jb60_loopback/stubs" -I. -Iutils -Idsp -Iconfig -Isstv \
    -I$QT -I$QT/QtCore -I$QT/QtGui -I$QT/QtWidgets \
    -o "$HERE/response" "$HERE/response.cpp" \
    dsp/downsamplefilter.cpp dsp/filters.cpp dsp/filter.cpp dsp/filterparam.cpp \
    -lQt6Widgets -lQt6Gui -lQt6Core
