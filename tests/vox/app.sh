#!/bin/bash
# VOX and the PTT tone on Configuration > Sound in the real application objects, offscreen (see app.cpp):
#   tests/vox/app.sh [build-dir]   (default: build-cmake)
HERE=$(cd "$(dirname "$0")" && pwd)
APP_CPP="$HERE/app.cpp" exec "$HERE/../editor/app.sh" "$@"
