#!/bin/bash
# Build the native .deb or .rpm in a container of the target distribution, against that
# distribution's own Qt, Hamlib, libavif and libheif (the AppImage is the self-contained one).
#   packaging/linux/make-packages.sh debian:13          # -> qsstv-experimental_<ver>_amd64.deb
#   packaging/linux/make-packages.sh fedora:43          # -> qsstv-experimental-<ver>-1.x86_64.rpm
#   ARCH=aarch64 packaging/linux/make-packages.sh ...   # under QEMU user emulation (slow)
#   OUT_DIR=/some/dir ...                                 # default: ./packages-out in the repo (git-ignored)
# Needs podman. Which releases to build on and test is decided by probe.sh.
set -euo pipefail
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
IMG=${1:?usage: make-packages.sh <image, e.g. debian:13 | ubuntu:26.04 | fedora:43>}
OUT_DIR=${OUT_DIR:-$HERE/packages-out}
ARCH=${ARCH:-x86_64}
case "$ARCH" in
  x86_64|amd64)  PLATFORM=linux/amd64 ;;
  aarch64|arm64) PLATFORM=linux/arm64 ;;
  *) echo "unsupported ARCH=$ARCH" >&2; exit 1 ;;
esac
case "$IMG" in fedora:*) REF="registry.fedoraproject.org/$IMG" ;; *) REF="docker.io/library/$IMG" ;; esac
# the program needs the Hamlib 5.0 API: a sibling checkout, as packaging/appimage/build.sh uses
HAMLIB_SRC=${HAMLIB_SRC:-$(dirname "$HERE")/hamlib-upstream-sstv}
[ -d "$HAMLIB_SRC" ] || { echo "Hamlib checkout not found: $HAMLIB_SRC (set HAMLIB_SRC)" >&2; exit 1; }
mkdir -p "$OUT_DIR"
podman run --rm --platform "$PLATFORM" --security-opt label=disable -e JOBS="${JOBS:-}" \
  -v "$HERE":/src:ro -v "$HAMLIB_SRC":/hamlib-src:ro -v "$OUT_DIR":/out \
  "$REF" bash /src/packaging/linux/inside-make.sh
ls -l "$OUT_DIR"
