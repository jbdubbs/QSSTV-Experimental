#!/bin/bash
# The macOS build on this computer, in place of the GitHub workflow: sends this working tree to a macOS VM (reims-ctl), builds and tests it
# there with tools/macos-build.sh and brings the .dmg back. The VM is started without a window if it is off, and then shut down again.
#
#   tools/macos-release.sh [-o OUT_DIR] [--arch arm64|x86_64|all] [--no-test] [--setup] [--keep] [--upload TAG [--replace]]
#
#   -o OUT_DIR   where the .dmg goes; default ~/projects/qsstv-release-<version>/macos
#   --arch       default arm64, with --upload all (both). The Intel app is not tested in the VM, which cannot run it
#   --no-test    leave out the headless tests
#   --setup      first install what is needed in the VM (once per VM)
#   --keep       leave a VM this script started running
#   --upload TAG a release build: attach the .dmg files to the GitHub release TAG, once all of them are built and tested.
#                The release (a draft will do) and the tag must be on GitHub, the tag must be the commit checked out, with
#                no tracked file changed. Only tracked files are sent, and the VM builds from scratch
#   --replace    with --upload: replace files of the same name that the release already has
#
# MACVM (default macos-15), MACVM_PORT (2222), MACVM_USER ($USER) and MACVM_KEY (~/.ssh/qsstv_macos15_ed25519) name the VM and how to reach it.
# The VM needs Remote Login on, the key in ~/.ssh/authorized_keys, the Command Line Tools and Homebrew (BUILDING.md, "macOS build in a VM").
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"

OUT=""; NOTEST=""; SETUP=0; KEEP=0; ARCHS=""; TAG=""; REPLACE=0
while [ $# -gt 0 ]; do
  case "$1" in
    -o) OUT=$2; shift 2 ;;
    --arch) ARCHS=${2:-}; shift 2 ;;
    --no-test) NOTEST=--no-test; shift ;;
    --setup) SETUP=1; shift ;;
    --keep) KEEP=1; shift ;;
    --upload) TAG=${2:-}; [ -n "$TAG" ] || { echo "--upload needs the tag of a release" >&2; exit 2; }; shift 2 ;;
    --replace) REPLACE=1; shift ;;
    *) sed -n 2,17p "$0"; exit 2 ;;
  esac
done
[ -n "$ARCHS" ] || { if [ -n "$TAG" ]; then ARCHS=all; else ARCHS=arm64; fi; }
case $ARCHS in
  arm64|x86_64) ;;
  all) ARCHS="arm64 x86_64" ;;
  *) echo "--arch is arm64, x86_64 or all" >&2; exit 2 ;;
esac
VERSION=$(sed -n 's/^set(CPACK_PACKAGE_VERSION "\(.*\)")/\1/p' src/CMakeLists.txt)
OUT=${OUT:-$HOME/projects/qsstv-release-$VERSION/macos}
VM=${MACVM:-macos-15}
PORT=${MACVM_PORT:-2222}
KEY=${MACVM_KEY:-$HOME/.ssh/qsstv_macos15_ed25519}
REIMS=$(command -v reims-ctl || echo "$HOME/.cargo/bin/reims-ctl")
SSH=(ssh -p "$PORT" -i "$KEY" -o "UserKnownHostsFile=$HOME/.ssh/qsstv_macos15_known_hosts" -o StrictHostKeyChecking=accept-new
     -o BatchMode=yes -o ConnectTimeout=10 -o ServerAliveInterval=30 -o ServerAliveCountMax=20 "${MACVM_USER:-$USER}@127.0.0.1")

# everything that could stop an upload is checked before the long build
if [ -n "$TAG" ]; then
  die() { echo "not uploading: $*" >&2; exit 1; }
  [ -z "$NOTEST" ] || die "a release build is tested; leave out --no-test"
  [ -z "$(git status --porcelain --untracked-files=no)" ] || die "tracked files have changes that are not committed"
  git fetch -q origin "refs/tags/$TAG" || die "there is no tag $TAG on GitHub"
  [ "$(git rev-parse 'FETCH_HEAD^{commit}')" = "$(git rev-parse HEAD)" ] || die "the commit checked out is not the one tagged $TAG"
  ASSETS=$(gh release view "$TAG" --json assets -q '.assets[].name') || die "no GitHub release $TAG (or gh cannot reach it)"
  for ARCH in $ARCHS; do
    NAME=QSSTV-Experimental-$TAG-macos-$ARCH.dmg
    [ $REPLACE = 1 ] || ! grep -qxF "$NAME" <<<"$ASSETS" || die "the release already has $NAME (--replace to replace it)"
  done
  [ "$VERSION" = "$TAG" ] || echo "note: the program calls itself $VERSION, the release is $TAG"
fi

STARTED=0
stop_vm() { [ $STARTED = 1 ] && [ $KEEP = 0 ] && "$REIMS" stop "$VM" || true; }
trap stop_vm EXIT
# not a pipe into grep -q: with pipefail its early exit would make a running VM look stopped
VMS=$("$REIMS" list)
if ! grep -qE "^$VM +running" <<<"$VMS"; then
  echo "== starting $VM"
  "$REIMS" start "$VM" --headless
  STARTED=1
fi
echo "== waiting for $VM"
for i in $(seq 60); do
  "${SSH[@]}" true 2>/dev/null && break
  [ "$i" -lt 60 ] || { echo "no SSH answer from $VM on port $PORT" >&2; exit 1; }
  sleep 10
done

echo "== sending the source"
# tracked and new files, not ignored ones (a release build: tracked ones only); the file times are kept, so the VM rebuilds only what changed
if [ -n "$TAG" ]; then WHICH=(-c); else WHICH=(-co --exclude-standard); fi
git ls-files -z "${WHICH[@]}" | tar --null -T - --ignore-failed-read -czf - |
  "${SSH[@]}" 'rm -rf ~/qsstv-build/source && mkdir -p ~/qsstv-build/source && tar -xzf - -C ~/qsstv-build/source'

[ $SETUP = 0 ] || "${SSH[@]}" 'bash ~/qsstv-build/source/tools/macos-build.sh setup'
mkdir -p "$OUT"
BUILT=()
for ARCH in $ARCHS; do
  # a release is built from scratch (the libraries and the AVIF plugin, which have their versions in their names, are kept)
  [ -z "$TAG" ] || "${SSH[@]}" "rm -rf ~/qsstv-build/build-$ARCH"
  "${SSH[@]}" "bash ~/qsstv-build/source/tools/macos-build.sh build --arch $ARCH $NOTEST"
  NAME=QSSTV-Experimental-${TAG:-$VERSION}-macos-$ARCH.dmg
  "${SSH[@]}" "cat ~/qsstv-build/out/QSSTV-Experimental-macos-$ARCH.dmg" >"$OUT/$NAME"
  (cd "$OUT" && sha256sum "$NAME")
  echo "== $OUT/$NAME"
  BUILT+=("$OUT/$NAME")
done

if [ -n "$TAG" ]; then
  echo "== uploading to release $TAG"
  if [ $REPLACE = 1 ]; then gh release upload "$TAG" "${BUILT[@]}" --clobber; else gh release upload "$TAG" "${BUILT[@]}"; fi
  case " $ARCHS " in *" x86_64 "*) echo "note: the Intel app was uploaded without tests; try it on an Intel Mac or VM" ;; esac
fi
