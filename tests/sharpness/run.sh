#!/bin/bash
# The Picture filter setting (issue #235): Standard / Sharp / Sharpest read every mode through a wider video filter (RX/pictureFilter 0, 1, 2).
#
# MMSSTV's edges are 35-40 % narrower than the standard filter's on a clean Martin, Scottie or PD picture (colour bar edges of a test card sent through
# MMSSTV.EXE and through our receiver: Martin 2 2.5 px against 4.1, Scottie 2 2.2 against 3.5, PD120 2.8 against 4.7; the filter's own response is
# the same as MMSSTV's on a small signal, the difference is on real picture edges, measured with response.cpp / response_mmsstv.cpp / mm_lines.cpp).
# The test card (../jb60_loopback/images/card.png, scaled to each mode's size) goes through our transmitter and the receiver with the setting at 0, 1, 2:
#   1. a settings file without the key decodes exactly like pictureFilter=0
#   2. Martin 2, Scottie 2 and PD120: Sharpest has edges at most 0.7 times as wide as Standard, Sharp is between the two, Sharpest has at least 1 dB
#      more luma PSNR than Standard on the clean picture (the narrower edges are closer to the card)
#   3. Martin 2 at 20 dB SNR: Sharp is not worse than Standard (it is better, about 1 dB; at 10 dB a wider filter loses, which is why Standard stays the default)
#   4. Robot 36, whose adaptive choice (#213) already is the widest filter on a clean signal: Sharpest is not worse than Standard by more than 0.3 dB
#   5. the wider filters run (ALTFILTER in the trace) for a Martin 2 picture with Sharp and not with Standard
#
#   tests/sharpness/run.sh                  # uses ../../build-cmake/qsstv-experimental
#   QSSTV_BIN=/path/to/qsstv-experimental tests/sharpness/run.sh
# Needs python3 with numpy, scipy and Pillow. response.cpp (./build.sh) and response_mmsstv.cpp (./build_mmsstv.sh) are the measurement tools, not run here.
HERE=$(cd "$(dirname "$0")" && pwd)
QSSTV=${QSSTV_BIN:-$HERE/../../build-cmake/qsstv-experimental}
[ -x "$QSSTV" ] || { echo "qsstv-experimental not found at $QSSTV (set QSSTV_BIN)"; exit 2; }
CARD="$HERE/../jb60_loopback/images/card.png"
IMPAIR="$HERE/../slant/sweep/impair.py"
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
export QT_QPA_PLATFORM=offscreen
pass=0; fail=0
ok()  { echo "  ok   $1"; pass=$((pass+1)); }
bad() { echo "  FAIL $1"; fail=$((fail+1)); }
lt() { awk -v a="$1" -v b="$2" 'BEGIN{exit !(a<b)}'; }
# conf FILTER: a throw-away HOME whose settings file has pictureFilter=FILTER ("none": no such key)
conf() {
  rm -rf "$T/home"; mkdir -p "$T/home/.config/qsstv-experimental"
  { printf '[RX]\nautoSave=true\nautoSlantAdjust=true\nminCompletion=0\nsensitivity=1\nsstvModeIndexRx=0\n'; [ "$1" != none ] && printf 'pictureFilter=%s\n' "$1"; } > "$T/home/.config/qsstv-experimental/qsstv-experimental.conf"
}
app() { HOME=$T/home XDG_CONFIG_HOME=$T/home/.config XDG_DATA_HOME=$T/home/.local/share "$QSSTV" "$@" 2>&1 | grep -v VDPAU; }
# decode WAV FILTER NAME: the picture is $T/o_NAME/*.png
decode() { conf "$2"; rm -rf "$T/o_$3"; mkdir "$T/o_$3"; QSSTV_RX_TRACE="$T/trace_$3" app --batch --min-complete 0 -o "$T/o_$3" "$1" >/dev/null; ls "$T/o_$3"/*.png 2>/dev/null | head -1; }
# score PICTURE MODE -> "psnr edge"
score() { python3 "$HERE/score.py" "$1" "$T/$2.png"; }

python3 - "$CARD" "$T" <<'PY'
import sys
from PIL import Image
c=Image.open(sys.argv[1]).convert('RGB')
for name,size in [('M2',(320,256)),('S2',(320,256)),('PD120',(640,496)),('R36',(320,240))]:
    (c if c.size==size else c.resize(size,Image.BOX)).save('%s/%s.png'%(sys.argv[2],name))
PY
conf none
for m in M2 S2 PD120 R36; do app --encode "$T/$m.png" --mode $m --wav-out "$T/$m.wav" >/dev/null; done
python3 "$IMPAIR" "$T/M2.wav" "$T/M2_20.wav" --snr 20 --seed 1

echo "== 1. no key = Standard"
a=$(decode "$T/M2.wav" none m2none); b=$(decode "$T/M2.wav" 0 m2f0)
cmp -s "$a" "$b" && ok "Martin 2 without the key and with pictureFilter=0 decode to the same picture" || bad "Martin 2: no key and pictureFilter=0 differ"

echo "== 2. clean pictures"
for m in M2 S2 PD120; do
  for f in 0 1 2; do read -r p[$f] e[$f] < <(score "$(decode "$T/$m.wav" $f ${m}f$f)" $m); done
  lt "${e[2]}" "$(awk -v a="${e[0]}" 'BEGIN{print a*0.7}')" && ok "$m: Sharpest edges ${e[2]} px, Standard ${e[0]} px" || bad "$m: Sharpest edges ${e[2]} px, Standard ${e[0]} px (need at most 0.7 times)"
  { lt "${e[2]}" "${e[1]}" && lt "${e[1]}" "${e[0]}"; } && ok "$m: Sharp is between (Standard ${e[0]}, Sharp ${e[1]}, Sharpest ${e[2]} px)" || bad "$m: edges Standard ${e[0]}, Sharp ${e[1]}, Sharpest ${e[2]} px are not in order"
  awk -v a="${p[2]}" -v b="${p[0]}" 'BEGIN{exit !(a-b>=1.0)}' && ok "$m: Sharpest ${p[2]} dB, Standard ${p[0]} dB" || bad "$m: Sharpest ${p[2]} dB, Standard ${p[0]} dB (need +1 dB)"
done

echo "== 3. Martin 2 at 20 dB"
read -r p0 e0 < <(score "$(decode "$T/M2_20.wav" 0 m220f0)" M2); read -r p1 e1 < <(score "$(decode "$T/M2_20.wav" 1 m220f1)" M2)
awk -v a="$p1" -v b="$p0" 'BEGIN{exit !(a-b>=-0.2)}' && ok "Sharp $p1 dB, Standard $p0 dB" || bad "Sharp $p1 dB, Standard $p0 dB (Sharp must not be worse than 0.2 dB)"

echo "== 4. Robot 36"
read -r p0 e0 < <(score "$(decode "$T/R36.wav" 0 r36f0)" R36); read -r p2 e2 < <(score "$(decode "$T/R36.wav" 2 r36f2)" R36)
awk -v a="$p2" -v b="$p0" 'BEGIN{exit !(a-b>=-0.3)}' && ok "Robot 36: Sharpest $p2 dB, Standard $p0 dB" || bad "Robot 36: Sharpest $p2 dB, Standard $p0 dB"

echo "== 5. the wider filters run only when needed"
decode "$T/M2.wav" 0 m2t0 >/dev/null; decode "$T/M2.wav" 1 m2t1 >/dev/null
grep -q ALTFILTER "$T/trace_m2t0" && bad "Standard: the wider filters ran for a Martin 2 picture" || ok "Standard: no wider filters for Martin 2"
grep -q ALTFILTER "$T/trace_m2t1" && ok "Sharp: the wider filters ran" || bad "Sharp: no ALTFILTER event in the trace"

echo "$pass passed, $fail failed"
[ $fail -eq 0 ]
