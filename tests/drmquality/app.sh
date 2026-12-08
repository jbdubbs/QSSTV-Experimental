#!/bin/bash
# The DRM Quality slider and the resolution box (#219): the REAL application objects, offscreen, with a throw-away HOME; see app.cpp.
# Links the object files of an existing build: tests/drmquality/app.sh [build-dir]   (default: build-cmake)
HERE=$(cd "$(dirname "$0")" && pwd)
APP_CPP="$HERE/app.cpp" exec "$HERE/../editor/app.sh" "$@"
