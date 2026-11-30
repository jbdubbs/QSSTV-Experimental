#!/bin/sh
# Receive-side limits of issue #220: file names from a DRM header (utils/receivedname.h) and the Reed-Solomon decoder
# (utils/reedsolomoncoder.cpp) fed hostile segment numbers. Builds a small standalone binary against stub globals; needs Qt6 Core.
# QT_FORCE_ASSERTS and _GLIBCXX_ASSERTIONS keep the bounds checks of QVector/QByteArray on, so a read or write past a buffer aborts.
# SAN="-fsanitize=address" adds AddressSanitizer where libasan is installed.
#   tests/drmsecurity/run.sh             # with "valgrind" as the argument the run is made under valgrind (libasan is not always installed)
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../../src"
QT=${QT_INCLUDE:-/usr/include/qt6}
OUT=${TMPDIR:-/tmp}/drmsecurity-test.$$
trap 'rm -f "$OUT"' EXIT
cd "$SRC"
g++ -O1 -g -DQT_FORCE_ASSERTS -D_GLIBCXX_ASSERTIONS -fPIC -std=gnu++17 -w $SAN -I"$HERE/stubs" -Iutils -I"$QT" -I"$QT/QtCore" \
    -o "$OUT" "$HERE/test.cpp" utils/reedsolomoncoder.cpp utils/rs.cpp -lQt6Core
if [ "$1" = valgrind ]; then valgrind -q --error-exitcode=9 "$OUT"; else "$OUT"; fi
