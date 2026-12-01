#!/bin/bash
# The frequency list of the desktop Configuration dialog (#223): Delete with nothing selected or the row gone, Move up and down, and that the four lists
# (frequency, mode, modulation, passband) stay one entry per row. The real widget, offscreen.
# Links the object files of an existing build: tests/freqlist/app.sh [build-dir]   (default: build-cmake)
HERE=$(cd "$(dirname "$0")" && pwd)
APP_CPP="$HERE/app.cpp" exec "$HERE/../editor/app.sh" "$@"
