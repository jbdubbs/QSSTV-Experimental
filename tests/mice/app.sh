#!/bin/bash
# The Mic-E burst inside the real application objects, offscreen (see app.cpp). Links the object files of an existing build:
#   tests/mice/app.sh [build-dir]   (default: build-cmake)
# The wav files it writes are decoded by tests/mice/run-app.sh.
HERE=$(cd "$(dirname "$0")" && pwd)
APP_CPP="$HERE/app.cpp" exec "$HERE/../editor/app.sh" "$@"
