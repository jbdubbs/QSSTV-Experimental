#!/bin/bash
# The adaptive video filter (issue #213): a Robot picture is read from the filter track (width 1, 1.3, 1.7 or 2.2 times the picture filter, -6 dB at
# 600 Hz * width) that fits the noise measured on its sync pulses. A wider filter makes a clean picture sharper (Robot 36 is limited by the 600 Hz
# filter: 3 pixels of rise time), a narrower one is better in noise; the choice must get the best of both:
#   1. a clean Robot 36 and Robot 72 are at least 2 and 4 dB of luma PSNR sharper than with the picture filter alone (QSSTV_VIDEO_TRACK=-2)
#   2. at 26 dB SNR Robot 36 is at least 1 dB better; at 20, 10 and 5 dB it is not worse than the picture filter alone by more than 0.15 dB
#      (at 20 dB the tracks are within 0.4 dB of one another, which one is best depends on the noise)
#   3. a mode that is not adaptive (Martin 2) decodes to exactly the same picture with and without it
#   4. the ends of the lines of a noisy picture have the grain of the rest of it: the first columns are not copies of one another
#      (the first version of the edge fix repeated one pixel over the zone: luma columns 0 to 3 were the same in 90 % of the rows of a noisy
#      picture, a streak four pixels wide in luma and eight in chroma on both sides; in the middle it is 4 %)
#   5. the receiver trace shows the filter being chosen (VIDEOFILTER events), the widest track on a clean signal, the narrowest at 5 dB
# The picture is a test card of sharp bars, a gray ramp and shapes (known_320x240.png), sent by our transmitter; noise is band-limited
# (300-2700 Hz) Gaussian noise at the SNR given in 2.4 kHz (../slant/sweep/impair.py).
#
#   tests/adaptivefilter/run.sh                # uses ../../build-cmake/qsstv-experimental
#   QSSTV_BIN=/path/to/qsstv-experimental tests/adaptivefilter/run.sh
#
# Needs python3 with numpy, scipy and Pillow.
HERE=$(cd "$(dirname "$0")" && pwd)
QSSTV=${QSSTV_BIN:-$HERE/../../build-cmake/qsstv-experimental}
[ -x "$QSSTV" ] || { echo "qsstv-experimental not found at $QSSTV (set QSSTV_BIN)"; exit 2; }
IMPAIR="$HERE/../slant/sweep/impair.py"
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
export QT_QPA_PLATFORM=offscreen
app() { HOME=$T/home XDG_CONFIG_HOME=$T/home/.config XDG_DATA_HOME=$T/home/.local/share "$QSSTV" "$@" 2>&1 | grep -v VDPAU; }
mkdir -p "$T/home/.config/qsstv-experimental"
printf '[RX]\nautoSave=true\nautoSlantAdjust=true\nminCompletion=0\nsensitivity=1\nsstvModeIndexRx=0\n' > "$T/home/.config/qsstv-experimental/qsstv-experimental.conf"
pass=0; fail=0
ok()  { echo "  ok   $1"; pass=$((pass+1)); }
bad() { echo "  FAIL $1"; fail=$((fail+1)); }
# decode WAV with the track setting (-1 adaptive, -2 picture filter only), print the PSNR of the picture; the trace goes to $T/trace_$3
decode() {
  rm -rf "$T/o"; mkdir "$T/o"
  QSSTV_VIDEO_TRACK=$2 QSSTV_RX_TRACE="$T/trace_$3" app --batch --min-complete 0 -o "$T/o" "$1" >/dev/null
  f=$(ls "$T/o"/*.png 2>/dev/null | head -1)
  [ -n "$f" ] && python3 "$HERE/score.py" "$f" "$HERE/known_320x240.png" || echo "none"
}
better() { awk -v a="$1" -v b="$2" -v d="$3" 'BEGIN{exit !(a-b>=d)}'; }

for m in R36 R72; do app --encode "$HERE/known_320x240.png" --mode $m --wav-out "$T/$m.wav" >/dev/null; done
for snr in 26 20 10 5; do python3 "$IMPAIR" "$T/R36.wav" "$T/R36_$snr.wav" --snr $snr --seed 1; done

echo "== 1. clean pictures"
for m in R36:2 R72:4; do
  mode=${m%:*}; need=${m#*:}
  a=$(decode "$T/$mode.wav" -1 ${mode}_clean_a); f=$(decode "$T/$mode.wav" -2 ${mode}_clean_f)
  better "$a" "$f" $need && ok "$mode clean: adaptive $a dB, picture filter alone $f dB" || bad "$mode clean: adaptive $a dB, picture filter alone $f dB (need +$need)"
done

echo "== 2. Robot 36 in noise"
for c in "26 1.0" "20 -0.15" "10 -0.15" "5 -0.15"; do
  set -- $c
  a=$(decode "$T/R36_$1.wav" -1 R36_$1) ; f=$(decode "$T/R36_$1.wav" -2 R36_${1}_f)
  better "$a" "$f" $2 && ok "R36 $1 dB: adaptive $a dB, picture filter alone $f dB" || bad "R36 $1 dB: adaptive $a dB, picture filter alone $f dB (need ${2} or better)"
done

echo "== 3. a mode that is not adaptive is not touched"
app --encode "$HERE/known_320x240.png" --mode M2 --wav-out "$T/M2.wav" >/dev/null
rm -rf "$T/o1" "$T/o2"; mkdir "$T/o1" "$T/o2"
QSSTV_VIDEO_TRACK=-1 app --batch --min-complete 0 -o "$T/o1" "$T/M2.wav" >/dev/null
QSSTV_VIDEO_TRACK=-2 app --batch --min-complete 0 -o "$T/o2" "$T/M2.wav" >/dev/null
cmp -s "$T"/o1/*.png "$T"/o2/*.png && ok "Martin 2 decodes to the same picture" || bad "Martin 2 differs with the adaptive filter"

echo "== 4. the ends of the lines of a noisy picture"
rm -rf "$T/o"; mkdir "$T/o"
QSSTV_VIDEO_TRACK=-1 app --batch --min-complete 0 -o "$T/o" "$T/R36_10.wav" >/dev/null
f=$(ls "$T/o"/*.png | head -1)
r=$(python3 -c "
from PIL import Image
import numpy as np
y=np.asarray(Image.open('$f').convert('YCbCr')).astype(int)[...,0]
print('%.2f %.2f'%(max((y[:,x]==y[:,x+1]).mean() for x in range(3)),(y[:,150:154]==y[:,151:155]).mean()))")
set -- $r
awk -v a="$1" 'BEGIN{exit !(a<0.2)}' && ok "luma columns 0 to 2 (and their right neighbours): at most $1 of the rows equal to the next column (middle $2)" || bad "the first columns are copies of one another: $1 of the rows (middle $2)"

# the same for MR90, which the Robot receiver class also receives: the edge fix is not for it (the chroma of its pictures was copied in the first version)
app --encode "$HERE/known_320x240.png" --mode MR90 --wav-out "$T/MR90.wav" >/dev/null
python3 "$IMPAIR" "$T/MR90.wav" "$T/MR90_10.wav" --snr 10 --seed 1
rm -rf "$T/o"; mkdir "$T/o"
app --batch --min-complete 0 -o "$T/o" "$T/MR90_10.wav" >/dev/null
f=$(ls "$T/o"/*.png | head -1)
r=$(python3 -c "
from PIL import Image
import numpy as np
a=np.asarray(Image.open('$f').convert('RGB')).astype(float)
y=0.299*a[...,0]+0.587*a[...,1]+0.114*a[...,2]; ry=a[...,0]-y
print('%.2f'%max((np.abs(ry[:,x]-ry[:,x+1])<3).mean() for x in range(3)))")
awk -v a="$r" 'BEGIN{exit !(a<0.3)}' && ok "MR90 chroma columns 0 to 2: at most $r of the rows equal to the next column" || bad "MR90: the first columns are copies of one another: $r of the rows"

echo "== 5. the choice in the receiver trace"
tr=$(grep -a VIDEOFILTER "$T/trace_R36_clean_a" | tail -1 | sed 's/.*track=\([0-9]\).*/\1/')
[ "$tr" = 3 ] && ok "clean signal: track 3 (the widest)" || bad "clean signal: track $tr"
tr=$(grep -a VIDEOFILTER "$T/trace_R36_5" | tail -1 | sed 's/.*track=\([0-9]\).*/\1/')
[ "$tr" = 0 ] && ok "5 dB: track 0 (the picture filter)" || bad "5 dB: track $tr"

echo
echo "$pass passed, $fail failed"
[ $fail = 0 ]
