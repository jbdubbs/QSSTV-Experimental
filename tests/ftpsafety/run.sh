#!/bin/sh
# The FTP client of the Hybrid receive (utils/qftp.cpp) against a fake FTP server in the test program (issue #221): the data
# connection of a passive transfer goes to the server's own address, and a name with a line break sends no extra command.
# Builds a small standalone binary against stub globals; needs Qt6 Core, Network and Test; moc is found via PATH or MOC=.
#   tests/ftpsafety/run.sh
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../../src"
QT=${QT_INCLUDE:-/usr/include/qt6}
OUT=${TMPDIR:-/tmp}/ftpsafety-test.$$
MOC=${MOC:-$(command -v moc-qt6 || echo /usr/lib64/qt6/libexec/moc)}
mkdir "$OUT"
trap 'rm -f "$OUT"/*; rmdir "$OUT"' EXIT
cd "$SRC"
"$MOC" utils/qftp.h -o "$OUT/moc_qftp.cpp"
"$MOC" utils/qftp.cpp -o "$OUT/qftp.moc"
g++ -O1 -g -DQT_NO_DEBUG -fPIC -std=gnu++17 -w -I"$HERE/stubs" -I"$OUT" -Iutils -I"$QT" -I"$QT/QtCore" -I"$QT/QtNetwork" -I"$QT/QtTest" \
    -o "$OUT/test" "$HERE/test.cpp" utils/qftp.cpp utils/qurlinfo.cpp -lQt6Network -lQt6Test -lQt6Core
QT_QPA_PLATFORM=offscreen "$OUT/test"
