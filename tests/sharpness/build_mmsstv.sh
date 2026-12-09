#!/bin/sh
# Builds ./response_mmsstv against the MMSSTV demodulator harness (see response_mmsstv.cpp). Development tool: needs the harness directory.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
H=${MMSSTV_HARNESS:-$HOME/projects/qsstv-captures/2026-10-28-mmsstv-sensitivity/mmdemod}
F="-std=gnu++14 -fpermissive -w -O2 -I$H/shim -I$H/src"
g++ $F -c "$H/src/sstv.cpp" -o /tmp/response_sstv.$$.o
g++ $F -c "$H/src/fir.cpp" -o /tmp/response_fir.$$.o
g++ $F "$HERE/response_mmsstv.cpp" /tmp/response_sstv.$$.o /tmp/response_fir.$$.o -o "$HERE/response_mmsstv"
rm -f /tmp/response_sstv.$$.o /tmp/response_fir.$$.o
