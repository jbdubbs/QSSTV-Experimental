#!/bin/bash
# The Mic-E burst through the real application (tests/mice/app.cpp, offscreen) and through an independent decoder (decode_wav.py:
# numpy only, none of the program's code): the wav files of the transmissions must hold the packet that was asked for.
#   tests/mice/run-app.sh [build-dir]      (default: build-cmake; needs python3 with numpy)
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
KEEP=$(mktemp -d); export KEEP
trap 'rm -rf "${KEEP:?}"' EXIT
"$HERE/app.sh" "$@"
fail=0
expect() {   # file text-it-must-contain
  local out
  out=$(python3 "$HERE/decode_wav.py" "$KEEP/home/$1.wav")
  if echo "$out" | grep -qF "$2"; then echo "  ok   $1.wav: $out"; else echo "  FAIL $1.wav: wanted \"$2\", got \"$out\""; fail=1; fi
}
absent() {
  local out
  out=$(python3 "$HERE/decode_wav.py" "$KEEP/home/$1.wav")
  if [ -z "$out" ]; then echo "  ok   $1.wav: no packet"; else echo "  FAIL $1.wav: unexpected \"$out\""; fail=1; fi
}
echo "== independent decoder"
expect with "[1200 baud] W1AW-7>SS2UVT,WIDE1-1,WIDE2-1 lat=33.4273 lon=-112.1290 msg=En Route sym=/> text='QSSTV-E'"
expect with300 "[300 baud] W1AW-7>SS2UVT,WIDE1-1,WIDE2-1 lat=33.4273 lon=-112.1290 msg=En Route sym=/> text='QSSTV-E'"
expect drm  "[1200 baud] W1AW-7>SS2UVT,WIDE1-1,WIDE2-1 lat=33.4273 lon=-112.1290 msg=En Route sym=/> text='QSSTV-E'"
# the position of the picture (33 25.64N 112 07.74W), not the one that came in while it was prepared (47 36.37N 122 19.93W)
expect moved "[1200 baud] W1AW-7>SS2UVT,WIDE1-1,WIDE2-1 lat=33.4273 lon=-112.1290"
absent off
absent nopos
exit $fail
