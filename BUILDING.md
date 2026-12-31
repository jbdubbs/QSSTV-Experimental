# Building QSSTV-Experimental

Most people want a [pre-built release](https://github.com/jbdubbs/QSSTV-Experimental/releases).
This page is for building from source.

The build uses CMake (`src/CMakeLists.txt`) and **Qt6**. Audio, webcam capture and serial PTT go through Qt
(Qt Multimedia, QSerialPort), so no PulseAudio, ALSA or V4L2 development packages are needed on any OS.

Requirements: Qt 6.5 or newer (Core, Widgets, Network, Xml, SerialPort, Multimedia, Svg), FFTW3 (double and float),
OpenJPEG, Hamlib 4.7 or newer, and CMake 3.16 or newer. Debug builds also need Qwt for the oscilloscope panel.

## Linux

Fedora:

```
sudo dnf install cmake make gcc-c++ pkgconf-pkg-config qt6-qtbase-devel qt6-qtmultimedia-devel \
    qt6-qtserialport-devel qt6-qtsvg-devel fftw-devel openjpeg-devel hamlib-devel libavif-devel
```

Debian 13, or Ubuntu 25.10 or newer (older releases ship a Qt older than 6.5):

```
sudo apt install cmake make pkg-config g++ qt6-base-dev qt6-base-dev-tools qt6-multimedia-dev \
    qt6-serialport-dev qt6-svg-dev libfftw3-dev libopenjp2-7-dev libhamlib-dev libavif-dev
```

Build and install:

```
cmake -S src -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
sudo cmake --install build
```

`libavif` (AVIF pictures) is optional: without it the build simply lacks that format.

### Hamlib from source

Many distributions still ship a Hamlib older than 4.7 (the program uses `hamlib/port.h`). If yours does, leave the Hamlib package
out, build Hamlib yourself and point CMake at the install prefix:

```
cmake -S src -B build -DCMAKE_BUILD_TYPE=Release -DHAMLIB_ROOT=/path/to/hamlib/install
```

### Debug build

```
sudo dnf install qwt-qt6-devel        # Debian/Ubuntu: libqwt-qt6-dev
cmake -S src -B build-debug -DCMAKE_BUILD_TYPE=Debug
```

QtCreator can open `src/CMakeLists.txt` directly. If you have trouble compiling, please report the OS and version
(for example Fedora 44, Ubuntu 24.04, Windows 11), the Qt version, and the actual compiler or linker error.

### Flatpak naming

Flatpak requires the desktop file, icon and metainfo launchable to be named after the app ID
(`io.github.jbdubbs.qsstv-experimental`), and the license files to be installed in
`share/licenses/io.github.jbdubbs.qsstv-experimental`. Configure with `-DQSSTV_APPID_NAMES=ON` to install them that way;
the default keeps the short `qsstv-experimental.*` names and `share/doc/qsstv` that the AppImage and native installs use. Under Flatpak the app also
takes its Wayland app ID from `$FLATPAK_ID`.

## Linux .deb and .rpm

`packaging/linux/make-packages.sh <image>` builds a native package inside a container of the target distribution, against
that distribution's own Qt, FFTW, OpenJPEG, libavif and libheif, so apt/dnf resolves the dependencies from the distribution's
repositories. It needs podman and a Hamlib checkout at `../hamlib-upstream-sstv`: the program needs Hamlib 4.7 or newer
(`hamlib/port.h`), which the releases the packages are built on do not ship, so the package carries its own shared `libhamlib` in
its private library folder (`/usr/lib64/qsstv-experimental/` on Fedora, `/usr/lib/<architecture>/qsstv-experimental/` on Debian; found through the program's RPATH; nothing else on the system sees it).

```
packaging/linux/make-packages.sh debian:13           # packages-out/qsstv-experimental_10.3.1_amd64.deb
packaging/linux/make-packages.sh fedora:41           # packages-out/qsstv-experimental-10.3.1-1.x86_64.rpm
ARCH=aarch64 packaging/linux/make-packages.sh debian:13     # arm64, under QEMU (slow)
packaging/linux/test-packages.sh packages-out/qsstv-experimental_10.3.1_amd64.deb debian:13 ubuntu:25.10 ubuntu:26.04
packaging/linux/test-packages.sh packages-out/qsstv-experimental-10.3.1-1.x86_64.rpm fedora:41 fedora:42 fedora:43 fedora:44
```

Build on the oldest release of each family and test on all the newer ones: the packages are built once on Debian 13 and
Fedora 41. `test-packages.sh` starts from a stock image for each release and installs the package the way a user would
(`apt-get install ./pkg.deb`, `dnf install ./pkg.rpm`), checks the installed files and libraries, runs a PD120 and a DRM
encode-and-decode round trip headless, validates the desktop and AppStream files, starts the window under Xvfb, runs
lintian or rpmlint (reported, not enforced), and removes the package again.

`packaging/linux/probe.sh [image...]` answers "can this release carry a package?": it installs the build dependencies and
runs the CMake configure step. Qt 6.5 or newer is the limit: Ubuntu 24.04 and Debian 12 ship Qt 6.4 (and Qt 6.4's PulseAudio
backend misbehaves), so the AppImage is their package. The CMake switch behind it is `-DQSSTV_NATIVE_PACKAGE=ON` (needs
`-DHAMLIB_ROOT=` of a shared Hamlib build), then `cpack -G DEB` or `cpack -G RPM`.

## Linux AppImage

`packaging/appimage/build.sh` builds the self-contained AppImage inside an Ubuntu 24.04 container (glibc 2.39
floor, which is why the README asks for Ubuntu 24.04 or Fedora 40 and later) with the official Qt 6.11 binaries. It needs Docker and a Hamlib checkout at `../hamlib-upstream-sstv`
(a sibling of this repository), which it builds inside the container.

```
packaging/appimage/build.sh                  # x86_64, version 10.3.1 by default
VERSION=10.3.1 packaging/appimage/build.sh
ARCH=aarch64 packaging/appimage/build.sh     # arm64, built under QEMU emulation (slow)
```

The result is `QSSTV-Experimental-<version>-<arch>.AppImage` in the repository root (override with `OUT_DIR`).
The AppImage also bundles `kimageformats` and the libheif codec plugins, which provide the AVIF and HEIC formats.

Next to the AppImage the build writes `<name>.AppImage.zsync` (delta-update data) and `<name>.AppImage.sha256`.
Upload the AppImage and the `.zsync` to the GitHub release. The AppImage embeds the update information
`gh-releases-zsync|jbdubbs|QSSTV-Experimental|latest|QSSTV-Experimental-*-<arch>.AppImage.zsync`, so
`appimageupdatetool`, AppImageLauncher and Gear Lever can update it; GitHub's `latest` skips releases flagged
"pre-release", so the public release must be a normal one. Inspect with `./X.AppImage --appimage-updateinfo`.

### Desktop integration and updating (AppImage)

- On first start the AppImage offers to add a menu entry and icons (`~/.local/share/{applications,icons,metainfo}`).
  `Help > Desktop integration...` or `--install` / `--uninstall` does the same from the menu or a terminal; an entry
  whose AppImage was moved or replaced by a newer release is re-pointed automatically, and `--uninstall` removes the
  entries, icons and metadata of any release (it sweeps `qsstv-experimental*.desktop` and any entry launching a
  `QSSTV-Experimental*.AppImage`; `appimagekit_*` files from AppImageLauncher are left alone).
- `Help > Check for updates...` uses the `appimageupdatetool` bundled in the AppImage (without one it opens the releases page): a progress window, then the program restarts into the new AppImage and the old file is removed (tests/appupdate).
- No FUSE (Ubuntu 24.04+, Fedora)? Run with `APPIMAGE_EXTRACT_AND_RUN=1` or `--appimage-extract-and-run`.

### arm64 (aarch64) AppImage

`ARCH=aarch64` (or `arm64`) builds the same AppImage for 64-bit ARM Linux (Raspberry Pi and other SBCs), named
`QSSTV-Experimental-<version>-aarch64.AppImage`. It uses the same scripts and the same bundled dependencies as the
x86_64 build; the arch-specific parts are Docker build arguments that `build.sh` sets for you.

On an x86_64 machine it builds under QEMU user emulation (`--platform linux/arm64`), so it needs Docker plus QEMU
binfmt support for aarch64 (on Fedora `qemu-user-static`; on Debian/Ubuntu `qemu-user-static` and `binfmt-support`;
check that `/proc/sys/fs/binfmt_misc/qemu-aarch64` exists). Expect a cold build to take one to two hours because
the Qt-dependent compile runs emulated; Docker caches the image layers, so later builds only redo the container step.
On a native arm64 host it is an ordinary, fast build with the same command.

```
ARCH=aarch64 VERSION=10.3.1 OUT_DIR=/some/dir packaging/appimage/build.sh
```

Notes on how the arm64 build differs (all handled in the scripts, listed here for when something breaks):

- **Qt:** the official `linux_arm64` / `linux_gcc_arm64` Qt 6.11.2 from `aqtinstall`, restricted with
  `--archives qtbase qtdeclarative qtsvg qtwayland qttranslations icu`. The automatically pulled `qttools` archive
  fails to extract under QEMU (`zipfile.BadZipFile`), and nothing here uses it. The install also uses the native
  `7z` (`--external 7z`) and retries up to three times.
- **linuxdeploy:** the `aarch64` AppImages. Their ELF header carries the `AI\x02` marker that stops QEMU's binfmt
  from executing them, so the Dockerfile zeroes those three bytes before `--appimage-extract`.
- **Extra libraries:** the official aarch64 Qt's `libQt6XcbQpa` links `libSM`/`libICE` (the x86_64 one does not), so
  `libsm6 libice6` are installed; nothing else extra is bundled, to stay in parity with x86_64.
- **Multimedia plugin:** the aarch64 Qt also ships a GStreamer plugin. `inside.sh` deletes it after the CMake
  configure step (deleting it earlier breaks Qt6Multimedia's CMake targets); only the FFmpeg backend is shipped,
  as on x86_64.

The container builds whatever is in the working tree, including uncommitted changes. For a release, build from a
clean export of the commit instead, for example:

```
mkdir -p /tmp/rel/qsstv-experimental && git archive HEAD | tar -x -C /tmp/rel/qsstv-experimental   # plus a sibling /tmp/rel/hamlib-upstream-sstv
ARCH=aarch64 /tmp/rel/qsstv-experimental/packaging/appimage/build.sh
```

Verify the result before publishing: `file` shows an aarch64 ELF; the highest `GLIBC_` symbol (via `objdump -T`) is
at most 2.39; `ldd` of the binary and the Qt plugins shows nothing "not found" in a bare `ubuntu:24.04` arm64
container; and `QT_QPA_PLATFORM=offscreen ./QSSTV-Experimental-*.AppImage --batch some.wav` decodes a recording.
Emulation cannot test audio, so run RX and TX on real hardware as well.

## Windows (cross-compiled from Fedora)

The Windows build is a MinGW cross-compile.

1. Install the toolchain and libraries:

   ```
   sudo dnf install mingw64-gcc mingw64-gcc-c++ mingw64-binutils mingw64-winpthreads \
       mingw64-qt6-qtbase mingw64-qt6-qtmultimedia mingw64-qt6-qtserialport mingw64-qt6-qtsvg \
       mingw64-fftw mingw64-openjpeg mingw64-libusb1 mingw64-libvorbis mingw64-nsis \
       cmake git autoconf automake libtool nasm
   ```

   `mingw64-libvorbis` lets Decode From File read Ogg Vorbis files; the build warns and carries on without it.
   `mingw64-nsis` provides `makensis`, which builds the Windows installer. The Hamlib script needs autoconf, automake and
   libtool; with `nasm` the AVIF encoder is built with its fast (SIMD) code.

2. Cross-build Hamlib. It is vendored and linked statically, never taken from a system package. The script reads a
   Hamlib checkout from `$HAMLIB_SRC` (default `~/projects/hamlib-upstream-sstv`):

   ```
   tools/build-hamlib-win64.sh
   ```

3. Cross-build the AVIF and HEIC image plugins (libde265, libaom, libheif, libavif and the `kimg_avif` /
   `kimg_heif` plugins) into `third_party/imageformats-win64`. Run it once, before the main build; without it the
   package simply lacks those two formats:

   ```
   tools/build-image-plugins-win64.sh
   ```

4. Build and package:

   ```
   cmake -S src -B build-mingw64 \
       -DCMAKE_TOOLCHAIN_FILE=/usr/share/mingw/toolchain-mingw64.cmake \
       -DCMAKE_BUILD_TYPE=Release \
       -DPKG_CONFIG_EXECUTABLE=/usr/bin/x86_64-w64-mingw32-pkg-config \
       -DHAMLIB_ROOT="$PWD/third_party/hamlib-win64"
   cmake --build build-mingw64 -j$(nproc)
   tools/package-win64.sh
   ```

   The output is `build-mingw64/QSSTV-Experimental-<version>-win64.exe`, an NSIS installer (the script works around
   Fedora's `makensis` lacking 32-bit stubs, so run it rather than `cpack` directly) that installs `qsstv-experimental.exe` and every required Qt, MinGW,
   FFTW, OpenJPEG and Hamlib DLL plus the Qt plugins.

5. Check that the package bundles every DLL it needs, including indirect ones:

   ```
   tools/check-win-deps.py build-mingw64/qsstv-experimental.exe \
       --package-dir build-mingw64/_CPack_Packages/win64/NSIS/QSSTV-Experimental-<version>-win64
   ```

Supported systems: 64-bit Windows 10 version 1809 or newer, and Windows 11 (Qt 6's own minimum). Run `winver` to
check your version.

## Image formats

Pictures are loaded and saved through Qt's image plugins, so the available formats depend on the plugins your Qt
provides. PNG, JPEG, GIF and BMP are always available; JPEG 2000 is handled by OpenJPEG. The image dialogs list the
formats your build can read.

| Format | Linux AppImage | Windows installer | macOS app | Source build |
|---|---|---|---|---|
| WebP | yes | yes | yes | needs Qt's `qtimageformats` (Fedora `qt6-qtimageformats`) |
| AVIF | yes | yes | yes | needs libavif (built with the libaom encoder); the KDE `kimageformats` plugin is not needed |
| HEIC/HEIF | yes | yes | yes | needs `kimageformats` and libheif **with an HEVC decoder** (Fedora `libheif-freeworld`, Debian/Ubuntu `libheif-plugin-libde265`); on macOS nothing to install |

Fedora's stock libheif has no HEVC decoder, so HEIC loads there once a freeworld or HEVC-capable libheif is
installed; AVIF works either way. HEIC decoding uses libde265 (LGPL); HEVC patent exposure varies by jurisdiction.
On macOS, HEIC is read by Qt's own `qmacheif` plugin through Apple's image framework, which the bundle includes (`macdeployqt`
copies it), so the KDE plugin is built there for AVIF only.

A picture's EXIF/HEIF orientation is applied wherever it is loaded, including `--encode`. `tests/imageorient/run.sh` checks
that by sending sideways JPEGs (and, on macOS, HEIC files written by the system) through `--encode` and `--batch` and comparing
them with the original; `tools/macos-build.sh` runs it on the bundled app, and it runs on Linux too (JPEG only, HEIC needs macOS).

AVIF does not depend on the plugin: the program links libavif directly (Fedora `libavif-devel`, Debian/Ubuntu `libavif-dev`,
Homebrew `libavif`), and libavif must be built with the libaom encoder. It sends and receives AVIF over DRM (Transmit > DRM >
Encoding), saves received pictures as AVIF (the picture file format list offers AVIF whenever libavif is built in), and opens
AVIF files when Qt has no AVIF plugin, as on Android. Without libavif at build time the DRM AVIF choice is grayed out and
AVIF files need the plugin. All the release builds include libavif. `tools/macos-build.sh` checks an AVIF DRM round trip on the
bundled app, as does the macOS workflow; `tests/imagefmt/app.sh` checks the plugin-less AVIF paths.

The Android app has neither plugin. It reads HEIC/HEIF by letting the phone decode the picture when it is picked or shared
(`FileHelper.decodeToPng`, called from `platformFiles::importPicked`), so no HEVC decoder is built in; HEIC is not offered as a
file format to save.

## macOS

Apple Silicon (arm64) and Intel (x86_64); both builds require macOS 15 or newer. The release builds are made with
`tools/macos-release.sh` in a VM (below). Testers have verified the app's operation on real Intel and Apple Silicon Macs. The headless
tests cannot cover live audio, the microphone prompt, the GUI or CAT.

```
brew install cmake pkg-config qt@6 fftw openjpeg hamlib libvorbis libavif
cmake -S src -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$(brew --prefix qt@6)"
cmake --build build -j"$(sysctl -n hw.ncpu)"
```

This produces `build/qsstv-experimental.app`. To make it self-contained, run `"$(brew --prefix qt@6)/bin/macdeployqt" build/qsstv-experimental.app`
and sign it ad hoc with `codesign --force --deep --sign - build/qsstv-experimental.app`; `.github/workflows/macos.yml` does exactly
this, adds the icon (`packaging/macos/qsstv-experimental.iconset`, made by `packaging/macos/make-icon.py`), and keeps a `.dmg` as a workflow artifact (Actions > "macOS build" > a run >
Artifacts). That workflow is run by hand only, as a fallback, and does not touch releases.

The desktop interface has its own look on macOS (`src/widgets/maclook.cpp`: system font, flat toolbar buttons with SF Symbols,
macOS menus). `QSSTV_MAC_LOOK=1` shows its fonts, sizes and menus on another system, to check the layout without a Mac; the
symbols exist only on macOS.

The build is not notarized, so Gatekeeper blocks the first launch of a downloaded copy ("Not Opened"; since macOS 15,
right-click > Open no longer gets past it). Click Done, then System Settings > Privacy & Security > Open Anyway, or run
`xattr -dr com.apple.quarantine /Applications/QSSTV-Experimental.app`. On first use macOS asks
for microphone access; if you deny it, re-enable it under System Settings > Privacy & Security > Microphone.

Headless checks work as on Linux: `QSSTV_BIN=build/qsstv-experimental.app/Contents/MacOS/qsstv-experimental tests/filedecode/run.sh` (needs
Homebrew bash, `brew install bash`, since macOS ships bash 3.2). Ogg Vorbis files are decoded with libvorbisfile
because macOS's audio decoder does not handle Vorbis.

### macOS build in a VM

`tools/macos-release.sh` builds, tests and packages the app in a macOS 15 VM on a Linux computer, with no GitHub runner: it sends the
working tree over SSH, runs `tools/macos-build.sh` there (the steps of the workflow) and fetches the `.dmg`. `tools/macos-build.sh`
also runs on a real Mac. It takes Qt from qt.io and the small libraries from Homebrew.

It builds arm64 by default; `--arch x86_64` builds the Intel app and `--arch all` both. For Intel on Apple Silicon the small libraries are
compiled from source (`tools/build-macos-x86-deps.sh`, about 25 minutes in the VM, once). Rosetta does not work in a reims-ctl VM, so the
Intel app is built there without its tests: try it on an Intel Mac or VM.

**For a release:** push the tag, create the GitHub release for it (a draft will do), check out the tag and run
`tools/macos-release.sh --upload TAG`. It builds both apps from scratch and attaches `QSSTV-Experimental-TAG-macos-arm64.dmg` and
`-x86_64.dmg` to the release, after both are built and the arm64 one has passed its tests. It refuses before building if the checked-out
commit is not the tagged one, a tracked file is changed, or the release already has those files (`--replace` to replace them).

The VM is an Apple Silicon one in [reims-ctl](https://github.com/steelbrain/reims-vgpu), set up once:

1. `reims-ctl create macos-15 --ipsw 15.6.1 --disk-size 128G --memory 4G --ssh-port 2222`, then `reims-ctl start macos-15` and go through
   macOS setup. Turn off automatic updates, and turn on System Settings > General > Sharing > Remote Login.
2. Make a key and put it on the VM:
   `ssh-keygen -t ed25519 -N '' -f ~/.ssh/qsstv_macos15_ed25519 && ssh-copy-id -i ~/.ssh/qsstv_macos15_ed25519 -p 2222 USER@127.0.0.1`
3. In the VM, install the Command Line Tools (`xcode-select --install`) and [Homebrew](https://brew.sh).
4. `tools/macos-release.sh --setup` installs the libraries and Qt, then builds.

## Android

The Android build lives in this tree. It receives and transmits through the phone's own microphone
and speaker (or a headset or USB audio interface), asks for the microphone permission, keeps receiving with the screen off (a
foreground service), saves received pictures to the gallery and decodes recordings opened from a file manager ("Open with"). The
screens are Qt Quick (`src/qml`, built with `-DQSSTV_QML_UI=ON`, which is the default on Android and required there): Receive, Transmit and
Gallery with a bottom navigation, Settings as a list of pages. A desktop build with `-DQSSTV_QML_UI=ON` shows them with `QSSTV_UI=qml`
(`tests/qmlui` takes screenshots of them). USB serial adapters (Digirig, FTDI, CP210x, CH34x, Prolific, CDC) carry the CAT and PTT lines: the Java library
usb-serial-for-android is bundled (`packaging/android/libs`), Hamlib reaches the rig through a loopback TCP port that
`CatBridge.java` connects to the adapter, and RTS/DTR PTT is driven by the program itself, as is CM108 GPIO PTT (`Cm108Helper.java`). The GPS button uses the phone's position
(Qt Positioning) instead of a serial receiver, and camera pictures are turned and mirrored the way the camera says. Releases
carry a signed arm64 `.apk` to side-load; it is not on Google Play. Parts that need a phone or a radio interface have had less
testing than the desktop versions (`tests/catbridge`, `tests/gps` and `tests/camorient` use stand-ins).
Android 10 (API 29) or newer, 64-bit ARM (`arm64-v8a`) or `x86_64` for the emulator.

You need JDK 21, the Android SDK with platform 36 and **NDK 27.2.12479018 (r27c)**, and Qt 6.11.2 for Android (the NDK must be
the one the Qt kit was built with) plus the matching desktop Qt as the host tools, for example with [aqtinstall](https://github.com/miurahr/aqtinstall):

```
aqt install-qt linux desktop 6.11.2 linux_gcc_64 -O ~/Qt
aqt install-qt all_os android 6.11.2 android_arm64_v8a -m qtmultimedia qtserialport qtpositioning qtimageformats -O ~/Qt
```

FFTW, OpenJPEG, libaom/libavif, Hamlib and Oboe (the Android audio library) are cross-compiled as static libraries by `tools/build-android-deps.sh` (set `ABIS`
and `ONLY` to build less; it needs a local Hamlib checkout, `HAMLIB_SRC`, like the Windows build). Then configure with the Android kit
and let pkg-config find them:

```
tools/build-android-deps.sh
DEPS=$PWD/third_party/android-deps/arm64-v8a
export JAVA_HOME=/path/to/jdk-21 PKG_CONFIG_LIBDIR=$DEPS/lib/pkgconfig
~/Qt/6.11.2/android_arm64_v8a/bin/qt-cmake -S src -B build-android-arm64 -G Ninja \
  -DQT_HOST_PATH=$HOME/Qt/6.11.2/gcc_64 -DANDROID_SDK_ROOT=$HOME/Android/Sdk \
  -DANDROID_NDK_ROOT=$HOME/Android/Sdk/ndk/27.2.12479018 -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DHAMLIB_ROOT=$DEPS -DCMAKE_FIND_ROOT_PATH=$DEPS
cmake --build build-android-arm64
```

Use Release or RelWithDebInfo: a Debug build is refused on Android (the oscilloscope needs Qwt). The result is an unsigned APK
in `build-android-arm64/android-build/build/outputs/apk/release/`. Align and sign it before installing (the debug key that
Android Studio creates is fine for testing), then `adb install`:

```
BT=$HOME/Android/Sdk/build-tools/36.0.0
$BT/zipalign -f -p 4 android-build-release-unsigned.apk app-aligned.apk
$BT/apksigner sign --ks ~/.android/debug.keystore --ks-pass pass:android --out app.apk app-aligned.apk
adb install -r app.apk
```

The application id is `io.github.jbdubbs.qsstv_experimental` and the version comes from `CPACK_PACKAGE_VERSION`
(the version code is derived from it, see the end of `src/CMakeLists.txt`). For the emulator build `android_x86_64` with the matching
`build-android-x86_64` and deps directory. On a Linux host with SELinux enforcing (Fedora), start the emulator with `-gpu host`:
its software renderer (SwiftShader) needs executable heap memory, which SELinux denies, and the emulator then crashes at startup.

**The release build is one script, run on this computer (there is no Android workflow on GitHub):** `tools/android-release.sh [-b BUILD] [-o OUT_DIR] [--abi ...] [--aab] [--no-smoke]`
configures and builds both ABIs, checks the 16 KB page alignment of every library and that only the Material and Basic Quick Controls styles are packed,
runs the CAT bridge test, aligns and signs the APKs (`~/.android/qsstv-sideload.jks`, the debug key without it), and runs `tests/androidsmoke/run.sh` on
the x86_64 build in the emulator (`qsstv_api36`, started with `-gpu host` unless a device is already connected). The signed packages are written to
`~/projects/qsstv-release-<version>/android/`; the arm64 APK is the one that goes on the GitHub release. `--aab` also builds the Google Play bundle.

What to look at when something does not work on a phone: `adb logcat -s qsstv-audio qsstv-service qsstv-files` shows the audio devices
and route that were opened, the microphone level and problems (muted, overloaded), the foreground service, and the files that were
picked, decoded and added to the gallery. The User's Guide (⋮ > Help) is compiled into the app and shown in the
browser from a server on 127.0.0.1; `tests/guideserver/run.sh` checks that server on the desktop.
