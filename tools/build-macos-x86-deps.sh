#!/bin/bash
# The libraries of the Intel (x86_64) macOS app, compiled from source on an Apple Silicon Mac, which needs no Rosetta to do it. Homebrew
# there has ARM libraries only. tools/macos-build.sh runs this for "build --arch x86_64"; what is built already is left alone.
#
#   tools/build-macos-x86-deps.sh PREFIX
#
# Needs the Command Line Tools and Homebrew's cmake, meson, ninja, nasm and pkg-config. Versions and checksums are those of Homebrew's
# formulae, which the ARM build uses. Keep it bash 3.2: that is what macOS has.
set -euo pipefail
PREFIX=${1:?usage: $0 PREFIX}
JOBS=${JOBS:-8}
SRC=$PREFIX/src
export MACOSX_DEPLOYMENT_TARGET=15.0          # as the app
export PKG_CONFIG_LIBDIR=$PREFIX/lib/pkgconfig   # these libraries only, never Homebrew's ARM ones
export PKG_CONFIG_PATH=""
HOST=x86_64-apple-darwin
mkdir -p "$SRC" "$PREFIX/lib/pkgconfig"

fetch() {   # url sha256: downloads to $SRC, checks, and extracts into a new $SRC/<name>
  local file=$SRC/${1##*/}
  [ -f "$file" ] || curl -fsSL -o "$file" "$1"
  echo "$2  $file" | shasum -a 256 -c - >/dev/null || { echo "checksum mismatch: $file" >&2; rm -f "$file"; exit 1; }
}
unpack() {  # archive-name directory-name
  rm -rf "$SRC/$2"
  mkdir -p "$SRC/$2"
  tar -xf "$SRC/$1" -C "$SRC/$2" --strip-components 1
}
built() { [ -f "$PREFIX/.built-$1" ]; }
mark() { touch "$PREFIX/.built-$1"; }
say() { echo "== x86_64 $*"; }
quiet() { "$@" >"$SRC/last.log" 2>&1 || { tail -40 "$SRC/last.log" >&2; echo "failed: $*" >&2; exit 1; }; }

autotools() {  # source-directory build-directory configure-arguments...
  local src=$1 b=$2; shift 2
  rm -rf "$b"
  mkdir -p "$b"
  (cd "$b" &&
    quiet "$src/configure" --build=aarch64-apple-darwin --host=$HOST --prefix="$PREFIX" --enable-shared --disable-static \
      CC="clang -arch x86_64" CXX="clang++ -arch x86_64" "$@" &&
    quiet make -j "$JOBS" && quiet make install)
}
cmk() {        # source-directory build-directory cmake-arguments...
  local src=$1 b=$2; shift 2
  rm -rf "$b"
  quiet cmake -S "$src" -B "$b" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PREFIX" -DCMAKE_INSTALL_NAME_DIR="$PREFIX/lib" \
    -DCMAKE_PREFIX_PATH="$PREFIX" -DCMAKE_IGNORE_PREFIX_PATH=/opt/homebrew -DBUILD_SHARED_LIBS=ON "$@"
  quiet cmake --build "$b" -j "$JOBS"
  quiet cmake --install "$b"
}

V=1.0.30
if ! built libusb-$V; then
  say libusb $V
  fetch https://github.com/libusb/libusb/releases/download/v$V/libusb-$V.tar.bz2 fea36f34f9156400209595e300840767ab1a385ede1dc7ee893015aea9c6dbaf
  unpack libusb-$V.tar.bz2 libusb
  autotools "$SRC/libusb" "$SRC/libusb-build"
  mark libusb-$V
fi
V=4.7.2
if ! built hamlib-$V; then
  say Hamlib $V
  fetch https://github.com/Hamlib/Hamlib/releases/download/$V/hamlib-$V.tar.gz ae1fcf2dbc80ea0786ea8f047b09399c3f7737d1930442f61a031708ed33e88f
  unpack hamlib-$V.tar.gz hamlib
  autotools "$SRC/hamlib" "$SRC/hamlib-build" --without-cxx-binding --without-readline --without-xml-support --without-indi
  mark hamlib-$V
fi
V=1.3.6
if ! built libogg-$V; then
  say libogg $V
  fetch https://ftp.osuosl.org/pub/xiph/releases/ogg/libogg-$V.tar.gz 83e6704730683d004d20e21b8f7f55dcb3383cdf84c0daedf30bde175f774638
  unpack libogg-$V.tar.gz libogg
  autotools "$SRC/libogg" "$SRC/libogg-build"
  mark libogg-$V
fi
V=1.3.7
if ! built libvorbis-$V; then
  say libvorbis $V
  fetch https://ftp.osuosl.org/pub/xiph/releases/vorbis/libvorbis-$V.tar.xz b33cc4934322bcbf6efcbacf49e3ca01aadbea4114ec9589d1b1e9d20f72954b
  unpack libvorbis-$V.tar.xz libvorbis
  # its configure adds -force_cpusubtype_ALL on macOS, a PowerPC option that today's linker refuses
  sed -i '' 's/-force_cpusubtype_ALL//g' "$SRC/libvorbis/configure"
  autotools "$SRC/libvorbis" "$SRC/libvorbis-build"
  mark libvorbis-$V
fi
V=3.3.11
if ! built fftw-$V; then
  say FFTW $V
  fetch https://fftw.org/fftw-$V.tar.gz 5630c24cdeb33b131612f7eb4b1a9934234754f9f388ff8617458d0be6f239a1
  unpack fftw-$V.tar.gz fftw
  autotools "$SRC/fftw" "$SRC/fftw-build" --disable-fortran --disable-doc --enable-sse2 --enable-avx --enable-avx2
  autotools "$SRC/fftw" "$SRC/fftw-build-float" --disable-fortran --disable-doc --enable-float --enable-sse2 --enable-avx --enable-avx2
  mark fftw-$V
fi
V=2.5.4
if ! built openjpeg-$V; then
  say OpenJPEG $V
  fetch https://github.com/uclouvain/openjpeg/archive/refs/tags/v$V.tar.gz a695fbe19c0165f295a8531b1e4e855cd94d0875d2f88ec4b61080677e27188a
  unpack v$V.tar.gz openjpeg
  cmk "$SRC/openjpeg" "$SRC/openjpeg-build" -DCMAKE_OSX_ARCHITECTURES=x86_64 -DBUILD_CODEC=OFF -DBUILD_STATIC_LIBS=OFF
  mark openjpeg-$V
fi
V=3.15.3
if ! built aom-$V; then
  say AOM $V
  rm -rf "$SRC/aom"
  quiet git clone --depth 1 --branch v$V https://aomedia.googlesource.com/aom.git "$SRC/aom"
  [ "$(git -C "$SRC/aom" rev-parse HEAD)" = b141d9c45db236335351c8a4b2a14b3ade27c937 ] || { echo "AOM: not the expected commit" >&2; exit 1; }
  cmk "$SRC/aom" "$SRC/aom-build" -DCMAKE_TOOLCHAIN_FILE="$SRC/aom/cmake/toolchains/x86_64-macos.cmake" \
    -DENABLE_TESTS=0 -DENABLE_EXAMPLES=0 -DENABLE_TOOLS=0 -DENABLE_DOCS=0
  mark aom-$V
fi
V=1.6.0
if ! built dav1d-$V; then
  say dav1d $V
  fetch https://code.videolan.org/videolan/dav1d/-/archive/$V/dav1d-$V.tar.bz2 5df52713ac44bb3465aa423ff6000974a783ff09d6b0bff4099488ea30bdc061
  unpack dav1d-$V.tar.bz2 dav1d
  cat >"$SRC/x86_64.meson" <<'EOF'
[binaries]
c = ['clang', '-arch', 'x86_64']
ar = 'ar'
strip = 'strip'
nasm = 'nasm'
[host_machine]
system = 'darwin'
cpu_family = 'x86_64'
cpu = 'x86_64'
endian = 'little'
EOF
  rm -rf "$SRC/dav1d-build"
  quiet meson setup "$SRC/dav1d-build" "$SRC/dav1d" --cross-file "$SRC/x86_64.meson" --prefix="$PREFIX" --libdir=lib --buildtype=release \
    -Denable_tools=false -Denable_tests=false
  quiet ninja -C "$SRC/dav1d-build" -j "$JOBS" install
  mark dav1d-$V
fi
V=1.4.2
if ! built libavif-$V; then
  say libavif $V
  fetch https://github.com/AOMediaCodec/libavif/archive/refs/tags/v$V.tar.gz 2b645287340ba5a631d268b551dc2d72bd73ac33335962dd36dcdb6d8366921d
  unpack v$V.tar.gz libavif
  cmk "$SRC/libavif" "$SRC/libavif-build" -DCMAKE_OSX_ARCHITECTURES=x86_64 -DAVIF_CODEC_AOM=SYSTEM -DAVIF_CODEC_DAV1D=SYSTEM \
    -DAVIF_LIBYUV=OFF -DAVIF_BUILD_APPS=OFF -DAVIF_BUILD_TESTS=OFF
  mark libavif-$V
fi
