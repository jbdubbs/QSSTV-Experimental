#!/bin/bash
# The macOS build and its checks, run on a Mac: the steps of the GitHub workflow (.github/workflows/macos.yml) on your own machine or VM.
# tools/macos-release.sh runs it in a macOS VM from Linux.
#
#   tools/macos-build.sh setup                  install what is needed (Homebrew must be there), once
#   tools/macos-build.sh build [--arch arm64|x86_64] [--no-test]
#                                               build, test and package WORK/out/QSSTV-Experimental-macos-<arch>.dmg
#
#   --arch      default: that of the Mac. An Apple Silicon Mac also builds x86_64 (Intel)
#   --no-test   leave out the headless decode, encode, AVIF and HEIC tests
#
# WORK (default ~/qsstv-build) holds Qt, the libraries, the build tree and the result; JOBS (default 8) is the number of compilers.
# Qt is the official one from qt.io (through aqtinstall), which has both architectures. The small libraries come from Homebrew for the
# Mac's own architecture; for Intel on Apple Silicon tools/build-macos-x86-deps.sh compiles them. A Mac that cannot run Intel programs
# (a virtual machine without a working Rosetta) builds the Intel app without testing it. Keep it bash 3.2: that is what macOS has.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
WORK=${WORK:-$HOME/qsstv-build}
JOBS=${JOBS:-8}
HOSTARCH=$(uname -m)
ARCH=$HOSTARCH
TEST=1
CMD=${1:-}
[ $# = 0 ] || shift
while [ $# -gt 0 ]; do
  case $1 in
    --arch) ARCH=${2:-}; shift 2 ;;
    --no-test) TEST=0; shift ;;
    *) CMD=""; shift ;;
  esac
done
CROSS=0
if [ "$ARCH" != "$HOSTARCH" ]; then
  [ "$ARCH" = x86_64 ] && [ "$HOSTARCH" = arm64 ] || { echo "a $HOSTARCH Mac cannot build $ARCH" >&2; exit 2; }
  CROSS=1
fi
QT_VERSION=${QT_VERSION:-6.11.2}       # as packaging/appimage/Dockerfile
KIMAGEFORMATS_TAG=v6.10.0              # as packaging/appimage/Dockerfile
QT_PREFIX=$WORK/Qt/$QT_VERSION/macos
KIF_PLUGIN=$WORK/kimg_avif-$KIMAGEFORMATS_TAG-qt$QT_VERSION-$ARCH.dylib
DEPS=$WORK/deps-$ARCH                   # the libraries of a cross build

[ "$(uname)" = Darwin ] || { echo "this runs on macOS; from Linux use tools/macos-release.sh" >&2; exit 2; }
BREW=$(command -v brew || true)
[ -n "$BREW" ] || { [ -x /opt/homebrew/bin/brew ] && BREW=/opt/homebrew/bin/brew; } || BREW=/usr/local/bin/brew
[ -x "$BREW" ] || { echo "Homebrew is not installed (https://brew.sh)" >&2; exit 2; }
eval "$("$BREW" shellenv)"
if [ $CROSS = 1 ]; then LIBS=$DEPS; else LIBS=$(brew --prefix); fi
step() { echo; echo "== $*"; }

setup() {
  step "Homebrew packages"
  HOMEBREW_NO_AUTO_UPDATE=1 brew install fftw openjpeg hamlib pkg-config cmake coreutils ffmpeg libvorbis vorbis-tools bash libavif meson ninja nasm
  mkdir -p "$WORK"
  [ -x "$WORK/venv/bin/aqt" ] || { python3 -m venv "$WORK/venv"; "$WORK/venv/bin/pip" install --quiet aqtinstall pillow; }
  if [ ! -x "$QT_PREFIX/bin/macdeployqt" ]; then
    step "Qt $QT_VERSION"
    "$WORK/venv/bin/aqt" install-qt mac desktop "$QT_VERSION" clang_64 -m qtmultimedia qtserialport qtimageformats -O "$WORK/Qt"
  fi
}

# Qt has no AVIF plugin, so to open AVIF files from disk KDE's kimg_avif is built against libavif, as in the AppImage and Windows builds
avif_plugin() {
  [ -f "$KIF_PLUGIN" ] && return 0
  step "AVIF image plugin"
  local d=$WORK/kif-build
  rm -rf "$WORK/kif-build"
  git clone -q --depth 1 --branch "$KIMAGEFORMATS_TAG" https://invent.kde.org/frameworks/extra-cmake-modules.git "$d/ecm"
  cmake -S "$d/ecm" -B "$d/ecm/build" -DCMAKE_INSTALL_PREFIX="$d/prefix" -DBUILD_TESTING=OFF -DBUILD_HTML_DOCS=OFF -DBUILD_MAN_DOCS=OFF -DBUILD_QTHELP_DOCS=OFF >/dev/null
  cmake --install "$d/ecm/build" >/dev/null
  git clone -q --depth 1 --branch "$KIMAGEFORMATS_TAG" https://invent.kde.org/frameworks/kimageformats.git "$d/kif"
  cmake -S "$d/kif" -B "$d/kif/build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$QT_PREFIX;$d/prefix;$LIBS" \
    -DCMAKE_OSX_ARCHITECTURES="$ARCH" -DKIMAGEFORMATS_HEIF=OFF -DBUILD_TESTING=OFF ${CROSS_CMAKE:+$CROSS_CMAKE} >/dev/null
  cmake --build "$d/kif/build" --target kimg_avif -j "$JOBS" >/dev/null
  cp "$(find "$d/kif/build" -name kimg_avif.dylib | head -1)" "$KIF_PLUGIN"
}

tests_unbundled() {
  local app=$1
  step "Headless decode test"
  # one retry, as on GitHub: the PSNR check of the 96k_24 recording is close to its limit
  QT_PREFIX=$QT_PREFIX QSSTV_BIN=$app "$(brew --prefix)/bin/bash" "$ROOT/tests/filedecode/run.sh" ||
    QT_PREFIX=$QT_PREFIX QSSTV_BIN=$app "$(brew --prefix)/bin/bash" "$ROOT/tests/filedecode/run.sh"
  step "Headless encode test (#98)"
  # the crash was racy: repeat, and require a complete wav (~12.5 MB) every time
  local i size
  for i in 1 2 3 4 5; do
    rm -f "$T/tx.wav"
    QT_QPA_PLATFORM=offscreen "$app" --encode "$ROOT/tests/jb60_loopback/images/card.png" --mode JB60 --wav-out "$T/tx.wav" 2>"$T/enc.err" ||
      { echo "attempt $i failed"; tail -5 "$T/enc.err"; return 1; }
    size=$(stat -f %z "$T/tx.wav")
    echo "attempt $i: $size bytes"
    [ "$size" -gt 6000000 ]
  done
}

tests_bundled() {
  local app=$1
  step "AVIF over DRM (#108)"
  # the bundled libavif must both write (TX) and read (RX) AVIF; a missing encoder falls back to JPEG2000, so check the extension
  QT_QPA_PLATFORM=offscreen "$app" --encode "$ROOT/tests/drm/card160.png" --drm --drm-mode B --drm-qam 16 --drm-size 6000 --drm-encoding avif --wav-out "$T/avif.wav"
  QT_QPA_PLATFORM=offscreen "$app" --batch --drm -o "$T/avifout" "$T/avif.wav" | tee "$T/avif.txt"
  ls "$T/avifout" | grep '_drm\.avif$'
  grep -q "DRM, 160x124" "$T/avif.txt"
  step "HEIC and photo orientation"
  PYTHON=$WORK/venv/bin/python3 bash "$ROOT/tests/imageorient/run.sh" "$app" "$T/orient" all
}

build() {
  local test=$TEST
  [ -x "$QT_PREFIX/bin/macdeployqt" ] || { echo "run '$0 setup' first" >&2; exit 2; }
  CROSS_CMAKE=""
  if [ $CROSS = 1 ]; then
    step "Libraries for $ARCH"
    JOBS=$JOBS bash "$ROOT/tools/build-macos-x86-deps.sh" "$DEPS"
    # only these libraries: Homebrew's are of the other architecture
    export PKG_CONFIG_LIBDIR=$DEPS/lib/pkgconfig PKG_CONFIG_PATH=""
    CROSS_CMAKE=-DCMAKE_IGNORE_PREFIX_PATH=$(brew --prefix)
    if [ $test = 1 ] && ! arch -x86_64 /usr/bin/true 2>/dev/null; then
      echo "this Mac cannot run Intel programs: the app is built without the tests; try it on an Intel Mac"
      test=0
    fi
  fi
  avif_plugin
  local b=$WORK/build-$ARCH out=$WORK/out
  T=$(mktemp -d)
  trap 'rm -rf "$T"' EXIT

  step "Configure and build ($ARCH)"
  cmake -S "$ROOT/src" -B "$b" -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$QT_PREFIX" -DCMAKE_OSX_ARCHITECTURES="$ARCH" \
    ${CROSS_CMAKE:+$CROSS_CMAKE} >"$T/configure.log" 2>&1 ||
    { cat "$T/configure.log"; exit 1; }
  cmake --build "$b" -j "$JOBS"
  local bin=$b/qsstv-experimental.app/Contents/MacOS/qsstv-experimental
  lipo -archs "$bin" | grep -x "$ARCH"
  otool -l "$bin" | grep -A4 LC_BUILD_VERSION | grep minos
  [ $test = 1 ] && tests_unbundled "$bin"

  step "Bundle Qt and sign"
  local stage=$out/stage
  local app=$stage/QSSTV-Experimental.app
  rm -rf "$out/stage"
  mkdir -p "$stage"
  cp -R "$b/qsstv-experimental.app" "$app"
  iconutil -c icns "$ROOT/packaging/macos/qsstv-experimental.iconset" -o "$app/Contents/Resources/qsstv-experimental.icns"
  mkdir -p "$app/Contents/PlugIns/imageformats" "$app/Contents/PlugIns/platforms"
  cp "$KIF_PLUGIN" "$app/Contents/PlugIns/imageformats/kimg_avif.dylib"
  # the headless modes (--encode, --batch, --help) force Qt's offscreen platform, which macdeployqt leaves out
  cp "$QT_PREFIX/plugins/platforms/libqoffscreen.dylib" "$app/Contents/PlugIns/platforms/"
  # -executable: also pull in and re-point these plugins' own libraries (libavif, aom, Qt frameworks, ...)
  "$QT_PREFIX/bin/macdeployqt" "$app" \
    -executable="$app/Contents/PlugIns/platforms/libqoffscreen.dylib" \
    -executable="$app/Contents/PlugIns/imageformats/kimg_avif.dylib"
  # Qt from qt.io carries both architectures: keep this one
  find "$app" -type f | while IFS= read -r f; do
    case $(lipo -info "$f" 2>/dev/null) in
      *"Architectures in the fat file"*) lipo "$f" -thin "$ARCH" -output "$T/thin"; cat "$T/thin" >"$f" ;;
    esac
  done
  codesign --force --deep --sign - "$app"
  codesign --verify --deep --strict "$app"
  # nothing may still point outside the bundle
  find "$app" -type f | while IFS= read -r f; do
    otool -L "$f" 2>/dev/null | tail -n +2 | grep -E "^[[:space:]]+($(brew --prefix)|/usr/local|$WORK)/" | sed "s|^|$f:|" || true
  done >"$T/outside.txt"
  [ ! -s "$T/outside.txt" ] || { echo "libraries outside the bundle:"; cat "$T/outside.txt"; exit 1; }
  # and every program file in it must be for this architecture alone
  find "$app" -type f | while IFS= read -r f; do
    a=$(lipo -archs "$f" 2>/dev/null) || continue
    [ "$a" = "$ARCH" ] || echo "$f: $a"
  done >"$T/arch.txt"
  [ ! -s "$T/arch.txt" ] || { echo "files of another architecture in the bundle:"; cat "$T/arch.txt"; exit 1; }
  [ $test = 1 ] && tests_bundled "$app/Contents/MacOS/qsstv-experimental"

  step "Package"
  # the app next to an /Applications shortcut, so users can drag it across in the mounted disk image
  ln -s /Applications "$stage/Applications"
  local dmg=$out/QSSTV-Experimental-macos-$ARCH.dmg
  hdiutil create -quiet -volname QSSTV-Experimental -srcfolder "$stage" -ov -format UDZO "$dmg"
  shasum -a 256 "$dmg"
}

case $CMD in
  setup) setup ;;
  build) build ;;
  *) sed -n 2,16p "$0"; exit 2 ;;
esac
