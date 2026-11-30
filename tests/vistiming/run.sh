#!/bin/bash
# What a VIS code does while a picture is running (issue #213, found in the recording of 14.230 MHz on 11/29-11/30).
#
# A picture that pulses started (no VIS code) goes silent and a VIS code of the next picture comes: the next picture starts from its code and
# is whole. Before, the code was accepted and ignored; the receiver sat on the dead picture until it gave up (16 s for a Scottie 1) and found the
# next picture by its pulses, 19 s late, with its first lines missing and its rows misplaced (a Martin 2 in the recording).
#
# (Moving a picture that a VIS code started to where the sync events of the train detector are was tried and dropped: on live HF it moved good
# pictures by 16 to 35 pixels in 3 of about 25 pictures, and helped one.)
#
#   tests/vistiming/run.sh                  # uses ../../build-cmake/qsstv-experimental
#   QSSTV_BIN=/path/to/qsstv-experimental tests/vistiming/run.sh
#
# Needs python3 with numpy and Pillow.
HERE=$(cd "$(dirname "$0")" && pwd)
QSSTV=${QSSTV_BIN:-$HERE/../../build-cmake/qsstv-experimental}
[ -x "$QSSTV" ] || { echo "qsstv-experimental not found at $QSSTV (set QSSTV_BIN)"; exit 2; }
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
export QT_QPA_PLATFORM=offscreen
app() { HOME=$T/home XDG_CONFIG_HOME=$T/home/.config XDG_DATA_HOME=$T/home/.local/share "$QSSTV" "$@" 2>&1 | grep -v VDPAU; }
mkdir -p "$T/home/.config/qsstv-experimental"
printf '[RX]\nautoSave=true\nautoSlantAdjust=true\nminCompletion=0\nsensitivity=1\nsstvModeIndexRx=0\n' > "$T/home/.config/qsstv-experimental/qsstv-experimental.conf"
pass=0; fail=0
ok()  { echo "  ok   $1"; pass=$((pass+1)); }
bad() { echo "  FAIL $1"; fail=$((fail+1)); }
PIC="$HERE/known_320x240.png"
for m in S1 M2 R36; do app --encode "$PIC" --mode $m --wav-out "$T/$m.wav" >/dev/null; done
# where the VIS code of a transmission ends (the receiver trace of a clean decode)
visend() { rm -rf "$T/o"; mkdir "$T/o"; QSSTV_RX_TRACE="$T/tr_v" app --batch --min-complete 0 -o "$T/o" "$1" >/dev/null; sed -n 's/.*\tVIS\t.*end=\([0-9.]*\).*/\1/p' "$T/tr_v" | head -1; }
decode() { rm -rf "$T/o"; mkdir "$T/o"; QSSTV_RX_TRACE="$T/trace_$2" app --batch --min-complete 0 -o "$T/o" "$1" >/dev/null; }

echo "== 1. a VIS code while a picture that pulses started has gone silent"
vs=$(visend "$T/S1.wav")
# Scottie 1 without its VIS code, 25 s of it (it goes silent in the middle of the picture), then a Martin 2 with its code, at 1 dB SNR (the code is
# decoded, the pulses of its leader are not found: in a clean signal they end the picture by a retrace, and that always worked)
python3 "$HERE/wavtool.py" "$T/s1m2.wav" "$T/S1.wav:$(awk -v v=$vs 'BEGIN{printf "%.2f",v+0.06}'):$(awk -v v=$vs 'BEGIN{printf "%.2f",v+25}')" "$T/M2.wav" --gap 0.3 --snr 1 --seed 1
decode "$T/s1m2.wav" a
grep -a -q $'\tLOST\t.*reason=viscode' "$T/trace_a" && ok "the picture that went silent is ended by the VIS code" || bad "the silent picture was not ended by the code"
grep -a $'\tDETECT\t' "$T/trace_a" | grep -a 'mode=M2' | grep -a -q 'via=vis-start' && ok "the Martin 2 starts from its VIS code" || bad "the Martin 2 was not started from its code"
grep -a $'\tSAVE\t' "$T/trace_a" | grep -a 'mode=M2' | grep -a -q 'lines=256.*cause=imageend\|cause=imageend.*lines=256' && ok "the Martin 2 is whole (256 lines)" || bad "the Martin 2 is not whole"

echo
echo "$pass passed, $fail failed"
[ $fail = 0 ]
