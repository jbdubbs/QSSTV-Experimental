#!/bin/bash
# End-to-end test of decoding from a file with the real application:  qsstv-experimental --batch
#
# The loopback harness (tests/jb60_loopback) writes WAV files with the real transmitter preamble and VIS, and
# the built qsstv-experimental decodes them headless, so VIS detection, line sync, and the file
# reader are all exercised. The application runs with a throw-away HOME, so your settings are not touched.
#
#   tests/filedecode/run.sh                       # uses ../../build-cmake/qsstv-experimental
#   QSSTV_BIN=/path/to/qsstv-experimental tests/filedecode/run.sh
#
# Needs: the built qsstv-experimental, g++/Qt6 headers (for the harness), and ffmpeg (optional: adds format/rate variants).
HERE=$(cd "$(dirname "$0")" && pwd)
QSSTV=${QSSTV_BIN:-$HERE/../../build-cmake/qsstv-experimental}
LB="$HERE/../jb60_loopback/loopback"
[ -x "$QSSTV" ] || { echo "qsstv-experimental not found at $QSSTV (set QSSTV_BIN)"; exit 2; }
"$HERE/../jb60_loopback/ensure.sh" && [ -x "$LB" ] || { echo "cannot build the loopback harness"; exit 2; }

T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
export HOME=$T/home XDG_CONFIG_HOME=$T/home/.config XDG_DATA_HOME=$T/home/.local/share QT_QPA_PLATFORM=offscreen
mkdir -p "$HOME"

pass=0; fail=0
ok()  { echo "  ok   $1"; pass=$((pass+1)); }
bad() { echo "  FAIL $1"; fail=$((fail+1)); }
# check "name" expected_exit actual_exit
expect_exit() { [ "$2" = "$3" ] && ok "$1 (exit $3)" || bad "$1: exit $3, expected $2"; }
luma() { "$LB" --compare "$1" "$2" | awk '{print $3}'; }          # luma PSNR of two PNGs
ge()   { awk -v a="$1" -v b="$2" 'BEGIN{exit !(a>=b)}'; }         # a >= b
# macOS has no timeout(1) (coreutils provides gtimeout); run without a limit if neither exists
TMO=$(command -v timeout || command -v gtimeout)
run()  { ${TMO:+$TMO 300} "$QSSTV" --batch "$@" 2>"$T/stderr"; }        # batch decode; stdout is the result lines

echo "== generating recordings"
for m in jb pd; do
  "$LB" $m --image card --vis --wav "$T/$m.wav" --out "$T/$m" > "$T/$m.harness"
  eval "harness_$m=$(awk '/PSNR/{print $9}' "$T/$m.harness")"
done
"$LB" jb --image card --vis --count 2 --wav "$T/jb2.wav" > /dev/null
# Timing references (see the receive-timing check below): the harness decodes with the same trimmed RX back porch
# as the application but, unlike the application, has no sync-detector lag, so it must be delayed by that lag.
"$LB" jb --image card --tshift 2 --out "$T/jbref" > /dev/null

echo "== decode, QSSTV engine (VIS detection + sync through the real app)"
declare -A MODE=([jb]=JB60 [pd]=PD120)
for m in jb pd; do
  run -o "$T/o_$m" "$T/$m.wav"; rc=$?
  expect_exit "$m: exit code" 0 $rc
  png="$T/o_$m/${m}_1_${MODE[$m]}.png"
  if [ -f "$png" ]; then
    l=$(luma "$T/${m}_src.png" "$png"); h=$(eval echo \$harness_$m)
    ge "$l" "$(awk -v h="$h" 'BEGIN{print h-1.0}')" && ok "$m: luma PSNR $l dB (harness $h dB)" || bad "$m: luma PSNR $l dB, harness $h dB"
  else
    bad "$m: no ${MODE[$m]} picture written"
  fi
done

echo "== JB60 receive-timing regression"
# JB60's RX back porch (src/sstv/sstvparam.cpp) trims out the ~2.5 sample (12 kHz) lag between the sync
# detector's filter chain and the video filter's, so the application samples where an ideal receiver would. The
# loopback harness uses the same trimmed porch but starts its line timing from the transmitter (no sync detector,
# so no lag to cancel), which leaves it ~2 samples early; its reference is therefore generated with --tshift 2,
# the lag the trim cancels. Measured: the application matches that reference at 54 dB (tshift 1.5: 42, 2.5: 47);
# against an unshifted reference it reads ~31 dB however correct the timing is (issue #16 -- the check compared
# against the wrong reference). NOTE what this guards: the harness shares sstvparam.cpp, so changing the trim
# moves both sides and is NOT caught here (verified: bp 0.00208 still reads 54 dB). It catches a change in the
# sync detector / video chain lag relative to the harness's model, e.g. a filter or buffering change in the
# application.
# 35 dB leaves headroom for machine to machine filter-arithmetic noise.
timing_check() {
  local label=$1 ref=$2 png=$3
  if [ -f "$png" ]; then
    local l=$(luma "$ref" "$png")
    ge "$l" 35 && ok "$label: matches the harness at the application's sync lag, luma PSNR $l dB" \
                || bad "$label: matches the harness at the application's sync lag, luma PSNR $l dB (want >= 35 dB)"
  else
    bad "$label: no picture to check"
  fi
}
timing_check "jb narrow filter" "$T/jbref_rx.png" "$T/o_jb/jb_1_JB60.png"

echo "== Robot transmit/receive timing regression"
# The Robot rows in src/sstv/sstvparam.cpp follow the MMSSTV timing (R24: sync 6, porch 2, Y 92, gap 4, chroma 46 ms;
# R36/R72: sync 9, porch 3, Y 88/138, gap 6, chroma 44/69 ms) and the exact line periods (200/150/300 ms). They were
# off by ~1 ms both ways, so a picture came out ~2 px shifted left with a coloured line at the right edge (issue #117),
# and with the slightly long line periods it also slanted by up to 11 px. A TX -> RX round trip through the real
# application against the picture that was sent. Luma PSNR after the fix / before it:
# R24 27.9 / 18.6 dB, R36 20.3 / 17.3 dB, R72 26.5 / 18.3 dB (R36 is limited by its chroma subsampling), BW8
# 24.3 / 19.3 dB, BW12 19.7 / 18.7 dB (BW8/BW12: sync 6, porch 2, Y 58.9/92 ms; the round trip hides a TX error that
# the receiver shares, so for BW12 the margin is small -- the timing itself was checked against a spec signal).
if command -v ffmpeg >/dev/null; then
  for spec in R24:160x120:24 R36:320x240:19 R72:320x240:23 BW8:160x120:23 BW12:160x120:19; do
    m=${spec%%:*}; rest=${spec#*:}; size=${rest%%:*}; min=${rest##*:}
    ffmpeg -loglevel error -y -i "$HERE/../jb60_loopback/images/card.png" -vf "scale=${size/x/:}:flags=lanczos" "$T/${m}src.png" \
      && "$QSSTV" --encode "$T/${m}src.png" --mode $m --wav-out "$T/$m.wav" >/dev/null 2>&1 \
      && mkdir -p "$T/o_$m" && run -o "$T/o_$m" "$T/$m.wav" >/dev/null
    png=$(ls "$T"/o_$m/*.png 2>/dev/null | head -1)
    if [ -n "$png" ]; then
      l=$(luma "$T/${m}src.png" "$png")
      ge "$l" $min && ok "$m round trip: luma PSNR $l dB" || bad "$m round trip: luma PSNR $l dB (want >= $min dB)"
    else bad "$m round trip: no picture to check"; fi
  done
else echo "  skip Robot round trips: ffmpeg not installed (needed to scale the test image)"; fi

echo "== the header of a written WAV file"
# The RIFF and data sizes must match the file: a reader that believes a short RIFF size sees no audio.
u32()  { od -An -tu4 -j"$2" -N4 "$1" | tr -d ' '; }
if "$QSSTV" --encode "$HERE/../jb60_loopback/images/card.png" --mode JB60 --wav-out "$T/hdr.wav" >/dev/null 2>&1; then
  n=$(wc -c < "$T/hdr.wav" | tr -d ' ')
  [ "$(u32 "$T/hdr.wav" 4)" = "$((n-8))" ] && ok "RIFF size matches the file" || bad "RIFF size $(u32 "$T/hdr.wav" 4), file $n bytes"
  [ "$(u32 "$T/hdr.wav" 40)" = "$((n-44))" ] && ok "data size matches the file" || bad "data size $(u32 "$T/hdr.wav" 40), file $n bytes"
else bad "--encode for the header check"; fi

echo "== options"
run --mode PD120 -o "$T/o_mode" "$T/pd.wav"; expect_exit "forced correct mode" 0 $?
run --mode M1 -o "$T/o_wrongmode" "$T/pd.wav"; expect_exit "forced wrong mode finds nothing" 1 $?
run -o "$T/o_two" "$T/jb2.wav"; rc=$?
n=$(ls "$T"/o_two/*.png 2>/dev/null | wc -l | tr -d ' ')
[ $rc = 0 ] && [ "$n" = 2 ] && ok "two pictures in one file -> $n files" || bad "two pictures in one file: exit $rc, $n files"

echo "== truncated recording (40% and 75% of the audio)"
# the receiver counts lines: the 40% cut reaches 46% of the 496 lines, the 75% cut well over 50%
python3 - "$T/jb.wav" "$T/trunc.wav" "$T/trunc75.wav" <<'EOF'
import sys
d=open(sys.argv[1],'rb').read()
open(sys.argv[2],'wb').write(d[:44+int((len(d)-44)*0.40)])
open(sys.argv[3],'wb').write(d[:44+int((len(d)-44)*0.75)])
EOF
# the default "Save if Complete (%)" is 50: the 75% file is kept, the 40% one (46% of the lines) is not
run -o "$T/o_trunc" "$T/trunc75.wav"; expect_exit "truncated file (75%) still saves the partial picture" 0 $?
run -o "$T/o_trunc40" "$T/trunc.wav"; expect_exit "the default Save if Complete (50) drops a 46% picture" 1 $?
# --min-complete overrides the saved "Save if Complete (%)" (default 50) for this run
run --min-complete 40 -o "$T/o_mc40" "$T/trunc.wav"; expect_exit "--min-complete 40 keeps a 46% picture" 0 $?
run --min-complete 60 -o "$T/o_mc60" "$T/trunc.wav"; expect_exit "--min-complete 60 drops a 46% picture" 1 $?
[ -z "$(ls "$T/o_mc60" 2>/dev/null)" ] && ok "--min-complete 60: nothing written" || bad "--min-complete 60 wrote $(ls "$T/o_mc60")"

if command -v ffmpeg >/dev/null; then
  echo "== other formats (ffmpeg): must decode like the 48 kHz file"
  base=$(luma "$T/jb_src.png" "$T/o_jb/jb_1_JB60.png")
  while read -r name args; do
    ffmpeg -loglevel error -y -i "$T/jb.wav" $args "$T/$name.wav" || { bad "$name: ffmpeg failed"; continue; }
    [ "$name" = list ] && { grep -aq LIST "$T/list.wav" && ok "list: the file really has a LIST chunk" || echo "  skip list: this ffmpeg wrote no LIST chunk, so the test is void"; }
    run -o "$T/o_$name" "$T/$name.wav"; rc=$?
    png="$T/o_$name/${name}_1_JB60.png"
    if [ $rc = 0 ] && [ -f "$png" ]; then
      l=$(luma "$T/jb_src.png" "$png")
      ge "$l" "$(awk -v b="$base" 'BEGIN{print b-0.3}')" && ok "$name: luma PSNR $l dB (48 kHz file $base dB)" || bad "$name: luma PSNR $l dB, 48 kHz file $base dB"
    else
      bad "$name: exit $rc, no picture"
    fi
  done <<'EOF'
44k1     -ar 44100
22k05    -ar 22050
8k_u8    -ar 8000 -c:a pcm_u8
96k_24   -ar 96000 -c:a pcm_s24le
st_f32   -ac 2 -c:a pcm_f32le
list     -c:a pcm_s16le -metadata title=x
EOF

  echo "== compressed formats via Qt Multimedia (mp3, flac, ogg, aac)"
  for ext in mp3 flac ogg aac; do
    # explicit codec: newer ffmpeg builds default .ogg to Opus, which Qt Multimedia may not decode
    if [ "$ext" = ogg ]; then
      # must be Vorbis (ffmpeg's default for .ogg can be Opus); some ffmpeg builds (Homebrew) lack libvorbis
      if ffmpeg -hide_banner -encoders 2>/dev/null | grep -q libvorbis; then
        ffmpeg -loglevel error -y -i "$T/jb.wav" -c:a libvorbis "$T/jbc.ogg" || { bad "ogg: ffmpeg failed"; continue; }
      elif command -v oggenc >/dev/null; then
        oggenc -Q -o "$T/jbc.ogg" "$T/jb.wav" || { bad "ogg: oggenc failed"; continue; }
      else echo "  skip ogg: no Vorbis encoder available, test is void"; continue; fi
    else
      ffmpeg -loglevel error -y -i "$T/jb.wav" "$T/jbc.$ext" || { bad "$ext: ffmpeg cannot encode it, skipped"; continue; }
    fi
    run -o "$T/o_c$ext" "$T/jbc.$ext"; rc=$?
    png="$T/o_c$ext/jbc_1_JB60.png"
    if [ $rc = 0 ] && [ -f "$png" ]; then ok "$ext: decoded a picture"; else bad "$ext: exit $rc, no picture"; head -c 300 "$T/stderr"; fi
  done
else
  echo "== (ffmpeg not installed: skipping the format/sample-rate variants)"
fi

echo "== bad input"
python3 -c "import wave; w=wave.open('$T/silence.wav','wb'); w.setnchannels(1); w.setsampwidth(2); w.setframerate(48000); w.writeframes(b'\\0\\0'*48000*20); w.close()"
run -o "$T/o_sil" "$T/silence.wav"; expect_exit "silence: no picture" 1 $?
echo "this is not audio" > "$T/notwav.wav"
run "$T/notwav.wav"; expect_exit "not a WAV file" 2 $?
grep -q "undecodable audio" "$T/stderr" && ok "not a WAV: message names the problem" || bad "not a WAV: no useful message ($(cat "$T/stderr"))"
run "$T/missing.wav"; expect_exit "missing file" 2 $?
run; expect_exit "--batch without files" 2 $?
run --mode NOSUCH "$T/jb.wav"; expect_exit "unknown --mode" 2 $?
run --min-complete abc "$T/jb.wav"; expect_exit "--min-complete not a number" 2 $?
run --min-complete 101 "$T/jb.wav"; expect_exit "--min-complete above 100" 2 $?
"$QSSTV" --min-complete 50 2>/dev/null; expect_exit "--min-complete without --batch/--listen" 2 $?

echo "== help works without a display"
out=$(env -u DISPLAY -u WAYLAND_DISPLAY -u QT_QPA_PLATFORM "$QSSTV" --help 2>&1); rc=$?
[ $rc = 0 ] && echo "$out" | grep -q -- "--batch" && ok "--help" || bad "--help (exit $rc)"
n=$(env -u DISPLAY -u WAYLAND_DISPLAY -u QT_QPA_PLATFORM "$QSSTV" --list-modes 2>&1 | grep -c JB60)
[ "$n" = 1 ] && ok "--list-modes lists JB60" || bad "--list-modes"

# --encode must not write the SSTV / DRM tab it switched to: a DRM encode left DRM saved, and the next SSTV --encode (same settings)
# stopped with "could not start the transmission". The macOS CI hit it, because settings there ignore $HOME.
echo "== --encode and the saved SSTV / DRM tab"
if "$QSSTV" --encode "$HERE/../drm/card160.png" --drm --drm-mode B --drm-qam 16 --drm-size 6000 --wav-out "$T/drmenc.wav" >/dev/null 2>&1; then
  "$QSSTV" --encode "$HERE/../jb60_loopback/images/card.png" --mode JB60 --wav-out "$T/afterdrm.wav" >/dev/null 2>&1
  expect_exit "SSTV --encode after a DRM --encode" 0 $?
else bad "DRM --encode"; fi
if [ "$(uname)" = Linux ]; then   # a GUI that was left in DRM: write the saved tab by hand (Linux settings follow XDG_CONFIG_HOME)
  mkdir -p "$XDG_CONFIG_HOME/qsstv-experimental"
  printf '[MAIN]\ntransmissionModeIndex=1\n' > "$XDG_CONFIG_HOME/qsstv-experimental/qsstv-experimental.conf"
  "$QSSTV" --encode "$HERE/../jb60_loopback/images/card.png" --mode JB60 --wav-out "$T/fromdrm.wav" >/dev/null 2>&1
  expect_exit "SSTV --encode when the saved tab is DRM" 0 $?
  grep -q '^transmissionModeIndex=1' "$XDG_CONFIG_HOME/qsstv-experimental/qsstv-experimental.conf" && ok "the saved tab is still DRM" || bad "--encode changed the saved tab"
fi

# --encode must not ask the first-run questions (#157): the menu-integration question of an AppImage (4 s after start) and the update
# question of the other installs (6 s) are boxes nobody can answer in a headless run, and a run that opens one never ends. The process is
# frozen from 3.5 s to 10.5 s, so both timers are overdue when it continues (the run itself takes about 5 s, which made the hang a race).
# The settings are new, so the questions are still open; $QSSTV's own children are frozen too (an AppImage runs the program as a child).
frozen_encode() {   # frozen_encode <name> [env options...]: 0 when the encode ends by itself, 1 when it hangs
  local h="$T/frozen-$1" pid i; shift
  mkdir -p "$h"
  env "$@" HOME="$h" XDG_CONFIG_HOME="$h/.config" XDG_DATA_HOME="$h/.local/share" "$QSSTV" --encode "$HERE/../jb60_loopback/images/card.png" \
      --mode JB60 --wav-out "$h/o.wav" >/dev/null 2>&1 &
  pid=$!
  ( sleep 3.5; kill -STOP $pid 2>/dev/null; pkill -STOP -P $pid 2>/dev/null; sleep 7; pkill -CONT -P $pid 2>/dev/null; kill -CONT $pid 2>/dev/null ) &
  for i in $(seq 45); do
    kill -0 $pid 2>/dev/null || { wait $pid 2>/dev/null; [ "$(wc -c <"$h/o.wav" | tr -d ' ')" -gt 6000000 ]; return; }
    sleep 1
  done
  pkill -9 -P $pid 2>/dev/null; kill -9 $pid 2>/dev/null; return 1
}
echo "== --encode asks no first-run question"
frozen_encode appimage APPIMAGE="$QSSTV" APPDIR="$HERE" && ok "AppImage: the menu-integration question does not stop --encode" || bad "AppImage: --encode hangs behind the menu-integration question"
frozen_encode plain -u APPIMAGE -u APPDIR && ok "other installs: the update question does not stop --encode" || bad "other installs: --encode hangs behind the update question"

echo
echo "passed $pass, failed $fail"
[ $fail = 0 ]
