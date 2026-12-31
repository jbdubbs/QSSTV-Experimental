#!/bin/bash
# The macOS build on this computer, in place of the GitHub workflow: sends this working tree to a macOS VM (reims-ctl), builds and tests it
# there with tools/macos-build.sh and brings the .dmg back. The VM is started without a window if it is off, and then shut down again.
#
#   tools/macos-release.sh [-o OUT_DIR] [--arch arm64|x86_64|all] [--no-test] [--setup] [--keep]
#
#   -o OUT_DIR   where the .dmg goes; default ~/projects/qsstv-release-<version>/macos
#   --arch       default arm64; all builds both. The Intel app is not tested in the VM, which cannot run it
#   --no-test    leave out the headless tests
#   --setup      first install what is needed in the VM (once per VM)
#   --keep       leave a VM this script started running
#
# MACVM (default macos-15), MACVM_PORT (2222), MACVM_USER ($USER) and MACVM_KEY (~/.ssh/qsstv_macos15_ed25519) name the VM and how to reach it.
# The VM needs Remote Login on, the key in ~/.ssh/authorized_keys, the Command Line Tools and Homebrew (BUILDING.md, "macOS build in a VM").
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"

OUT=""; NOTEST=""; SETUP=0; KEEP=0; ARCHS=arm64
while [ $# -gt 0 ]; do
  case "$1" in
    -o) OUT=$2; shift 2 ;;
    --arch) ARCHS=${2:-}; shift 2 ;;
    --no-test) NOTEST=--no-test; shift ;;
    --setup) SETUP=1; shift ;;
    --keep) KEEP=1; shift ;;
    *) sed -n 2,13p "$0"; exit 2 ;;
  esac
done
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
# tracked and new files, not ignored ones; the file times are kept, so the VM rebuilds only what changed
git ls-files -z -co --exclude-standard | tar --null -T - --ignore-failed-read -czf - |
  "${SSH[@]}" 'rm -rf ~/qsstv-build/source && mkdir -p ~/qsstv-build/source && tar -xzf - -C ~/qsstv-build/source'

[ $SETUP = 0 ] || "${SSH[@]}" 'bash ~/qsstv-build/source/tools/macos-build.sh setup'
mkdir -p "$OUT"
for ARCH in $ARCHS; do
  "${SSH[@]}" "bash ~/qsstv-build/source/tools/macos-build.sh build --arch $ARCH $NOTEST"
  NAME=QSSTV-Experimental-$VERSION-macos-$ARCH.dmg
  "${SSH[@]}" "cat ~/qsstv-build/out/QSSTV-Experimental-macos-$ARCH.dmg" >"$OUT/$NAME"
  (cd "$OUT" && sha256sum "$NAME")
  echo "== $OUT/$NAME"
done
