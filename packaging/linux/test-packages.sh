#!/bin/bash
# Install a .deb or .rpm into clean containers of the given distribution releases, the way a
# user would (apt/dnf resolves the dependencies from the distribution's own repositories), and
# check that the program works there. Nothing but the stock image is in the container: no
# build tools, no Qt.
#
#   packaging/linux/test-packages.sh packages-out/qsstv-experimental_10.3_amd64.deb debian:13 ubuntu:26.04
#   packaging/linux/test-packages.sh packages-out/qsstv-experimental-10.3.1-1.x86_64.rpm fedora:43 fedora:44
#   ARCH=aarch64 ...        # under QEMU user emulation
#
# Exit status is 0 only when every release passes. Needs podman.
set -uo pipefail
PKG=${1:?usage: test-packages.sh <package.deb|package.rpm> <image>...}
shift
[ $# -gt 0 ] || { echo "no image given (e.g. debian:13 ubuntu:26.04 fedora:44)" >&2; exit 2; }
[ -f "$PKG" ] || { echo "no such file: $PKG" >&2; exit 2; }
PKG=$(readlink -f "$PKG")
ARCH=${ARCH:-x86_64}
case "$ARCH" in
  x86_64|amd64)  PLATFORM=linux/amd64 ;;
  aarch64|arm64) PLATFORM=linux/arm64 ;;
  *) echo "unsupported ARCH=$ARCH" >&2; exit 1 ;;
esac

# Runs inside the container; the package is mounted at /pkg/<file>.
inside() {
cat <<'EOF'
set -u
. /etc/os-release
F=/pkg/$(ls /pkg)
fail=0
ok()  { echo "  ok   $1"; }
bad() { echo "  FAIL $1"; fail=$((fail+1)); }
chk() { local n=$1; shift; if "$@" >/tmp/out 2>&1; then ok "$n"; else bad "$n"; sed 's/^/         /' /tmp/out | tail -8; fi; }
echo "== $PRETTY_NAME ($(uname -m))"

# minimal container images leave out documentation (dpkg path-exclude, dnf nodocs); a real system has it
case "$F" in
  *.deb) export DEBIAN_FRONTEND=noninteractive; rm -f /etc/dpkg/dpkg.cfg.d/excludes; apt-get update -qq >/dev/null 2>&1
         inst() { apt-get install -y -qq "$@"; }; pkgcmd() { inst "$F"; } ;;
  *.rpm) inst() { dnf install -y -q --setopt=tsflags= "$@"; }; pkgcmd() { inst "$F"; } ;;
esac
chk "install (dependencies from the distribution)" pkgcmd

BIN=/usr/bin/qsstv-experimental
chk "binary installed" test -x $BIN
chk "desktop file installed" test -f /usr/share/applications/qsstv-experimental.desktop
chk "metainfo installed" test -f /usr/share/metainfo/io.github.jbdubbs.qsstv-experimental.metainfo.xml
chk "icons installed" test -f /usr/share/icons/hicolor/256x256/apps/qsstv-experimental.png
chk "User's Guide installed" test -f /usr/share/doc/qsstv/userguide/index.html
chk "license installed" test -f /usr/share/doc/qsstv/COPYING
if ldd $BIN | grep -q "not found"; then bad "ldd: missing libraries"; ldd $BIN | grep "not found"; else ok "ldd: every library found"; fi

# headless runs with a throw-away home
export HOME=/tmp/home XDG_CONFIG_HOME=/tmp/home/.config XDG_DATA_HOME=/tmp/home/.local/share QT_QPA_PLATFORM=offscreen
mkdir -p $HOME /tmp/o
chk "--version" $BIN --version
chk "--list-modes" sh -c "$BIN --list-modes | grep -q PD120"
chk "--audio-info" $BIN --audio-info
$BIN --audio-info 2>&1 | grep -E "image formats readable|backend" | sed 's/^/         /'
PIC=/usr/share/icons/hicolor/256x256/apps/qsstv-experimental.png
chk "--encode PD120" $BIN --encode $PIC --mode PD120 --wav-out /tmp/o/pd.wav
chk "--batch decode of that recording" sh -c "$BIN --batch -o /tmp/o /tmp/o/pd.wav && ls /tmp/o/pd_1_PD120.png"
chk "--encode DRM (OpenJPEG/AVIF)" $BIN --encode $PIC --drm --wav-out /tmp/o/drm.wav
# The headless DRM file decode is intermittent on some releases (seen: Ubuntu 25.10 and Fedora 42, "no image
# decoded" on identical input, 1 run in 6-12; none on Debian 13, Ubuntu 26.04, Fedora 44 in 12 runs each).
# Try up to 3 times and say how many it took, so the retry does not hide it.
drm_ok() { for n in 1 2 3; do mkdir -p /tmp/o/drm$n; $BIN --batch --drm -o /tmp/o/drm$n /tmp/o/drm.wav >/dev/null 2>&1 && ls /tmp/o/drm$n/drm_1_drm.* >/dev/null 2>&1 && { echo "decoded on try $n"; return 0; }; done; return 1; }
chk "--batch decode of the DRM recording (up to 3 tries)" drm_ok
grep -q "try [23]" /tmp/out && echo "         NOTE: $(cat /tmp/out) (intermittent DRM file decode)"

# tools used only for the checks below are installed after the program's own checks, so they
# cannot hide a missing dependency of the package
case "$F" in
  *.deb) inst binutils xvfb desktop-file-utils appstream lintian >/dev/null 2>&1 ;;
  *.rpm) inst binutils xorg-x11-server-Xvfb desktop-file-utils libappstream-glib rpmlint >/dev/null 2>&1 ;;
esac
# the only run path is the private library directory of this package
rp=$(objdump -p $BIN | awk '/RUNPATH|RPATH/{print $2}')
case "$rp" in /usr/lib*/qsstv-experimental) ok "run path is the private libdir ($rp)" ;; *) bad "unexpected run path: '$rp'" ;; esac
chk "desktop-file-validate" desktop-file-validate /usr/share/applications/qsstv-experimental.desktop
if command -v appstreamcli >/dev/null; then
  chk "appstreamcli validate" appstreamcli validate --no-net /usr/share/metainfo/io.github.jbdubbs.qsstv-experimental.metainfo.xml
fi
unset QT_QPA_PLATFORM
if command -v Xvfb >/dev/null || command -v xvfb-run >/dev/null; then
  Xvfb :99 -screen 0 1280x800x24 >/dev/null 2>&1 &
  sleep 2
  DISPLAY=:99 QT_QPA_PLATFORM=xcb timeout 8 $BIN >/tmp/gui.log 2>&1; rc=$?
  # 124 = still running when the timeout ended = the window came up
  if [ $rc = 124 ]; then ok "GUI starts under X11 (xcb)"; else bad "GUI under X11 exited $rc"; tail -8 /tmp/gui.log | sed 's/^/         /'; fi
  grep -iE "could not load|no Qt platform plugin|plugin.*fail" /tmp/gui.log | sed 's/^/         /'
  kill %1 2>/dev/null
fi
case "$F" in
  *.deb) lintian --tag-display-limit 0 "$F" 2>&1 | sed 's/^/  lintian: /' | head -25 ;;
  *.rpm) rpmlint "$F" 2>&1 | sed 's/^/  rpmlint: /' | head -25 ;;
esac

case "$F" in
  *.deb) chk "remove" apt-get remove -y -qq qsstv-experimental
         left=$(dpkg -L qsstv-experimental 2>/dev/null | while read f; do [ -f "$f" ] && echo "$f"; done) ;;
  *.rpm) files=$(rpm -ql qsstv-experimental)
         chk "remove" dnf remove -y -q qsstv-experimental
         left=$(for f in $files; do [ -f "$f" ] && echo "$f"; done) ;;
esac
[ -z "$left" ] && ok "no files left after removal" || { bad "files left after removal"; echo "$left" | head; }
echo "== $PRETTY_NAME: $([ $fail = 0 ] && echo PASS || echo "FAIL ($fail)")"
exit $fail
EOF
}

rc=0
for img in "$@"; do
  case "$img" in fedora:*) ref="registry.fedoraproject.org/$img" ;; *) ref="docker.io/library/$img" ;; esac
  podman run --rm --platform "$PLATFORM" --security-opt label=disable -v "$PKG":/pkg/"$(basename "$PKG")":ro \
    "$ref" bash -c "$(inside)" || rc=1
done
exit $rc
