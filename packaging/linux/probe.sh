#!/bin/bash
# Which distro releases can carry a native .deb/.rpm? For each image: install the build
# dependencies from the distro's own repositories, report the versions that matter, and run
# the CMake configure step (nothing is compiled). A release whose Qt is older than the
# build's minimum (Qt 6.5) or that lacks a library fails here.
#
#   packaging/linux/probe.sh                    # the default list below
#   packaging/linux/probe.sh debian:13 fedora:44
#
# Needs podman. Each image is pulled once and a throw-away container is used per image.
set -uo pipefail
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
IMAGES=("$@")
[ ${#IMAGES[@]} -gt 0 ] || IMAGES=(ubuntu:24.04 ubuntu:25.10 ubuntu:26.04 debian:12 debian:13
                                   fedora:40 fedora:41 fedora:42 fedora:43 fedora:44)

# Runs inside the container (the repo is mounted read-only at /src).
inner() {
cat <<'EOF'
set -u
. /etc/os-release
echo "== $PRETTY_NAME  glibc $(ldd --version | head -1 | grep -o '[0-9]*\.[0-9]*$')"
if command -v apt-get >/dev/null; then
  export DEBIAN_FRONTEND=noninteractive
  apt-get update -qq >/dev/null 2>&1
  apt-get install -y -qq --no-install-recommends cmake pkg-config g++ make \
    qt6-base-dev qt6-base-dev-tools qt6-multimedia-dev qt6-serialport-dev qt6-svg-dev \
    libfftw3-dev libopenjp2-7-dev libhamlib-dev libavif-dev libusb-1.0-0-dev libgl-dev \
    libvorbis-dev >/tmp/install.log 2>&1 || { echo "  deps: FAILED"; tail -5 /tmp/install.log; exit 2; }
  q() { dpkg-query -W -f='${Version}' "$1" 2>/dev/null || echo "-"; }
  echo "  Qt $(q qt6-base-dev)  hamlib $(q libhamlib-dev)  libavif $(q libavif-dev)  libheif $(q libheif1)$(q libheif1t64)"
else
  dnf install -y -q cmake gcc-c++ make pkgconf-pkg-config \
    qt6-qtbase-devel qt6-qtmultimedia-devel qt6-qtserialport-devel qt6-qtsvg-devel \
    fftw-devel openjpeg-devel hamlib-devel libavif-devel libusb1-devel libvorbis-devel \
    mesa-libGL-devel >/tmp/install.log 2>&1 || { echo "  deps: FAILED"; tail -5 /tmp/install.log; exit 2; }
  q() { rpm -q --qf '%{VERSION}-%{RELEASE}' "$1" 2>/dev/null || echo "-"; }
  echo "  Qt $(q qt6-qtbase-devel)  hamlib $(q hamlib-devel)  libavif $(q libavif-devel)  libheif $(q libheif)"
fi
if cmake -S /src/src -B /tmp/b -DCMAKE_BUILD_TYPE=Release >/tmp/cmake.log 2>&1; then
  echo "  configure: OK"
else
  echo "  configure: FAILED"; grep -E "CMake Error|Could not find|requested version" /tmp/cmake.log | head -4
  exit 1
fi
EOF
}

for img in "${IMAGES[@]}"; do
  case "$img" in fedora:*) ref="registry.fedoraproject.org/$img" ;; *) ref="docker.io/library/$img" ;; esac
  if ! podman pull -q "$ref" >/dev/null 2>&1; then echo "== $img: image not available"; continue; fi
  podman run --rm --security-opt label=disable -v "$HERE":/src:ro "$ref" bash -c "$(inner)" 2>&1
done
