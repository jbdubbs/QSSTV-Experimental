#!/bin/bash
# The noise reduction (issue #218): the network matches its PyTorch original, and the command line does what it says on pictures that came
# through our transmitter and a noisy channel.
#   1. build.sh: C++ network equals PyTorch (golden files), bands and threads give one picture
#   2. --denoise of a noisy Martin 2 and Robot 36 picture (8 dB SNR, tests/slant/sweep/impair.py): PSNR against the clean decode gains at least 4 dB (Martin 2: 3 dB, the card is all sharp edges)
#   3. a nearly clean picture (35 dB SNR) loses at most 0.5 dB of PSNR against its clean decode
#   4. the picture itself is not changed, the copy is <name>_clean.png, -o puts it elsewhere, a _clean file is refused (exit 2)
#   5. --batch --clean-copy writes the same cleaned picture as --denoise on the decoded one
#
#   tests/nr/run.sh                 # uses ../../build-cmake/qsstv-experimental
#   QSSTV_BIN=/path/to/qsstv-experimental tests/nr/run.sh
# Needs g++, python3 with numpy and Pillow.
HERE=$(cd "$(dirname "$0")" && pwd)
QSSTV=${QSSTV_BIN:-$HERE/../../build-cmake/qsstv-experimental}
[ -x "$QSSTV" ] || { echo "qsstv-experimental not found at $QSSTV (set QSSTV_BIN)"; exit 2; }
IMPAIR="$HERE/../slant/sweep/impair.py"
CARD="$HERE/../adaptivefilter/known_320x240.png"
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
export QT_QPA_PLATFORM=offscreen
app() { HOME=$T/home XDG_CONFIG_HOME=$T/home/.config XDG_DATA_HOME=$T/home/.local/share "$QSSTV" "$@" 2>&1 | grep -v VDPAU; }
mkdir -p "$T/home/.config/qsstv-experimental"
printf '[RX]\nautoSave=true\nautoSlantAdjust=true\nminCompletion=0\nsensitivity=1\nsstvModeIndexRx=0\n' > "$T/home/.config/qsstv-experimental/qsstv-experimental.conf"
pass=0; fail=0
ok()  { echo "  ok   $1"; pass=$((pass+1)); }
bad() { echo "  FAIL $1"; fail=$((fail+1)); }
psnr() { python3 - "$1" "$2" <<'PY'
import sys, numpy as np
from PIL import Image
a = np.asarray(Image.open(sys.argv[1]).convert('RGB'), float); b = np.asarray(Image.open(sys.argv[2]).convert('RGB'), float)
m = np.mean((a - b) ** 2)
print('%.2f' % (99.0 if m == 0 else 10 * np.log10(255 ** 2 / m)))
PY
}
atleast() { awk -v a="$1" -v b="$2" 'BEGIN{exit !(a>=b)}'; }

echo "== 1. the network (C++ against PyTorch)"
if "$HERE/build.sh" > "$T/nr.log" 2>&1; then ok "nrtest"; else bad "nrtest"; cat "$T/nr.log"; fi

echo "== 2-4. noisy pictures"
for m in M2 R36; do
  app --encode "$CARD" --mode $m --wav-out "$T/$m.wav" >/dev/null
  for snr in 8 35; do
    python3 "$IMPAIR" "$T/$m.wav" "$T/${m}_$snr.wav" --snr $snr --seed 4
    rm -rf "$T/o"; mkdir "$T/o"; app --batch --min-complete 0 -o "$T/o" "$T/${m}_$snr.wav" >/dev/null
    cp "$T"/o/*.png "$T/${m}_$snr.png"
  done
  rm -rf "$T/o"; mkdir "$T/o"; app --batch --min-complete 0 -o "$T/o" "$T/$m.wav" >/dev/null
  cp "$T"/o/*.png "$T/${m}_clean_ref.png"
  for snr in 8 35; do
    before=$(psnr "$T/${m}_$snr.png" "$T/${m}_clean_ref.png")
    cp "$T/${m}_$snr.png" "$T/keep.png"
    app --denoise "$T/${m}_$snr.png" >/dev/null
    after=$(psnr "$T/${m}_${snr}_clean.png" "$T/${m}_clean_ref.png")
    gain=$(awk -v a="$after" -v b="$before" 'BEGIN{printf "%.2f", a-b}')
    # the card is all sharp bars: Martin 2 gains 3.1 dB on it, 7 dB on photographs. At 35 dB the reference (the clean decode) is itself blurred by
    # the receiver and the chain sharpens towards the transmitted picture, which costs a little PSNR against that reference although the picture
    # gets closer to what was sent (+0.4 dB against the transmitted pictures of the tools/nr test set at 35 dB, worst -0.2)
    need=4; [ $m = M2 ] && need=3; [ $snr = 35 ] && need=-0.5
    atleast "$gain" "$need" && ok "$m at $snr dB: $before -> $after dB (gain $gain, need $need)" || bad "$m at $snr dB: $before -> $after dB (gain $gain, need $need)"
    cmp -s "$T/keep.png" "$T/${m}_$snr.png" && ok "$m at $snr dB: the picture itself is untouched" || bad "$m at $snr dB: the picture was changed"
  done
done
HOME=$T/home "$QSSTV" --denoise "$T/M2_8_clean.png" >/dev/null 2>&1; [ $? = 2 ] && ok "a _clean picture is refused (exit 2)" || bad "a _clean picture was not refused"
mkdir "$T/out"; app --denoise "$T/R36_8.png" -o "$T/out" >/dev/null
[ -f "$T/out/R36_8_clean.png" ] && cmp -s "$T/out/R36_8_clean.png" "$T/R36_8_clean.png" && ok "-o puts the copy in the directory, the same picture" || bad "-o did not work"
HOME=$T/home "$QSSTV" --denoise "$T/missing.png" >/dev/null 2>&1; [ $? = 2 ] && ok "a missing picture gives exit 2" || bad "a missing picture did not give exit 2"

echo "== 5. --batch --clean-copy"
rm -rf "$T/o"; mkdir "$T/o"
app --batch --clean-copy --min-complete 0 -o "$T/o" "$T/R36_8.wav" >/dev/null
f=$(ls "$T"/o/*_R36.png 2>/dev/null | head -1)
[ -n "$f" ] && [ -f "${f%.png}_clean.png" ] && cmp -s "${f%.png}_clean.png" "$T/R36_8_clean.png" && ok "the batch copy is the picture --denoise makes" || bad "the batch copy is missing or different"
HOME=$T/home "$QSSTV" --clean-copy >/dev/null 2>&1; [ $? = 2 ] && ok "--clean-copy without --batch gives exit 2" || bad "--clean-copy without --batch was accepted"

echo "$pass passed, $fail failed"
[ $fail = 0 ]
