#!/bin/bash
# Test suite of the analog OFDM modes: TX -> channel -> RX through the loopback harness.
# Every impairment is judged against a reference run of the same picture, so the thresholds do not depend on the picture.
#
#   run.sh                         builds ./build/ofdmloop, then runs everything
#   PICTURE=file.png run.sh        another picture (default: the card of tests/jb60_loopback)
#   QSSTV_BIN=/path/to/app run.sh  the coexistence check uses this application (default build-cmake/qsstv-experimental)
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
BIN=$HERE/build/ofdmloop
PIC=${PICTURE:-card}
QSSTV=${QSSTV_BIN:-$REPO/build-cmake/qsstv-experimental}
"$HERE/build.sh" >/dev/null || { echo "build failed"; exit 2; }
export QT_QPA_PLATFORM=offscreen
NSYM=300
pass=0; fail=0
ok()  { echo "  ok   $1"; pass=$((pass+1)); }
bad() { echo "  FAIL $1"; fail=$((fail+1)); }
# last PSNR (all channels) of a run, or NA when the receiver did not lock
psnr() { nice -n 19 "$BIN" "$@" --image "$PIC" --nsym $NSYM --taus 1.0 | awk '/PSNR/{p=$7} /NOT ACQUIRED/{p="NA"} END{print (p==""?"NA":p)}'; }
ge() { awk -v a="$1" -v b="$2" 'BEGIN{exit !(a!="NA" && a>=b)}'; }
# within "name" "value" "reference" "allowed loss in dB"
within() { if ge "$2" "$(awk -v r="$3" -v d="$4" 'BEGIN{print r-d}')"; then ok "$1: $2 dB (reference $3, may lose $4)"; else bad "$1: $2 dB (reference $3, may lose $4)"; fi; }

echo "== internal checks"
"$BIN" --selftest | sed 's/^/  /' | grep -E "ok|FAIL|passed|FAILED" | grep -v "^  *SSB schedule" ; [ ${PIPESTATUS[0]} = 0 ] && pass=$((pass+1)) || fail=$((fail+1))

echo "== the schedule is the same on every machine (golden checksums, 686 symbols)"
got=$("$BIN" --checksum 686)
GOLD="jb31 0x7978A584  jb124 0x7C999B41"
[ "$got" = "$GOLD" ] && ok "schedule checksums $got" || bad "schedule checksums changed: $got (golden: $GOLD)"

echo "== SSB mode, picture '$PIC', $NSYM symbols ($(awk -v n=$NSYM 'BEGIN{printf "%.1f",n*0.045}') s)"
base25=$(psnr ssb --snr 25); echo "  reference: SNR 25 dB -> $base25 dB"
clean=$(psnr ssb);            echo "  reference: no noise  -> $clean dB"
within "carrier offset +45 Hz (found from the leader)"  "$(psnr ssb --snr 25 --foff 45)"  "$base25" 1.0
within "carrier offset -45 Hz"                          "$(psnr ssb --snr 25 --foff -45)" "$base25" 1.0
within "starts 900 ms late"                              "$(psnr ssb --snr 25 --tshift 900)" "$base25" 0.5
within "sound card clock +150 ppm"                       "$(psnr ssb --snr 25 --clock-err 0.00015)"  "$base25" 1.0
within "sound card clock -150 ppm"                       "$(psnr ssb --snr 25 --clock-err -0.00015)" "$base25" 1.0
within "HF fading, good"                                 "$(psnr ssb --snr 25 --fade good)"     "$base25" 6
within "HF fading, moderate"                             "$(psnr ssb --snr 25 --fade moderate)" "$base25" 8
within "HF fading, poor"                                 "$(psnr ssb --snr 25 --fade poor)"     "$base25" 12
erased() { nice -n 19 "$BIN" "$@" --image "$PIC" --nsym $NSYM --taus 1.0 | awk '/symbols erased/{e=$3} END{print (e==""?"NA":e)}'; }
atmost() { awk -v a="$2" -v b="$3" 'BEGIN{exit !(a!="NA" && a<=b)}' && ok "$1: $2 (at most $3)" || bad "$1: $2 (at most $3)"; }
# a step in the timing of the sound (a USB sound card that repeats or drops a millisecond) ruins the symbol that holds it: the receiver leaves it out,
# and must not do that for anything else
atmost "no symbol is left out in noise (25 dB)"          "$(erased ssb --snr 25)" 0
atmost "no symbol is left out in HF fading, moderate"    "$(erased ssb --snr 25 --fade moderate)" 1
atmost "no symbol is left out in HF fading, poor"        "$(erased ssb --snr 30 --fade poor)" 3
atmost "no symbol is left out with a clock 150 ppm off"  "$(erased ssb --snr 25 --clock-err 0.00015)" 0
# (a flat channel with little noise: what the step does to the pilots is then plain to see; every one drops 47 samples of 48 kHz, as the sound card of the packet server does)
flat=$(psnr ssb --snr 35 --no-ssb)
within "a step in the timing of the sound (47 samples dropped)" "$(psnr ssb --snr 35 --no-ssb --steps 8.0)" "$flat" 0.2
e=$(erased ssb --snr 35 --no-ssb --steps 8.0); awk -v e="$e" 'BEGIN{exit !(e!="NA" && e>=1 && e<=3)}' && ok "the symbols with the step are left out: $e" || bad "the symbols with the step are left out: $e (1 to 3 expected)"
atmost "no symbol is left out in a flat channel without steps" "$(erased ssb --snr 35 --no-ssb)" 0
for spec in "8.0315|a step that falls where the pilots hardly show it|--steps 8.0315" "8.0|a step of two frames (96 samples)|--steps 8.0 --step-samples 96" "8.0|a step that repeats a frame instead of dropping it|--steps 8.0 --step-repeat"; do
  IFS='|' read -r t what opts <<<"$spec"
  e=$(erased ssb --snr 35 --no-ssb $opts); awk -v e="$e" 'BEGIN{exit !(e!="NA" && e>=1 && e<=3)}' && ok "$what is left out: $e" || bad "$what is left out: $e (1 to 3 expected)"
done
# a jump in time (audio dropped or repeated on the way): followed, and never found where there is none
jumps() { nice -n 19 "$BIN" "$@" --image "$PIC" --nsym $NSYM --taus 1.0 | awk '/jumps found/{e=$3} END{print (e==""?"NA":e)}'; }
atmost "no jump is found in noise (25 dB)"                "$(jumps ssb --snr 25)" 0
atmost "no jump is found in noise (6 dB)"                 "$(jumps ssb --snr 6)" 0
atmost "no jump is found in HF fading, moderate"          "$(jumps ssb --snr 25 --fade moderate)" 0
atmost "no jump is found in HF fading, poor"              "$(jumps ssb --snr 30 --fade poor)" 0
atmost "no jump is found with a step of 1 ms (that is left to the step test)" "$(jumps ssb --snr 35 --no-ssb --steps 8.0)" 0
for spec in "20 ms dropped|--steps 8.0 --step-samples 960" "20 ms repeated|--steps 8.0 --step-samples 960 --step-repeat" "5 ms dropped|--steps 8.0 --step-samples 240" "60 ms dropped|--steps 8.0 --step-samples 2880"; do
  IFS='|' read -r what opts <<<"$spec"
  within "$what" "$(psnr ssb --snr 35 --no-ssb $opts)" "$flat" 0.3
  e=$(jumps ssb --snr 35 --no-ssb $opts); [ "$e" = 1 ] && ok "$what: one jump found" || bad "$what: jumps found: $e (1 expected)"
done
within "20 ms dropped, with the carrier 45 Hz off"        "$(psnr ssb --snr 25 --foff 45 --steps 8.0 --step-samples 960)" "$base25" 1.0
f=$(psnr ssb --snr 25 --fade flutter); echo "  info   flutter fading (10 Hz Doppler spread): $f dB (the 25 Hz carrier spacing cannot follow it: expected to fail)"
base15=$(psnr ssb --snr 15); base10=$(psnr ssb --snr 10)
ge "$base25" "$(awk -v a=$base15 'BEGIN{print a+1}')" && ge "$base15" "$(awk -v a=$base10 'BEGIN{print a+1}')" && ok "quality follows SNR: 25 dB $base25, 15 dB $base15, 10 dB $base10" || bad "quality does not follow SNR: 25 dB $base25, 15 dB $base15, 10 dB $base10"

echo "== progressive: every prefix of a transmission is as good as a transmission made for that length"
out=$(nice -n 19 "$BIN" ssb --snr 25 --image "$PIC" --nsym $NSYM --taus 0.1,0.2,0.4,0.7,1.0 | awk '/PSNR/{print $7}' | paste -sd' ')
echo "  prefix PSNR at 10/20/40/70/100 %: $out"
echo "$out" | awk '{m=1; for(i=2;i<=NF;i++) if($i<$(i-1)-0.05) m=0; exit !m}' && ok "quality never falls as more is received" || bad "quality falls as more is received"
pre=$(nice -n 19 "$BIN" ssb --snr 25 --image "$PIC" --nsym $NSYM --taus 0.4 | awk '/PSNR/{print $7}')
ded=$(nice -n 19 "$BIN" ssb --snr 25 --image "$PIC" --nsym $((NSYM*4/10)) --taus 1.0 | awk '/PSNR/{print $7}')
within "first 40% of a $NSYM symbol transmission vs one made for $((NSYM*4/10)) symbols" "$pre" "$ded" 0.7

echo "== flat areas: block structure of the error (1.0 = none; the block DCT it replaced had 2.8 at 40% and 1.9 at 100% of the time)"
blk() { nice -n 19 "$BIN" "$@" --snr 20 --image "$PIC" --nsym $NSYM --taus 0.4,1.0 | awk '/PSNR/{split($NF,a,"/"); v=v" "a[1]} END{print v}'; }
lw=$(blk ssb --decoder wiener); ls_=$(blk ssb --decoder smooth)
echo "  Wiener:$lw   smooth decoder:$ls_   (at 40% / 100%)"
for i in 1 2; do
  l=$(echo $ls_ | awk -v i=$i '{print $i}'); lwi=$(echo $lw | awk -v i=$i '{print $i}')
  awk -v l=$l 'BEGIN{exit !(l<=1.3)}' && ok "smooth decoder: almost no block structure ($l)" || bad "smooth decoder: block structure $l"
  awk -v l=$lwi 'BEGIN{exit !(l<=1.6)}' && ok "even plain Wiener has almost no block structure ($lwi)" || bad "plain Wiener: block structure $lwi"
done
sp=$(nice -n 19 "$BIN" ssb --snr 20 --image "$PIC" --nsym $NSYM --taus 1.0 --decoder smooth | awk '/PSNR/{print $7}'); wp=$(nice -n 19 "$BIN" ssb --snr 20 --image "$PIC" --nsym $NSYM --taus 1.0 --decoder wiener | awk '/PSNR/{print $7}')
within "the smooth decoder costs no PSNR (smooth $sp, Wiener $wp)" "$sp" "$wp" 0.3

echo "== JB124 (640x496, the picture of PD120): the same modem, 40 s of it"
HDN=900
hdp() { nice -n 19 "$BIN" ssb --hd "$@" --image "$PIC" --nsym $HDN --taus 1.0 | awk '/PSNR/{p=$7} /NOT ACQUIRED/{p="NA"} END{print (p==""?"NA":p)}'; }
hbase=$(hdp --snr 25); echo "  reference: SNR 25 dB -> $hbase dB"
within "JB124: carrier offset +45 Hz, late start and clock error together" "$(hdp --snr 25 --foff 45 --tshift 900 --clock-err 0.0001)" "$hbase" 1.0
within "JB124: HF fading, moderate" "$(hdp --snr 25 --fade moderate)" "$hbase" 8
out=$(nice -n 19 "$BIN" ssb --hd --snr 25 --image "$PIC" --nsym $HDN --taus 0.1,0.25,0.5,1.0 | awk '/PSNR/{print $7}' | paste -sd' ')
echo "  PSNR at 10/25/50/100 % of 40 s: $out"
echo "$out" | awk '{m=1; for(i=2;i<=NF;i++) if($i<$(i-1)-0.05) m=0; exit !m}' && ok "JB124: quality never falls as more is received" || bad "JB124: quality falls as more is received"
v=$(nice -n 19 "$BIN" ssb --hd --snr 25 --image "$PIC" --nsym 60 --taus 1.0 | awk '/vis 0x/{print $2,$3}')
[ "$v" = "0x1A23 (JB124)" ] && ok "VIS code names the JB124 mode ($v)" || bad "VIS code of JB124: $v"

echo "== through the audio of an FM radio (pre-emphasis, deviation limiter, f^2 noise, de-emphasis, 300-3000 Hz)"
fm25=$(psnr fm --snr 25); echo "  reference: SNR 25 dB -> $fm25 dB"
v=$(nice -n 19 "$BIN" ssb --snr 25 --image "$PIC" --nsym 60 --taus 1.0 | awk '/vis 0x/{print $2,$3}')
[ "$v" = "0x1923 (JB31)" ] && ok "VIS code names the JB31 mode ($v)" || bad "VIS code of JB31: $v"
within "limiter at 0.8 of the clean peak"  "$(psnr fm --snr 25 --fm-limit 0.8)" "$fm25" 3
within "limiter at 0.6 of the clean peak"  "$(psnr fm --snr 25 --fm-limit 0.6)" "$fm25" 6
within "late start and clock error"        "$(psnr fm --snr 25 --tshift 500 --clock-err 0.0001)" "$fm25" 1.0

echo "== the application receives JB31 (the real receiver, headless --batch)"
if [ -x "$QSSTV" ]; then
  T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
  REALHOME=$HOME
  WT="env HOME=$HOME python3 $HERE/wavtool.py"      # (numpy and Pillow are in the real home's site-packages)
  export HOME=$T/home XDG_CONFIG_HOME=$T/home/.config XDG_DATA_HOME=$T/home/.local/share; mkdir -p "$HOME"
  # decode: file, name -> the pictures it made, in order (names of the files)
  decode() { rm -rf "$T/o_$2"; timeout 600 "$QSSTV" --batch -o "$T/o_$2" "$1" >"$T/$2.log" 2>&1; echo $?; ls "$T/o_$2" 2>/dev/null | tr '\n' ' '; }
  # name, harness scenario: clean-ish, the FM radio chain, and fading (the end of the picture is found from its pilots: fades must not end it)
  for spec in "ssb:ssb --snr 20" "fm:fm --snr 20" "fade:ssb --snr 25 --fade moderate" "poorfade:ssb --snr 30 --fade poor"; do
    m=${spec%%:*}; sc=${spec#*:}
    nice -n 19 "$BIN" $sc --image "$PIC" --nsym 686 --taus 1.0 --wav "$T/$m.wav" --shots "$T/h_$m" >/dev/null
    r=$(decode "$T/$m.wav" $m); rc=$(echo "$r" | head -1); files=$(echo "$r" | tail -1)
    n=$(ls "$T/o_$m" 2>/dev/null | wc -l)
    if [ "$rc" = 0 ] && [ "$n" = 1 ] && [[ "$files" == *_JB31.png* ]]; then
      d=$($WT psnr "$T/o_$m/$(ls "$T/o_$m" | head -1)" "$T/h_${m}_00.png")
      awk -v d="$d" 'BEGIN{exit !(d>=35)}' && ok "$m: the application decodes JB31 ($files), as the harness does (agree to $d dB)" || bad "$m: the picture differs from the harness (agree to $d dB only)"
    else bad "$m: exit $rc, files: $files"; fi
  done
  # the program's own transmitter into its own receiver (--encode makes the audio the Transmit tab sends: header, picture, then the ID tones
  # and silence the settings ask for); the longer the transmission, the better the picture
  prev=0
  for len in 10 20 25 30; do      # (20 and 25 s once ended inside the FSK ID that follows: how its bits fall on the symbols depends on the length)
    timeout 600 "$QSSTV" --encode "$REPO/tests/jb60_loopback/images/card.png" --mode JB31 --length $len --wav-out "$T/tx$len.wav" >/dev/null 2>&1
    r=$(decode "$T/tx$len.wav" tx$len); rc=$(echo "$r" | head -1); files=$(echo "$r" | tail -1)
    if [ "$rc" = 0 ] && [[ "$files" == *_JB31.png* ]] && [ "$(ls "$T/o_tx$len" | wc -l)" = 1 ]; then
      q=$(env HOME=$REALHOME python3 - "$T/o_tx$len/$(ls "$T/o_tx$len" | head -1)" "$REPO/tests/jb60_loopback/images/card.png" <<'EOF2'
import sys
import numpy as np
from PIL import Image
a = np.asarray(Image.open(sys.argv[1]).convert('RGB'), float)
b = np.asarray(Image.open(sys.argv[2]).convert('RGB').resize((320, 240), Image.LANCZOS), float)
print('%.1f' % (10 * np.log10(255.0 ** 2 / ((a - b) ** 2).mean())))
EOF2
)
      awk -v q="$q" -v p="$prev" 'BEGIN{exit !(q>=19.0 && q>p)}' && ok "--encode --length $len, then --batch: one JB31 picture, $q dB against the card (more than $prev dB of the shorter one)" || bad "--length $len: $q dB (needs 19 dB, and more than the $prev dB of the shorter one)"
      prev=$q
    else bad "--length $len: exit $rc, files: $files"; fi
  done
  # JB124, 640x496: the program's own transmitter into its own receiver; 640x496 comes out, and the longer, the better
  prevh=0
  for len in 40 80; do
    timeout 900 "$QSSTV" --encode "$REPO/tests/jb60_loopback/images/card.png" --mode JB124 --length $len --wav-out "$T/hd$len.wav" >/dev/null 2>&1
    r=$(decode "$T/hd$len.wav" hd$len); rc=$(echo "$r" | head -1); files=$(echo "$r" | tail -1)
    if [ "$rc" = 0 ] && [[ "$files" == *_JB124.png* ]] && [ "$(ls "$T/o_hd$len" | wc -l)" = 1 ]; then
      q=$(env HOME=$REALHOME python3 - "$T/o_hd$len/$(ls "$T/o_hd$len" | head -1)" "$REPO/tests/jb60_loopback/images/card.png" <<'EOF3'
import sys
import numpy as np
from PIL import Image
o = Image.open(sys.argv[1]).convert('RGB')
a = np.asarray(o, float)
b = np.asarray(Image.open(sys.argv[2]).convert('RGB').resize((640, 496), Image.LANCZOS), float)
print('%.1f' % (10 * np.log10(255.0 ** 2 / ((a - b) ** 2).mean())) if o.size == (640, 496) else '0')
EOF3
)
      awk -v q="$q" -v p="$prevh" 'BEGIN{exit !(q>=17.5 && q>p)}' && ok "--encode --mode JB124 --length $len, then --batch: one 640x496 picture, $q dB against the card (more than $prevh dB of the shorter one)" || bad "JB124 --length $len: $q dB (needs 17.5 dB, and more than the $prevh dB of the shorter one)"
      prevh=$q
    else bad "JB124 --length $len: exit $rc, files: $files"; fi
  done
  timeout 60 "$QSSTV" --encode "$REPO/tests/jb60_loopback/images/card.png" --mode JB124 --length 20 --wav-out "$T/x.wav" >/dev/null 2>&1 && bad "JB124 --length 20 was accepted (30 to 290)" || ok "JB124 --length 20 is refused (30 to 290)"
  # the call sign behind the picture (the FSK ID of the default settings) is read, as it is behind the other modes
  rm -f "$T/id.trace"
  QSSTV_RX_TRACE="$T/id.trace" timeout 600 "$QSSTV" --batch -o "$T/o_id" "$T/tx10.wav" >/dev/null 2>&1
  [ "$(grep -a -c -P '\tFSKID\t.*call=NOCALL' "$T/id.trace" 2>/dev/null)" = 1 ] && ok "the FSK ID that follows a JB31 picture is decoded (call=NOCALL, once)" || bad "the FSK ID behind a JB31 picture: $(grep -a -P '\tFSKID\t' "$T/id.trace" 2>/dev/null | head -2)"
  # Quality Enhance > JB31/JB124 Smooth: the finished picture is the smooth decoder's (on, the default) or the plain estimate (off)
  CONF="$HOME/.config/qsstv-experimental/qsstv-experimental.conf"
  rm -rf "$T/o_sm_on" "$T/o_sm_off"
  timeout 600 "$QSSTV" --batch -o "$T/o_sm_on" "$T/tx10.wav" >/dev/null 2>&1
  "$BIN" --decode-wav "$T/tx10.wav" --out "$T/h_smooth" >/dev/null
  "$BIN" --decode-wav "$T/tx10.wav" --decoder wiener --out "$T/h_plain" >/dev/null
  d1=$($WT psnr "$T/o_sm_on/$(ls "$T/o_sm_on" | head -1)" "$T/h_smooth_rx.png")
  printf '\n[RX]\nofdmSmooth=false\n' >> "$CONF"
  timeout 600 "$QSSTV" --batch -o "$T/o_sm_off" "$T/tx10.wav" >/dev/null 2>&1
  d2=$($WT psnr "$T/o_sm_off/$(ls "$T/o_sm_off" | head -1)" "$T/h_plain_rx.png")
  d3=$($WT psnr "$T/o_sm_on/$(ls "$T/o_sm_on" | head -1)" "$T/o_sm_off/$(ls "$T/o_sm_off" | head -1)")
  awk -v a="$d1" -v b="$d2" -v c="$d3" 'BEGIN{exit !(a>=45 && b>=45 && c<45)}' && ok "JB31 Smooth: on gives the smooth decoder's picture ($d1 dB), off the plain estimate ($d2 dB), and they differ ($d3 dB)" || bad "JB31 Smooth: on $d1 dB, off $d2 dB, on against off $d3 dB"
  timeout 60 "$QSSTV" --encode "$REPO/tests/jb60_loopback/images/card.png" --mode JB31 --length 5 --wav-out "$T/x.wav" >/dev/null 2>&1 && bad "--length 5 was accepted (10 to 240)" || ok "--length 5 is refused (10 to 240)"
  # with line modes in the same recording: Robot 36, JB31, Martin 1, in this order
  for md in R36 M1; do timeout 300 "$QSSTV" --encode "$REPO/tests/jb60_loopback/images/card.png" --mode $md --wav-out "$T/$md.wav" >/dev/null 2>&1; done
  $WT mix "$T/mix.wav" "$T/R36.wav" "$T/ssb.wav" "$T/M1.wav"
  r=$(decode "$T/mix.wav" mix); files=$(echo "$r" | tail -1)
  [[ "$files" == *_R36.png* && "$files" == *_JB31.png* && "$files" == *_M1.png* && "$(ls "$T/o_mix" | wc -l)" = 3 ]] && ok "Robot 36, JB31 and Martin 1 in one recording: all three ($files)" || bad "mixed recording: $files"
  # nothing but noise
  $WT noise "$T/noise.wav" 40
  r=$(decode "$T/noise.wav" noise)
  [ "$(ls "$T/o_noise" 2>/dev/null | wc -l)" = 0 ] && ok "noise only: no picture" || bad "noise only: $(echo "$r" | tail -1)"
else
  echo "  skipped (no application at $QSSTV)"
fi
echo "== $pass passed, $fail failed"
[ $fail = 0 ]
