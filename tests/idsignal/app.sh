#!/bin/bash
# Configuration > ID (CW and FSK ID) in the real application objects, offscreen (see app.cpp):
#   tests/idsignal/app.sh [build-dir]   (default: build-cmake)
HERE=$(cd "$(dirname "$0")" && pwd)
APP_CPP="$HERE/app.cpp" exec "$HERE/../editor/app.sh" "$@"
