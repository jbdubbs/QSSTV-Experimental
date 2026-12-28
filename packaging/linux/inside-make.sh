#!/bin/bash
# Runs inside the builder container (see make-packages.sh): installs the build dependencies
# from the distribution's own repositories, builds the program against them and runs cpack.
# The repository is mounted read-only at /src; the package lands in /out.
set -euo pipefail
. /etc/os-release
B=/tmp/build
LOG=/tmp/deps.log

if command -v apt-get >/dev/null; then
  FAMILY=deb
  export DEBIAN_FRONTEND=noninteractive
  apt-get update -qq
  apt-get install -y -qq --no-install-recommends cmake pkg-config g++ make dpkg-dev file \
    qt6-base-dev qt6-base-dev-tools qt6-multimedia-dev qt6-serialport-dev qt6-svg-dev \
    libfftw3-dev libopenjp2-7-dev libavif-dev libusb-1.0-0-dev libgl-dev libvorbis-dev \
    autoconf automake libtool gettext texinfo libltdl-dev rsync >$LOG 2>&1 || { tail -20 $LOG; exit 1; }
  # Plugins Qt loads at run time are not in the link line, so name them. Qt's own packages
  # pull the platform and multimedia plugins; WebP/AVIF/HEIC readers and Wayland are optional.
  EXTRA=(-DQSSTV_DEB_DEPENDS="${QSSTV_DEB_DEPENDS:-}"
         -DQSSTV_DEB_RECOMMENDS="${QSSTV_DEB_RECOMMENDS:-qt6-image-formats-plugins, kimageformat6-plugins, libheif-plugin-libde265, qt6-wayland, xdg-utils}")
  GEN=DEB
else
  FAMILY=rpm
  dnf install -y -q cmake gcc-c++ make pkgconf-pkg-config rpm-build file \
    qt6-qtbase-devel qt6-qtmultimedia-devel qt6-qtserialport-devel qt6-qtsvg-devel \
    fftw-devel openjpeg-devel libavif-devel libusb1-devel libvorbis-devel mesa-libGL-devel \
    autoconf automake libtool gettext-devel texinfo libtool-ltdl-devel rsync >$LOG 2>&1 || { tail -20 $LOG; exit 1; }
  EXTRA=(-DQSSTV_RPM_REQUIRES="${QSSTV_RPM_REQUIRES:-}"
         -DQSSTV_RPM_RECOMMENDS="${QSSTV_RPM_RECOMMENDS:-qt6-qtimageformats kf6-kimageformats qt6-qtwayland xdg-utils}")
  GEN=RPM
fi
echo "building on $PRETTY_NAME ($FAMILY), $(uname -m)"

# Hamlib: the program uses the Hamlib 5.0 API (hamlib/port.h, rig_data_pointer), newer than any
# distribution's 4.x, so Hamlib is built from the checkout mounted at /hamlib-src and its shared
# library goes into the package (QSSTV_NATIVE_PACKAGE). Generated files of a host build are
# ignored, as packaging/appimage/inside.sh does.
H=/tmp/hamlib; mkdir -p $H
rsync -a --filter=':- .gitignore' --exclude=.git --exclude='build*' --exclude=install /hamlib-src/ $H/
( cd $H && ./bootstrap && ./configure --prefix=/tmp/hamlib-install --disable-static --enable-shared \
    && make -j"${JOBS:-$(nproc)}" && make install ) >/tmp/hamlib.log 2>&1 || { tail -40 /tmp/hamlib.log; exit 1; }
strip --strip-unneeded /tmp/hamlib-install/lib/libhamlib.so.*.*.*
EXTRA+=(-DHAMLIB_ROOT=/tmp/hamlib-install -DQSSTV_NATIVE_PACKAGE=ON)

cmake -S /src/src -B $B -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr "${EXTRA[@]}"
cmake --build $B -j"${JOBS:-$(nproc)}"
( cd $B && cpack -G $GEN )

mkdir -p /out
for f in $B/qsstv-experimental*.$( [ $FAMILY = deb ] && echo deb || echo rpm ); do
  cp "$f" /out/
  ( cd /out && sha256sum "$(basename "$f")" > "$(basename "$f").sha256" )
  echo "built: $(basename "$f")"
done
