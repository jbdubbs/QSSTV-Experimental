cmake_minimum_required(VERSION 3.16)
project(qsstv LANGUAGES CXX)

# --- Phase 0 of the cross-platform plan: qmake -> CMake, Linux/macOS parity with the
# existing qsstv.pro. Windows sources/backends land incrementally in later phases (see
# /home/jbdubbs/.claude/plans/crystalline-sleeping-thompson.md); this file does not yet
# attempt a Windows configuration.

set(CMAKE_CXX_STANDARD 17)   # Qt 6 requires C++17 and sets it anyway
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
if(ANDROID AND CMAKE_BUILD_TYPE STREQUAL "Debug")
  # The source ties the debug oscilloscope (scope/*, Qwt) to a Debug build (no QT_NO_DEBUG), and Qwt does not exist for Android
  message(FATAL_ERROR "Android builds use Release or RelWithDebInfo (symbols for gdb); Debug would need the desktop-only Qwt oscilloscope")
endif()

set(CMAKE_INCLUDE_CURRENT_DIR ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Widgets Network Xml SerialPort Multimedia Svg)
if(ANDROID)
  find_package(Qt6 6.5 REQUIRED COMPONENTS Positioning)   # the phone's own location (android/qtlocationsource.cpp)
endif()
# The Qt Quick user interface for phones and tablets (src/qml): on for Android, and for a development build on the desktop (run with
# QSSTV_UI=qml). Android always builds it.
option(QSSTV_QML_UI "Build the Qt Quick user interface for phones and tablets (src/qml)" ${ANDROID})
if(ANDROID AND NOT QSSTV_QML_UI)
  message(FATAL_ERROR "The Android program has only the Qt Quick interface: build it with QSSTV_QML_UI=ON (the Widgets touch shell is gone)")
endif()
if(QSSTV_QML_UI)
  find_package(Qt6 6.9 REQUIRED COMPONENTS Qml Quick QuickControls2)   # 6.9 for the SafeArea attached type
endif()
if(UNIX AND NOT APPLE AND NOT ANDROID)
  # only used to probe for xdg-desktop-portal at startup (native file dialogs, see preferPortalTheme())
  find_package(Qt6 REQUIRED COMPONENTS DBus)
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(FFTW3 REQUIRED IMPORTED_TARGET fftw3 fftw3f)
pkg_check_modules(OPENJP2 REQUIRED IMPORTED_TARGET libopenjp2)
# AVIF over DRM talks to libavif directly; without it the AVIF encoding choice is simply unavailable
if(WIN32)
  # the cross-build uses the copy tools/build-image-plugins-win64.sh vendors (same find-root reason as HAMLIB_ROOT above)
  set(QSSTV_IMGFMT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/imageformats-win64")
  find_path(LIBAVIF_INCLUDE_DIR NAMES avif/avif.h HINTS "${QSSTV_IMGFMT_DIR}/include" NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)
  find_library(LIBAVIF_LIBRARY NAMES avif HINTS "${QSSTV_IMGFMT_DIR}/lib" NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)
  if(LIBAVIF_INCLUDE_DIR AND LIBAVIF_LIBRARY)
    set(LIBAVIF_FOUND TRUE)
    add_library(PkgConfig::LIBAVIF UNKNOWN IMPORTED)
    set_target_properties(PkgConfig::LIBAVIF PROPERTIES
      IMPORTED_LOCATION "${LIBAVIF_LIBRARY}"
      INTERFACE_INCLUDE_DIRECTORIES "${LIBAVIF_INCLUDE_DIR}"
      INTERFACE_COMPILE_DEFINITIONS AVIF_DLL)
  endif()
else()
  pkg_check_modules(LIBAVIF QUIET IMPORTED_TARGET libavif)
endif()

# --- Hamlib -------------------------------------------------------------------------
# On this dev box there is no system-wide hamlib package at all -- the project already
# builds against a from-source checkout (~/projects/hamlib-upstream-sstv/install), the
# same one Phase 1 of the plan vendors for Windows. HAMLIB_ROOT makes that explicit and
# reproducible instead of relying on PKG_CONFIG_PATH being set in the invoking shell;
# plain pkg-config discovery remains available for machines that do have a system
# hamlib.pc (e.g. a real distro package).
set(HAMLIB_ROOT "" CACHE PATH "Prefix of a from-source Hamlib install (skips pkg-config)")
if(HAMLIB_ROOT)
  # NO_CMAKE_FIND_ROOT_PATH: when cross-compiling (see cmake/ toolchain files),
  # CMAKE_FIND_ROOT_PATH_MODE_INCLUDE/LIBRARY are ONLY, which would otherwise restrict
  # this search to the mingw sysroot -- but HAMLIB_ROOT deliberately points outside it,
  # at this repo's own vendored build (see tools/build-hamlib-win64.sh).
  find_path(HAMLIB_INCLUDE_DIR NAMES hamlib/rig.h HINTS "${HAMLIB_ROOT}/include"
    NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)
  find_library(HAMLIB_LIBRARY NAMES hamlib HINTS "${HAMLIB_ROOT}/lib"
    NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)
  if(NOT HAMLIB_INCLUDE_DIR OR NOT HAMLIB_LIBRARY)
    message(FATAL_ERROR "HAMLIB_ROOT=${HAMLIB_ROOT} was set but hamlib/rig.h or libhamlib was not found under it")
  endif()
  add_library(hamlib::hamlib UNKNOWN IMPORTED)
  set_target_properties(hamlib::hamlib PROPERTIES
    IMPORTED_LOCATION "${HAMLIB_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${HAMLIB_INCLUDE_DIR}")
  # This vendored build is static, and a static archive doesn't carry its own transitive
  # link dependencies the way a shared lib's SONAME chain does -- tools/build-hamlib-win64.sh
  # picked up mingw64-libusb1 automatically (for the USB-CAT rig backends, e.g. FiFi-SDR/
  # FUNcube), so anything linking hamlib::hamlib needs libusb-1.0 explicitly too.
  pkg_check_modules(LIBUSB1 QUIET IMPORTED_TARGET libusb-1.0)
  set(_hamlib_extra_libs "")
  if(LIBUSB1_FOUND)
    list(APPEND _hamlib_extra_libs PkgConfig::LIBUSB1)
  endif()
  if(ANDROID)
    # the static archive carries Hamlib's Android sensor rotator backend (ASensor*) and logging
    list(APPEND _hamlib_extra_libs android log)
  endif()
  if(WIN32)
    # hamlib's network.c uses GetAdaptersAddresses() (IP Helper API) for interface
    # detection -- another static-archive transitive dependency our own link needs too.
    list(APPEND _hamlib_extra_libs iphlpapi)
  endif()
  if(_hamlib_extra_libs)
    set_target_properties(hamlib::hamlib PROPERTIES INTERFACE_LINK_LIBRARIES "${_hamlib_extra_libs}")
  endif()
  get_filename_component(QSSTV_HAMLIB_LIBDIR "${HAMLIB_LIBRARY}" DIRECTORY)
else()
  pkg_check_modules(HAMLIB REQUIRED IMPORTED_TARGET hamlib)
  add_library(hamlib::hamlib ALIAS PkgConfig::HAMLIB)
  pkg_get_variable(QSSTV_HAMLIB_LIBDIR hamlib libdir)
endif()


# --- Qwt (debug-only oscilloscope) ---------------------------------------------------
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  find_path(QWT_INCLUDE_DIR NAMES qwt_plot.h PATH_SUFFIXES qwt qt6/qwt qt5/qwt)
  find_library(QWT_LIBRARY NAMES qwt-qt6 qwt)
  if(NOT QWT_INCLUDE_DIR OR NOT QWT_LIBRARY)
    message(FATAL_ERROR "Debug build needs Qwt (scope/* oscilloscope) but it was not found; "
                         "install it or configure with -DCMAKE_BUILD_TYPE=Release")
  endif()
  add_library(qwt::qwt UNKNOWN IMPORTED)
  set_target_properties(qwt::qwt PROPERTIES
    IMPORTED_LOCATION "${QWT_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${QWT_INCLUDE_DIR}")
endif()

# --- Doxygen (optional; never blocks the build) -------------------------------------
find_package(Doxygen QUIET)

# --- Sources --------------------------------------------------------------------------
set(QSSTV_SOURCES
    main.cpp
    mainwindow.cpp
    config/baseconfig.cpp
    config/soundconfig.cpp
    config/deviceclocks.cpp
    config/devicegains.cpp
    utils/dirdialog.cpp
    utils/appimageintegration.cpp
    utils/appimageupdater.cpp
    utils/updatecheck.cpp
    utils/guideserver.cpp
    utils/logging.cpp
    utils/loggingparams.cpp
    appglobal.cpp
    utils/supportfunctions.cpp
    sound/wavio.cpp
    sound/wavreader.cpp
    config/directoriesconfig.cpp
    config/configdialog.cpp
    sound/soundbase.cpp
    sound/soundqtmultimedia.cpp
    sound/soundbackend.cpp
    utils/platformpermissions.cpp
    utils/platformservice.cpp
    utils/platformfiles.cpp
    utils/uimode.cpp
    widgets/spectrumwidget.cpp
    widgets/vumeter.cpp
    widgets/fftdisplay.cpp
    widgets/markerwidget.cpp
    dsp/downsamplefilter.cpp
    utils/arraydumper.cpp
    sound/calibration.cpp
    sound/calibrationmethod.cpp
    sound/calibrationwwv.cpp
    sound/wwvtickdetector.cpp
    sound/wwvtickfit.cpp
    sound/calibrationntp.cpp
    sound/calibrationsstv.cpp
    sound/slantfit.cpp
    sound/sntpclient.cpp
    sound/linefit.cpp
    dsp/synthes.cpp
    dsp/filterparam.cpp
    sound/waterfalltext.cpp
    utils/macroexpansion.cpp
    widgets/imageviewer.cpp
    widgets/touchpage.cpp
    widgets/reflow.cpp
    template/templatedoc.cpp
    template/templatelegacy.cpp
    template/mmsstvtemplate.cpp
    template/mmsstvimport.cpp
    template/templaterender.cpp
    template/templatevars.cpp
    gps/nmeaparser.cpp
    aprs/ax25.cpp
    aprs/mice.cpp
    aprs/afskrx.cpp
    aprs/micereceiver.cpp
    aprs/aprsserver.cpp
    aprs/kissserver.cpp
    aprs/agwframes.cpp
    aprs/agwserver.cpp
    aprs/kissserial.cpp
    aprs/pictureposition.cpp
    gps/gpsreader.cpp
    gps/locationsource.h
    gps/placelookup.cpp
    editor/editordocument.cpp
    editor/editorcommands.cpp
    editor/editorcanvas.cpp
    editor/editoricons.cpp
    editor/gradientedit.cpp
    editor/propertiespanel.cpp
    editor/layerspanel.cpp
    editor/macropalette.cpp
    editor/canvassizedialog.cpp
    editor/sizepreviewpanel.cpp
    editor/templatepresets.cpp
    editor/templateeditor.cpp
    editor/editorsetup.cpp
    utils/externaleditor.cpp
    widgets/textdisplay.cpp
    dispatch/dispatcher.cpp
    dispatch/filedecoder.cpp
    drmrx/bits2bytes.cpp
    drmrx/channeldecode.cpp
    drmrx/crc16_bytewise.cpp
    drmrx/crc8_c.cpp
    drmrx/deinterleaver.cpp
    drmrx/demodulator.cpp
    drmrx/drm.cpp
    drmrx/drmconstellationframe.cpp
    drmrx/drmrx.cpp
    drmrx/drmstatusframe.cpp
    drmrx/filter1.cpp
    drmrx/filter1c.cpp
    drmrx/fixform.cpp
    drmrx/getfoffsint.cpp
    drmrx/getmode.cpp
    drmrx/getofdm.cpp
    drmrx/getofdmsync.cpp
    drmrx/getsymbolidx.cpp
    drmrx/mkfacmap.cpp
    drmrx/mkmscmap.cpp
    drmrx/msdhardfac.cpp
    drmrx/msdhardmsc.cpp
    drmrx/newfft.cpp
    drmrx/psdmean.cpp
    drmrx/sourcedecoder.cpp
    drmrx/viterbi_decode.cpp
    drmtx/common/datadecoding/DABMOT.cpp
    drmtx/common/datadecoding/DataDecoder.cpp
    drmtx/common/datadecoding/MOTSlideShow.cpp
    drmtx/common/FAC/FAC.cpp
    drmtx/common/interleaver/BlockInterleaver.cpp
    drmtx/common/interleaver/SymbolInterleaver.cpp
    drmtx/common/matlib/MatlibSigProToolbox.cpp
    drmtx/common/matlib/MatlibStdToolbox.cpp
    drmtx/common/mlc/BitInterleaver.cpp
    drmtx/common/mlc/ChannelCode.cpp
    drmtx/common/mlc/ConvEncoder.cpp
    drmtx/common/mlc/EnergyDispersal.cpp
    drmtx/common/mlc/MLC.cpp
    drmtx/common/mlc/QAMMapping.cpp
    drmtx/common/ofdmcellmapping/CellMappingTable.cpp
    drmtx/common/ofdmcellmapping/OFDMCellMapping.cpp
    drmtx/common/SDC/SDCTransmit.cpp
    drmtx/common/sourcedecoders/AudioSourceDecoder.cpp
    drmtx/common/tables/TableFAC.cpp
    drmtx/common/util/CRC.cpp
    drmtx/common/util/Utilities.cpp
    drmtx/common/csoundout.cpp
    drmtx/common/DataIO.cpp
    drmtx/common/DRMSignalIO.cpp
    drmtx/common/CDrmTransmitter.cpp
    drmtx/common/OFDM.cpp
    drmtx/common/Parameter.cpp
    drmtx/bsrform.cpp
    drmtx/drmparams.cpp
    drmtx/drmtransmitter.cpp
    drmtx/drmtx.cpp
    logbook/logbook.cpp
    mainwidgets/gallerywidget.cpp
    mainwidgets/rxfunctions.cpp
    mainwidgets/rxwidget.cpp
    mainwidgets/txfunctions.cpp
    mainwidgets/txwidget.cpp
    rig/rigcontrol.cpp
    rig/seriallines.cpp
    rig/cm108lines.cpp
    sstv/modes/modeavt.cpp
    sstv/modes/modebase.cpp
    sstv/modes/modebw.cpp
    sstv/modes/modegbr.cpp
    sstv/modes/modegbr2.cpp
    sstv/modes/modejb60.cpp
    sstv/modes/modepd.cpp
    sstv/modes/modergb.cpp
    sstv/modes/moderobot1.cpp
    sstv/modes/moderobot2.cpp
    sstv/cw.cpp
    sstv/sstvparam.cpp
    sstv/sstvrx.cpp
    sstv/sstvtx.cpp
    sstv/chromacompanding.cpp
    sstv/chromaedgeboost.cpp
    nr/nrnet.cpp
    nr/nrpost.cpp
    nr/noisereduce.cpp
    nr/scunetmodule.cpp
    sstv/chromagridphase.cpp
    sstv/chromapseudoluma.cpp
    sstv/chromatriangledecimation.cpp
    sstv/syncprocessor.cpp
    utils/qurlinfo.cpp
    utils/reedsolomoncoder.cpp
    utils/rs.cpp
    xmlrpc/maiaFault.cpp
    xmlrpc/maiaObject.cpp
    xmlrpc/maiaXmlRpcServer.cpp
    xmlrpc/maiaXmlRpcServerConnection.cpp
    xmlrpc/xmlinterface.cpp
    config/operatorconfig.cpp
    widgets/extviewer.cpp
    config/guiconfig.cpp
    utils/qftp.cpp
    widgets/imagematrix.cpp
    widgets/waterfallform.cpp
    config/rigconfig.cpp
    config/gpsconfig.cpp
    config/serialports.cpp
    config/cwconfig.cpp
    config/drmprofileconfig.cpp
    config/ftpconfig.cpp
    config/hybridconfig.cpp
    config/repeaterconfig.cpp
    config/waterfallconfig.cpp
    utils/hybridcrypt.cpp
    sstv/visfskid.cpp
    sstv/synctrain.cpp
    sstv/ofdmrx.cpp
    analogofdm/aofdm_image.cpp
    analogofdm/aofdm_modem.cpp
    analogofdm/aofdm_preview.cpp
    analogofdm/aofdm_sched.cpp
    dsp/filters.cpp
    dsp/noiseblanker.cpp
    dsp/cnrmeter.cpp
    dsp/filter.cpp
    widgets/drmsegmentsview.cpp
    widgets/xyzplaintextedit.cpp
    utils/hexconvertor.cpp
    config/frequencyselectwidget.cpp
    utils/fftcalc.cpp
    utils/jp2io.cpp
    utils/avifenc.cpp
    utils/drmquality.cpp
    utils/color.cpp
    widgets/testpatternselection.cpp
    utils/filewatcher.cpp
    utils/ftpthread.cpp
    utils/ftpfunctions.cpp
    videocapt/cameradialog.cpp
    videocapt/beacondialog.cpp
    videocapt/beaconcapture.cpp
    videocapt/frameimage.cpp
    videocapt/imagesettings.cpp
)

if(ANDROID)
  # the native sound backend (AAudio through Oboe); the other platforms use soundqtmultimedia.cpp only
  list(APPEND QSSTV_SOURCES utils/applog.cpp sound/soundandroid.cpp android/openwith.cpp android/androidaudio.cpp android/androidusb.cpp android/qtlocationsource.cpp android/photopicker.cpp android/androidshell.cpp android/androidhttp.cpp)
endif()

# Video capture used to be Linux/macOS-only V4L2 (excluded on macOS via the original
# qmake !macx: gate); Phase 5 of the cross-platform plan replaced it with a Qt Multimedia
# camera backend (QCamera/QMediaCaptureSession/QVideoSink) that works on every OS, same
# as audio (Phase 4, sound/soundqtmultimedia.cpp) already did -- so both are unconditional
# now instead of gated source lists.

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  list(APPEND QSSTV_SOURCES
    scope/scopeoffset.cpp
    scope/scopeview.cpp
    scope/scopeplot.cpp
  )
endif()

set(QSSTV_FORMS
    mainwindow.ui
    config/guiconfig.ui
    config/soundconfig.ui
    utils/loggingform.ui
    config/directoriesconfig.ui
    config/configdialog.ui
    widgets/spectrumwidget.ui
    sound/calibration.ui
    widgets/textdisplay.ui
    config/operatorconfig.ui
    drmrx/drmconstellationframe.ui
    drmrx/drmstatusframe.ui
    widgets/extviewer.ui
    widgets/sweepform.ui
    widgets/waterfallform.ui
    config/rigconfig.ui
    config/gpsconfig.ui
    config/cwconfig.ui
    config/drmprofileconfig.ui
    config/ftpconfig.ui
    config/hybridconfig.ui
    config/repeaterconfig.ui
    config/waterfallconfig.ui
    drmtx/bsrform.ui
    mainwidgets/gallerywidget.ui
    mainwidgets/rxwidget.ui
    mainwidgets/txwidget.ui
    widgets/freqform.ui
    drmrx/fixform.ui
    config/frequencyselectwidget.ui
    widgets/testpatternselection.ui
    videocapt/cameradialog.ui
    videocapt/imagesettings.ui
)

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  list(APPEND QSSTV_FORMS
    scope/scopeoffset.ui
    scope/plotform.ui
  )
endif()

if(ANDROID)
  # The Widgets dialogs that nothing in the Qt Quick screens reaches (#215). The Classic settings dialog, the state-holding pages
  # (mainWindow, rxWidget, txWidget, galleryWidget) and the config pages stay: the Qt Quick code reads and drives them. The callers
  # are cut out with #ifndef Q_OS_ANDROID. The Qt Quick template editor keeps editordocument, editorcommands and templatepresets.
  list(REMOVE_ITEM QSSTV_SOURCES
    editor/editorcanvas.cpp editor/editoricons.cpp editor/gradientedit.cpp editor/propertiespanel.cpp editor/layerspanel.cpp
    editor/macropalette.cpp editor/canvassizedialog.cpp editor/sizepreviewpanel.cpp editor/templateeditor.cpp editor/editorsetup.cpp
    sound/calibration.cpp widgets/extviewer.cpp videocapt/cameradialog.cpp videocapt/beacondialog.cpp videocapt/imagesettings.cpp
    drmtx/bsrform.cpp widgets/waterfallform.cpp widgets/testpatternselection.cpp)
  list(REMOVE_ITEM QSSTV_FORMS
    sound/calibration.ui widgets/extviewer.ui widgets/sweepform.ui widgets/waterfallform.ui drmtx/bsrform.ui widgets/freqform.ui
    widgets/testpatternselection.ui videocapt/cameradialog.ui videocapt/imagesettings.ui)
endif()

if(ANDROID)
  # an Android app is a shared library loaded by the Activity (libqsstv-experimental_<abi>.so), not an executable
  qt_add_executable(qsstv ${QSSTV_SOURCES} ${QSSTV_FORMS} qsstv.qrc editor/editor.qrc)
else()
  add_executable(qsstv ${QSSTV_SOURCES} ${QSSTV_FORMS} qsstv.qrc editor/editor.qrc)
endif()

if(WIN32)
  # GUI subsystem, not console -- double-clicking qsstv-experimental.exe shouldn't flash a console
  # window. main.cpp's attachParentConsoleIfAny() is what keeps --batch/--decode's
  # output reaching a terminal when launched from one despite this.
  set_target_properties(qsstv PROPERTIES WIN32_EXECUTABLE TRUE)
  # Embed the application icon in qsstv-experimental.exe (shown in Explorer / taskbar).
  target_sources(qsstv PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../packaging/windows/qsstv.rc")
  target_include_directories(qsstv PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../packaging/windows")
endif()

if(WIN32 OR APPLE)
  # Windows Media Foundation and AVFoundation (Qt's audio decoders there) have no Vorbis
  # decoder, so decode Ogg Vorbis with libvorbisfile (mingw64-libvorbis / brew libvorbis)
  # instead; see sound/wavreader.cpp.
  pkg_check_modules(VORBISFILE vorbisfile)
  if(VORBISFILE_FOUND)
    target_compile_definitions(qsstv PRIVATE QSSTV_HAVE_VORBISFILE)
    target_include_directories(qsstv PRIVATE ${VORBISFILE_INCLUDE_DIRS})
    target_link_directories(qsstv PRIVATE ${VORBISFILE_LIBRARY_DIRS})
    target_link_libraries(qsstv PRIVATE ${VORBISFILE_LIBRARIES})
  else()
    message(WARNING "vorbisfile not found (dnf install mingw64-libvorbis / brew install libvorbis): Ogg Vorbis files will not decode")
  endif()
endif()

target_include_directories(qsstv PRIVATE
    analogofdm aprs config dispatch drmrx drmtx dsp editor gps logbook mainwidgets
    rig scope sound sstv template utils widgets xmlrpc videocapt android qml nr
)

# Unlike qmake's uic (which resolves all FORMS into one shared include path), CMake's
# AUTOUIC only looks in the including .cpp's own directory by default -- e.g.
# mainwidgets/txwidget.cpp includes "ui_freqform.h" for widgets/freqform.ui. Point it at
# every directory that holds a .ui file instead.
# The executable is qsstv-experimental (qsstv-experimental.exe / qsstv-experimental.app) so it never collides with
# the original QSSTV's qsstv binary (issue #114). The target keeps its short name.
set_target_properties(qsstv PROPERTIES OUTPUT_NAME qsstv-experimental)

set_target_properties(qsstv PROPERTIES
    AUTOUIC_SEARCH_PATHS "${CMAKE_CURRENT_SOURCE_DIR};${CMAKE_CURRENT_SOURCE_DIR}/config;${CMAKE_CURRENT_SOURCE_DIR}/dispatch;${CMAKE_CURRENT_SOURCE_DIR}/drmrx;${CMAKE_CURRENT_SOURCE_DIR}/drmtx;${CMAKE_CURRENT_SOURCE_DIR}/dsp;${CMAKE_CURRENT_SOURCE_DIR}/logbook;${CMAKE_CURRENT_SOURCE_DIR}/mainwidgets;${CMAKE_CURRENT_SOURCE_DIR}/rig;${CMAKE_CURRENT_SOURCE_DIR}/scope;${CMAKE_CURRENT_SOURCE_DIR}/sound;${CMAKE_CURRENT_SOURCE_DIR}/sstv;${CMAKE_CURRENT_SOURCE_DIR}/utils;${CMAKE_CURRENT_SOURCE_DIR}/widgets;${CMAKE_CURRENT_SOURCE_DIR}/xmlrpc;${CMAKE_CURRENT_SOURCE_DIR}/videocapt"
)

# The schedule of the analog OFDM modes is the on-air format: transmitter and receiver must compute the same numbers on every machine, so no
# fused multiply-add (tests/analogofdm checks the checksums).
set_source_files_properties(analogofdm/aofdm_sched.cpp PROPERTIES COMPILE_OPTIONS -ffp-contract=off)

target_compile_definitions(qsstv PRIVATE QT_DEPRECATED_WARNINGS)
target_compile_options(qsstv PRIVATE -Wno-implicit-fallthrough)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  target_compile_options(qsstv PRIVATE -Wno-psabi)   # GCC-only; clang (macOS, the Android NDK) warns about it
endif()

if(APPLE)
  # .app bundle; the macOS CI workflow adds the icon, runs macdeployqt and ad-hoc signs it.
  set_target_properties(qsstv PROPERTIES
      MACOSX_BUNDLE TRUE
      MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/../packaging/macos/Info.plist.in"
      MACOSX_BUNDLE_SHORT_VERSION_STRING "10.3"
      MACOSX_BUNDLE_BUNDLE_VERSION "10.3")
  # The user guide is looked up in Contents/Resources/userguide.
  add_custom_command(TARGET qsstv POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_directory
              "${CMAKE_CURRENT_SOURCE_DIR}/../documentation/userguide"
              "$<TARGET_BUNDLE_CONTENT_DIR:qsstv>/Resources/userguide")
endif()

if(UNIX AND NOT APPLE AND NOT ANDROID)
  target_link_libraries(qsstv PRIVATE Qt6::DBus)
endif()

# the CM108 GPIO PTT (rig/cm108lines.cpp) talks to the HID stack of the system itself: no library to bundle, only system ones to link
if(WIN32)
  target_link_libraries(qsstv PRIVATE hid setupapi)
elseif(APPLE)
  target_link_libraries(qsstv PRIVATE "-framework IOKit" "-framework CoreFoundation")
endif()

target_link_libraries(qsstv PRIVATE
    Qt6::Core Qt6::Widgets Qt6::Network Qt6::Xml Qt6::SerialPort Qt6::Multimedia Qt6::Svg
    PkgConfig::FFTW3
    PkgConfig::OPENJP2
    hamlib::hamlib
)
if(ANDROID)
  target_link_libraries(qsstv PRIVATE Qt6::Positioning)
endif()
if(QSSTV_QML_UI)
  target_compile_definitions(qsstv PRIVATE QSSTV_QML_UI)
  target_link_libraries(qsstv PRIVATE Qt6::Qml Qt6::Quick Qt6::QuickControls2)
  set(QSSTV_QML_FILES Main.qml Theme.qml Icons.qml Icon.qml Chip.qml ChipScroller.qml ModeStrip.qml AppBar.qml NavItem.qml NavBar.qml NavRail.qml
      ExtendedFab.qml LevelMeter.qml BottomSheet.qml PreferenceRow.qml PictureCanvas.qml SpectrumStrip.qml StatusRow.qml
      ProgressLine.qml ReceiveScreen.qml PlaceholderScreen.qml ProgressRing.qml WideButton.qml ModeSheet.qml DetailsSheet.qml
      TxPictureBlock.qml PicturePill.qml VolumeNote.qml TxOptionsBlock.qml TransmitScreen.qml SendingOverlay.qml DrmSheet.qml CameraScreen.qml Snackbar.qml ToolsSheet.qml BeaconSheet.qml BeaconKey.qml FontSheet.qml AboutSheet.qml SegmentedTabs.qml ThumbCell.qml GalleryScreen.qml SelectionBar.qml ZoomImage.qml ViewerScreen.qml PrefGroup.qml RadioRow.qml RadioMark.qml ToggleSwitch.qml ThemedSlider.qml ThemedButton.qml ThemedSpinBox.qml ThemedMenuItem.qml Field.qml TextRow.qml ChoiceDialog.qml InlineBanner.qml ProblemDialog.qml FirstRunScreen.qml Stepper.qml ColorSwatches.qml ColorPage.qml GradientEditor.qml AskDialog.qml EditPanel.qml StartersSheet.qml TemplateSheet.qml TemplateEditorScreen.qml HowSteps.qml QualityBar.qml CalibrationPage.qml CalibrationNtpPage.qml CalibrationWwvPage.qml CalibrationSstvPage.qml CalibrationOverviewPage.qml DrmProfilesPage.qml DrmProfilePage.qml FrequencySheet.qml FrequenciesPage.qml TuneSheet.qml SettingsPage.qml SliderRow.qml SettingsScreen.qml)
  list(TRANSFORM QSSTV_QML_FILES PREPEND "qml/ui/" OUTPUT_VARIABLE QSSTV_QML_PATHS)
  foreach(f IN LISTS QSSTV_QML_FILES)   # the files sit flat in the module: its types are found by name
    set_source_files_properties("qml/ui/${f}" PROPERTIES QT_RESOURCE_ALIAS "${f}")
  endforeach()
  set_source_files_properties(qml/ui/Theme.qml qml/ui/Icons.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
  qt_add_qml_module(qsstv URI QSSTV VERSION 1.0 RESOURCE_PREFIX /qt/qml
      QML_FILES ${QSSTV_QML_PATHS}
      SOURCES qml/qmlui.cpp qml/appmodel.cpp qml/rxcontroller.cpp qml/txcontroller.cpp qml/imagesurface.cpp qml/waterfall.cpp qml/widgetwindows.cpp qml/gallerymodel.cpp qml/thumbnailprovider.cpp qml/settingscontroller.cpp qml/touchtemplateeditor.cpp qml/templatecanvas.cpp qml/calibrationcontroller.cpp qml/calibrationplot.cpp qml/drmprofilescontroller.cpp qml/frequencycontroller.cpp)
  set_target_properties(qsstv PROPERTIES QT_QML_ROOT_PATH "${CMAKE_CURRENT_SOURCE_DIR}/qml/ui")   # androiddeployqt: which QML plugins to package
endif()
if(ANDROID)
  # The User's Guide is compiled into the app (documentation/userguide stays the one source, see BUILDING.md): an Android app
  # has no folder to install it to, and guideserver serves it from :/userguide to the browser on 127.0.0.1
  file(GLOB_RECURSE QSSTV_GUIDE_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../documentation/userguide/*")
  qt_add_resources(qsstv "userguide" PREFIX "/userguide" BASE "${CMAKE_CURRENT_SOURCE_DIR}/../documentation/userguide"
                   FILES ${QSSTV_GUIDE_FILES})
endif()
if(ANDROID)
  # Oboe, built static by tools/build-android-deps.sh (it also uses OpenSL ES on a device without AAudio)
  find_path(OBOE_INCLUDE_DIR NAMES oboe/Oboe.h)
  find_library(OBOE_LIBRARY NAMES oboe)
  if(NOT OBOE_INCLUDE_DIR OR NOT OBOE_LIBRARY)
    message(FATAL_ERROR "Oboe not found: run tools/build-android-deps.sh (ONLY=oboe) and pass -DCMAKE_FIND_ROOT_PATH=<its output dir>")
  endif()
  target_include_directories(qsstv PRIVATE "${OBOE_INCLUDE_DIR}")
  target_link_libraries(qsstv PRIVATE "${OBOE_LIBRARY}" log OpenSLES)
endif()
if(LIBAVIF_FOUND)
  target_link_libraries(qsstv PRIVATE PkgConfig::LIBAVIF)
  if(ANDROID)
    # tools/build-android-deps.sh builds libavif static, and a static archive does not carry its codec
    pkg_check_modules(AOM REQUIRED IMPORTED_TARGET aom)
    target_link_libraries(qsstv PRIVATE PkgConfig::AOM)
  endif()
  target_compile_definitions(qsstv PRIVATE HAVE_LIBAVIF)
  message(STATUS "libavif found: AVIF over DRM enabled")
else()
  message(WARNING "libavif not found: AVIF over DRM will be unavailable")
endif()

if(UNIX AND NOT APPLE AND NOT ANDROID)
  # soundbase.cpp's clock_gettime(), needed on older glibc where it lived in librt before
  # merging into libc (glibc 2.34+); Windows has no -lrt and doesn't need one, and this
  # was wrongly `if(NOT APPLE)` before Phase 7's Windows cross-build caught it (that
  # condition also matches Windows, which promptly failed to link).
  target_link_libraries(qsstv PRIVATE rt)
endif()

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  target_link_libraries(qsstv PRIVATE qwt::qwt)
endif()

# Match the qmake build's rpath trick: find libhamlib.so at runtime without needing
# LD_LIBRARY_PATH, whether it came from HAMLIB_ROOT or system pkg-config.
# Native .deb/.rpm (packaging/linux/make-packages.sh): distributions ship Hamlib 4.x but this
# program uses the Hamlib 5.0 API, so the packages carry their own shared libhamlib in a
# private directory (installed below) and the program finds it through an absolute RPATH.
option(QSSTV_NATIVE_PACKAGE "Build for a native .deb/.rpm: libhamlib.so from HAMLIB_ROOT goes to <libdir>/qsstv-experimental, plus Debian copyright and changelog files" OFF)
include(GNUInstallDirs)
set(QSSTV_PRIVATE_LIBDIR "${CMAKE_INSTALL_FULL_LIBDIR}/qsstv-experimental")
if(QSSTV_HAMLIB_LIBDIR AND NOT ANDROID)
  set_target_properties(qsstv PROPERTIES BUILD_RPATH "${QSSTV_HAMLIB_LIBDIR}")
  if(QSSTV_NATIVE_PACKAGE)
    set_target_properties(qsstv PROPERTIES INSTALL_RPATH "${QSSTV_PRIVATE_LIBDIR}")
    # a position-independent executable, as distributions expect (Debian's compiler does it by default, Fedora's not)
    include(CheckPIESupported)
    check_pie_supported()
    set_target_properties(qsstv PROPERTIES POSITION_INDEPENDENT_CODE ON)
  else()
    # A Hamlib from the distribution sits in a directory the loader searches anyway; an RPATH
    # to it is redundant and .deb/.rpm checks flag it. A source build elsewhere keeps it.
    list(FIND CMAKE_C_IMPLICIT_LINK_DIRECTORIES "${QSSTV_HAMLIB_LIBDIR}" _hamlib_std)
    if(_hamlib_std EQUAL -1)
      set_target_properties(qsstv PROPERTIES INSTALL_RPATH "${QSSTV_HAMLIB_LIBDIR}")
    endif()
  endif()
endif()

# --- Install --------------------------------------------------------------------------
include(GNUInstallDirs)
if(WIN32)
  # The exe must sit next to its DLLs and plugin folders (platforms/, multimedia/, ...
  # below) -- Windows' DLL search checks the executable's own directory first, not a
  # bin/ subfolder one level up. CMAKE_INSTALL_BINDIR (bin/) is right for Linux/macOS,
  # where RPATH/install_name handle this instead, but would silently produce a package
  # that fails to launch with missing-DLL errors on Windows.
  install(TARGETS qsstv RUNTIME DESTINATION .)
elseif(NOT ANDROID)   # an Android app is packaged by androiddeployqt from the build tree, not installed
  install(TARGETS qsstv RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} BUNDLE DESTINATION .)
endif()
if(QSSTV_NATIVE_PACKAGE)
  if(NOT QSSTV_HAMLIB_LIBDIR OR NOT HAMLIB_ROOT)
    message(FATAL_ERROR "QSSTV_NATIVE_PACKAGE needs -DHAMLIB_ROOT=<prefix of a shared Hamlib build>")
  endif()
  # only the versioned shared library and its soname link (not the development symlink, static archive, libhamlib++ or pkgconfig)
  install(DIRECTORY "${QSSTV_HAMLIB_LIBDIR}/" DESTINATION "${CMAKE_INSTALL_LIBDIR}/qsstv-experimental"
          FILES_MATCHING PATTERN "libhamlib.so.*" PATTERN "pkgconfig" EXCLUDE)
endif()
# License and attribution files ship with every binary distribution.
set(QSSTV_LICENSE_FILES
  "${CMAKE_CURRENT_SOURCE_DIR}/../COPYING"
  "${CMAKE_CURRENT_SOURCE_DIR}/../THIRD_PARTY_LICENSES.md")
# Flatpak (Flathub) requires the desktop file, icon and metainfo launchable to be named
# after the app ID, and the license files to be installed in share/licenses/<app ID>. The
# AppImage and native installs keep the short "qsstv-experimental" names (the AppImage
# scripts and self-integration code depend on them), so the app-ID layout is opt-in:
# cmake -DQSSTV_APPID_NAMES=ON
option(QSSTV_APPID_NAMES "Install files named after the app ID, licenses in share/licenses (Flatpak)" OFF)
set(QSSTV_APP_ID "io.github.jbdubbs.qsstv-experimental")
if(WIN32)
  install(FILES ${QSSTV_LICENSE_FILES} DESTINATION .)
elseif(QSSTV_APPID_NAMES AND UNIX AND NOT APPLE)
  install(FILES ${QSSTV_LICENSE_FILES} DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/licenses/${QSSTV_APP_ID}")
else()
  install(FILES ${QSSTV_LICENSE_FILES} DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/doc/qsstv")
endif()
# The HTML User's Guide (Help > Users Guide) ships next to the licenses.
if(WIN32)
  install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/../documentation/userguide/" DESTINATION userguide)
else()
  install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/../documentation/userguide/" DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/doc/qsstv/userguide")
endif()
# Dev-tree fallback so Help > Users Guide works from an uninstalled build
target_compile_definitions(qsstv PRIVATE QSSTV_USERGUIDE_SRC_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../documentation/userguide")
if(UNIX AND NOT APPLE AND NOT ANDROID)
  # QSSTV_APPID_NAMES / QSSTV_APP_ID are declared with the license install above.
  set(QSSTV_DESKTOP_SRC "${CMAKE_CURRENT_SOURCE_DIR}/../qsstv-experimental.desktop")
  set(QSSTV_METAINFO_SRC "${CMAKE_CURRENT_SOURCE_DIR}/../packaging/linux/${QSSTV_APP_ID}.metainfo.xml")
  if(QSSTV_APPID_NAMES)
    set(QSSTV_ICON_NAME "${QSSTV_APP_ID}")
    file(READ "${QSSTV_DESKTOP_SRC}" _desktop)
    string(REPLACE "Icon=qsstv-experimental" "Icon=${QSSTV_APP_ID}" _desktop "${_desktop}")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/${QSSTV_APP_ID}.desktop" "${_desktop}")
    file(READ "${QSSTV_METAINFO_SRC}" _metainfo)
    string(REPLACE "<launchable type=\"desktop-id\">qsstv-experimental.desktop<"
                   "<launchable type=\"desktop-id\">${QSSTV_APP_ID}.desktop<" _metainfo "${_metainfo}")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/${QSSTV_APP_ID}.metainfo.xml" "${_metainfo}")
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/${QSSTV_APP_ID}.desktop" DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/applications")
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/${QSSTV_APP_ID}.metainfo.xml" DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/metainfo")
  else()
    set(QSSTV_ICON_NAME "qsstv-experimental")
    install(FILES "${QSSTV_DESKTOP_SRC}" DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/applications")
    install(FILES "${QSSTV_METAINFO_SRC}" DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/metainfo")
  endif()
  foreach(sz 16 32 48 64 128 256 512)
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/../packaging/linux/icons/qsstv-experimental-${sz}.png"
            DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/${sz}x${sz}/apps" RENAME ${QSSTV_ICON_NAME}.png)
  endforeach()
endif()

if(WIN32)
  # No windeployqt available for this cross-compiled target (Fedora's mingw64-qt6-qttools
  # doesn't ship a working one, since it's a native-PE tool meant to run on the target
  # OS) -- list the runtime DLLs and Qt plugins this app actually needs explicitly
  # instead. This list is the full *recursive* dependency closure (qsstv.exe's own
  # imports, plus every bundled DLL's and plugin's own imports, walked to a fixed point)
  # -- checking only qsstv.exe's and the plugins' own direct imports, as an earlier pass
  # here did, misses things like Qt6Gui/Qt6Network's own transitive pulls (ICU,
  # fontconfig/freetype/harfbuzz for text shaping, OpenSSL for TLS, pcre2, zlib, ...),
  # which don't show up until something using them actually runs -- which is exactly
  # what happened: "icui18n77.dll was not found" on first real Windows execution.
  # Re-run tools/check-win-deps.py after any Qt/mingw package update to re-verify this
  # list instead of trusting it blindly again.
  list(GET CMAKE_FIND_ROOT_PATH 0 MINGW_SYSROOT)
  set(QSSTV_WIN_RUNTIME_DLLS
    libgcc_s_seh-1.dll
    libwinpthread-1.dll
    libstdc++-6.dll
    libfftw3-3.dll
    libfftw3f-3.dll
    libopenjp2.dll
    libusb-1.0.dll
    libjpeg-62.dll
    Qt6Core.dll
    Qt6Gui.dll
    Qt6Multimedia.dll
    Qt6Network.dll
    Qt6SerialPort.dll
    Qt6Svg.dll
    Qt6Widgets.dll
    Qt6Xml.dll
    # Found only by walking the transitive closure (see tools/check-win-deps.py) --
    # Qt6Core's ICU/pcre2/zlib, Qt6Gui's font-shaping stack, Qt6Network's OpenSSL.
    iconv.dll
    icudata77.dll
    icui18n77.dll
    icuuc77.dll
    libbz2-1.dll
    libcrypto-3-x64.dll
    libexpat-1.dll
    libfontconfig-1.dll
    libfreetype-6.dll
    libglib-2.0-0.dll
    libharfbuzz-0.dll
    libintl-8.dll
    libpcre2-16-0.dll
    libpcre2-8-0.dll
    libpng16-16.dll
    zlib1.dll
    libwebp-7.dll
    libwebpdemux-2.dll
    libwebpmux-3.dll
    libsharpyuv-0.dll
  )
  if(VORBISFILE_FOUND)   # Ogg Vorbis decoding (mingw64-libvorbis, mingw64-libogg)
    list(APPEND QSSTV_WIN_RUNTIME_DLLS libvorbisfile-3.dll libvorbis-0.dll libogg-0.dll)
  endif()
  foreach(_dll ${QSSTV_WIN_RUNTIME_DLLS})
    install(FILES "${MINGW_SYSROOT}/bin/${_dll}" DESTINATION .)
  endforeach()

  # Qt loads plugins from <appdir>/<plugin-subdir>/ automatically (the same layout
  # windeployqt would produce), no qt.conf needed. qwindows.dll is required for any
  # window at all; the rest match what this app actually exercises: the camera backend
  # (Phase 5), JPEG save/load (snapshots, received/sent pictures), and a native-looking
  # widget style instead of Qt's generic fallback.
  install(FILES "${MINGW_SYSROOT}/lib/qt6/plugins/platforms/qwindows.dll" DESTINATION platforms)
  install(FILES "${MINGW_SYSROOT}/lib/qt6/plugins/multimedia/windowsmediaplugin.dll" DESTINATION multimedia)
  install(FILES "${MINGW_SYSROOT}/lib/qt6/plugins/imageformats/qjpeg.dll" DESTINATION imageformats)
  # WebP (mingw64-qt6-qtimageformats + mingw64-libwebp).
  install(FILES "${MINGW_SYSROOT}/lib/qt6/plugins/imageformats/qwebp.dll" DESTINATION imageformats)
  # SVG pictures (a logo added to a template); the editor's own icons are drawn with QSvgRenderer and need no icon plugin.
  install(FILES "${MINGW_SYSROOT}/lib/qt6/plugins/imageformats/qsvg.dll" DESTINATION imageformats)
  # AVIF/HEIC: KDE kimageformats plugins plus libheif/libavif (codecs linked in statically),
  # cross-built from source by tools/build-image-plugins-win64.sh into third_party/ (no mingw
  # packages exist). Optional: the package simply lacks those two formats if it was not run.
  set(QSSTV_IMGFMT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/imageformats-win64")
  if(EXISTS "${QSSTV_IMGFMT_DIR}/plugins/imageformats/kimg_heif.dll"
     AND EXISTS "${QSSTV_IMGFMT_DIR}/plugins/imageformats/kimg_avif.dll")
    install(FILES "${QSSTV_IMGFMT_DIR}/plugins/imageformats/kimg_heif.dll"
                  "${QSSTV_IMGFMT_DIR}/plugins/imageformats/kimg_avif.dll" DESTINATION imageformats)
    install(FILES "${QSSTV_IMGFMT_DIR}/bin/libheif.dll" "${QSSTV_IMGFMT_DIR}/bin/libavif.dll" DESTINATION .)
  else()
    message(STATUS "AVIF/HEIC plugins not found in ${QSSTV_IMGFMT_DIR} -- run tools/build-image-plugins-win64.sh to include them")
  endif()
  install(FILES "${MINGW_SYSROOT}/lib/qt6/plugins/styles/qmodernwindowsstyle.dll" DESTINATION styles)
  # HTTPS for the GitHub update check (Help > Check for updates)
  install(FILES "${MINGW_SYSROOT}/lib/qt6/plugins/tls/qschannelbackend.dll" DESTINATION tls)
endif()

# --- CPack ------------------------------------------------------------------------------
# One packaging mechanism for all three OSes. Windows ships only as an NSIS installer
# (no ZIP release; a ZIP generator stays available for local verification).
# Fedora: mingw64-nsis provides makensis.
# QSSTV-Experimental is built upon the original QSSTV 9.5.11 by Johan Maes, ON4QZ
# (https://www.qsl.net/o/on4qz).
set(CPACK_PACKAGE_NAME "QSSTV-Experimental")
set(CPACK_PACKAGE_VENDOR "QSSTV-Experimental")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "SSTV and HamDRM transceiver")
set(CPACK_PACKAGE_VERSION "10.3")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "QSSTV-Experimental")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/../LICENSE")
set(CPACK_GENERATOR "ZIP")
if(WIN32)
  set(CPACK_PACKAGE_FILE_NAME "QSSTV-Experimental-${CPACK_PACKAGE_VERSION}-win64")
  find_program(MAKENSIS_EXECUTABLE makensis)
  if(MAKENSIS_EXECUTABLE)
    set(CPACK_GENERATOR "NSIS")
    set(_ico "${CMAKE_CURRENT_SOURCE_DIR}/../packaging/windows/qsstv.ico")
    get_filename_component(_ico_native "${_ico}" ABSOLUTE)
    # 64-bit installer into Program Files (CPack's template elevates via UAC and installs for all
    # users); the wizard lets the user pick another folder.
    set(CPACK_NSIS_INSTALL_ROOT "$PROGRAMFILES")   # the 64-bit installer's own Program Files
    # InstallDirRegKey: an upgrade proposes the folder the previous install was put in (the
    # installer writes it to this key, but CPack's template never reads it back; #231).
    # LaunchAsUser: the installer runs elevated (admin), and the finish-page "Run" would start the program elevated too, where Windows
    # (UIPI) refuses every drag and drop from a normal Explorer window or the desktop (the no-drop cursor). explorer.exe starts it
    # with the token of the person who is logged in, as the Start menu does.
    file(WRITE "${CMAKE_BINARY_DIR}/launchasuser.nsh"
"Function LaunchAsUser\n  Exec '$\\\"$WINDIR\\explorer.exe$\\\" $\\\"$INSTDIR\\qsstv-experimental.exe$\\\"'\nFunctionEnd\n!define MUI_FINISHPAGE_RUN_FUNCTION LaunchAsUser\n")
    set(CPACK_NSIS_DEFINES "Target amd64-unicode\n  InstallDirRegKey HKLM 'Software\\\\QSSTV-Experimental\\\\QSSTV-Experimental' ''\n  !include ${CMAKE_BINARY_DIR}/launchasuser.nsh")
    set(CPACK_NSIS_MUI_ICON "${_ico_native}")
    set(CPACK_NSIS_MUI_UNIICON "${_ico_native}")
    set(CPACK_NSIS_INSTALLED_ICON_NAME "qsstv-experimental.exe")
    set(CPACK_NSIS_EXECUTABLES_DIRECTORY ".")   # the exe sits next to its DLLs, not in bin/
    set(CPACK_NSIS_DISPLAY_NAME "QSSTV-Experimental")
    set(CPACK_NSIS_PACKAGE_NAME "QSSTV-Experimental")
    set(CPACK_NSIS_CONTACT "jason@weisb.net")
    set(CPACK_NSIS_URL_INFO_ABOUT "https://github.com/jbdubbs/QSSTV-Experimental")
    set(CPACK_NSIS_HELP_LINK "https://github.com/jbdubbs/QSSTV-Experimental")
    set(CPACK_NSIS_COMPRESSOR "/SOLID lzma")
    # Upgrade in place; never touch PATH.
    set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
    # CPack's template runs the old uninstaller silently (/S): "Yes" to "uninstall the old version?" then goes straight on to the install
    # with nothing to see. Use the template of this CMake with that one switch taken out, so the uninstaller shows its own window (unless the
    # installer itself is silent), with its progress and its question about the settings. Looked for first through CPACK_MODULE_PATH.
    set(_nsis_template "${CMAKE_ROOT}/Modules/Internal/CPack/NSIS.template.in")
    if(EXISTS "${_nsis_template}")
      file(READ "${_nsis_template}" _nsis_text)
      set(_silent "ExecWait '\"$0\" /S _?=$3'")
      string(FIND "${_nsis_text}" "${_silent}" _silent_at)
      if(_silent_at GREATER -1)
        # a silent install (/S) keeps the silent uninstall, so it never waits for a click
        string(REPLACE "${_silent}" "IfSilent uninst_quietly\n  ExecWait '\"$0\" _?=$3'\n  Goto uninst_ran\nuninst_quietly:\n  ${_silent}\nuninst_ran:" _nsis_text "${_nsis_text}")
        # The old uninstaller runs with _?= (it stays where it is), so it cannot delete itself or its folder: do it here once it has ended,
        # so a canceled upgrade leaves nothing behind (RMDir only takes an empty folder).
        string(REPLACE "  IfErrors uninst_failed inst\n"
               "  IfErrors uninst_failed 0\n  Delete \"$3\\@CPACK_NSIS_UNINSTALL_NAME@.exe\"\n  RMDir \"$3\"\n  Goto inst\n" _nsis_text "${_nsis_text}")
        # an old install in the 32-bit Program Files (the default of the first installers) moves to Program Files; another folder stays
        string(REPLACE "  StrCpy $IS_DEFAULT_INSTALLDIR 0\n"
               "  ReadEnvStr $R9 \"ProgramFiles(x86)\"\n  StrCmp \"$R9\" \"\" +3\n  StrCmp \"$INSTDIR\" \"$R9\\@CPACK_PACKAGE_INSTALL_DIRECTORY@\" 0 +2\n    StrCpy $INSTDIR \"@CPACK_NSIS_INSTALL_ROOT@\\@CPACK_PACKAGE_INSTALL_DIRECTORY@\"\n  StrCpy $IS_DEFAULT_INSTALLDIR 0\n" _nsis_text "${_nsis_text}")
        file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/nsis-template")
        file(WRITE "${CMAKE_BINARY_DIR}/nsis-template/NSIS.template.in" "${_nsis_text}")
        set(CPACK_MODULE_PATH "${CMAKE_BINARY_DIR}/nsis-template")
      else()
        message(WARNING "CPack's NSIS template has no silent uninstall call to change: the old version is uninstalled without a window")
      endif()
    endif()
    set(CPACK_NSIS_MODIFY_PATH OFF)
    # Start-menu entry (the wizard also offers a desktop icon) and a GitHub link.
    set(CPACK_PACKAGE_EXECUTABLES "qsstv-experimental" "QSSTV-Experimental")
    set(CPACK_NSIS_MENU_LINKS "https://github.com/jbdubbs/QSSTV-Experimental" "QSSTV-Experimental on GitHub")
    # Publisher column in Add/Remove Programs (CPack's template would otherwise use the vendor name).
    set(CPACK_NSIS_EXTRA_INSTALL_COMMANDS
        "WriteRegStr SHCTX 'Software\\\\Microsoft\\\\Windows\\\\CurrentVersion\\\\Uninstall\\\\QSSTV-Experimental' 'Publisher' 'Jason Weisberger (NT0Y)'")
    # Finish page: offer to launch the app.
    set(CPACK_NSIS_MUI_FINISHPAGE_RUN "qsstv-experimental.exe")
    # Uninstall: offer to delete saved settings (QSettings registry key); default No keeps them.
    set(CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS
        "MessageBox MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2 'Also delete QSSTV-Experimental settings?$\\\\n$\\\\nChoose No to keep them for a future reinstall.' /SD IDNO IDNO +2\n  DeleteRegKey HKCU 'Software\\\\qsstv-experimental'\n  DeleteRegKey HKLM 'Software\\\\QSSTV-Experimental'")
  else()
    message(WARNING "makensis not found (Fedora: dnf install mingw64-nsis) -- CPack will only produce a ZIP, which is not a release artifact")
  endif()
elseif(UNIX AND NOT APPLE AND NOT ANDROID)
  # Native Linux packages: cpack -G DEB / cpack -G RPM, built by packaging/linux/make-packages.sh
  # inside a container of the target distribution (the runtime dependencies come from the
  # libraries the binary was linked against there). They install under /usr and use the
  # distribution's own Qt and libraries, and a private Hamlib 5 (QSSTV_NATIVE_PACKAGE); the AppImage is the self-contained alternative.
  if(QSSTV_NATIVE_PACKAGE)
    # Debian policy: /usr/share/doc/<package>/copyright and changelog.gz
    string(TIMESTAMP QSSTV_CHANGELOG_DATE "%a, %d %b %Y %H:%M:%S +0000" UTC)
    configure_file("${CMAKE_CURRENT_SOURCE_DIR}/../packaging/linux/debian-changelog.in" "${CMAKE_CURRENT_BINARY_DIR}/changelog" @ONLY)
    execute_process(COMMAND gzip -9nc "${CMAKE_CURRENT_BINARY_DIR}/changelog" OUTPUT_FILE "${CMAKE_CURRENT_BINARY_DIR}/changelog.gz")
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/changelog.gz" DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/doc/qsstv-experimental")
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/../packaging/linux/debian-copyright" DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/doc/qsstv-experimental" RENAME copyright)
  endif()
  set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
  set(CPACK_STRIP_FILES ON)
  set(CPACK_PACKAGE_CONTACT "Jason Weisberger <jason@weisb.net>")
  set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/jbdubbs/QSSTV-Experimental")
  set(CPACK_PACKAGE_DESCRIPTION "QSSTV-Experimental sends and receives amateur radio slow-scan television\n(analog SSTV) and digital SSTV (HamDRM), with rig control through Hamlib, a\ntemplate editor, a gallery and sound card calibration. It is built upon QSSTV\n9.5.11 by Johan Maes, ON4QZ.")
  # Package-manager names differ between distributions, so make-packages.sh passes the extra
  # ones (Qt plugins that are loaded at run time, so the linked libraries do not show them).
  set(QSSTV_DEB_DEPENDS "" CACHE STRING "Extra Depends of the .deb (comma separated)")
  set(QSSTV_DEB_RECOMMENDS "" CACHE STRING "Recommends of the .deb (comma separated)")
  set(QSSTV_RPM_REQUIRES "" CACHE STRING "Extra Requires of the .rpm (comma separated)")
  set(QSSTV_RPM_RECOMMENDS "" CACHE STRING "Recommends of the .rpm (space separated)")
  set(CPACK_DEBIAN_PACKAGE_NAME "qsstv-experimental")
  set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
  set(CPACK_DEBIAN_PACKAGE_SECTION "hamradio")
  set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
  if(QSSTV_NATIVE_PACKAGE)
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS_PRIVATE_DIRS "${QSSTV_PRIVATE_LIBDIR}")
  endif()
  set(CPACK_DEBIAN_PACKAGE_DEPENDS "${QSSTV_DEB_DEPENDS}")
  set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "${QSSTV_DEB_RECOMMENDS}")
  set(CPACK_RPM_PACKAGE_NAME "qsstv-experimental")
  set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
  set(CPACK_RPM_PACKAGE_DESCRIPTION "${CPACK_PACKAGE_DESCRIPTION}")
  set(CPACK_RPM_PACKAGE_LICENSE "GPL-3.0-or-later")
  set(CPACK_RPM_PACKAGE_GROUP "Applications/Communications")
  set(CPACK_RPM_PACKAGE_URL "${CPACK_PACKAGE_HOMEPAGE_URL}")
  set(CPACK_RPM_PACKAGE_AUTOREQ ON)
  set(CPACK_RPM_PACKAGE_REQUIRES "${QSSTV_RPM_REQUIRES}")
  set(_rpm_spec "")
  if(QSSTV_RPM_RECOMMENDS)   # CPack has no variable for weak dependencies; rpm 4.12+ reads them from the spec
    string(APPEND _rpm_spec "Recommends: ${QSSTV_RPM_RECOMMENDS}\n")
  endif()
  if(QSSTV_NATIVE_PACKAGE)    # the private libhamlib is neither required from nor offered to the rest of the system
    string(APPEND _rpm_spec "%global __requires_exclude ^libhamlib[.]so.*\n%global __provides_exclude_from ^${QSSTV_PRIVATE_LIBDIR}/.*\n")
  endif()
  set(CPACK_RPM_SPEC_MORE_DEFINE "${_rpm_spec}")
  # /usr/share/... and the like belong to the filesystem and other packages, not to this one
  set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION
      "/usr/share/applications;/usr/share/metainfo;/usr/share/icons;/usr/share/icons/hicolor;/usr/share/doc")
endif()
include(CPack)

# --- Android -------------------------------------------------------------------------------
# The package (APK/AAB) is built by androiddeployqt from these target properties plus packaging/android
# (the manifest and the launcher icons). See BUILDING.md for the full recipe.
if(ANDROID)
  if(COMMAND qt_policy)
    qt_policy(SET QTP0002 NEW)   # android-specific target properties may hold generator expressions, as valid JSON strings
  endif()
  # The QML files import QtQuick.Controls.Material (never the plain QtQuick.Controls): the qmldir of QtQuick.Controls lists all five
  # styles as optional imports, so androiddeployqt would pack Fusion, Imagine, Universal and FluentWinUI3 as well (about 10 MB). The CI
  # build fails when one of them is in the package.
  # versionName follows the release; versionCode must only ever grow (Google Play): major*1000000 + minor*10000 + patch*100 + build,
  # so 10.1 -> 10010000 and a later 10.1.1 -> 10010100. The build number (0 to 99, -DQSSTV_ANDROID_BUILD, the "build" input of the
  # Android workflow) is for another upload of the same release, e.g. a fix found by the testers of a closed test.
  set(QSSTV_ANDROID_BUILD 0 CACHE STRING "Build number 0-99 of this program version (the two last digits of the Android versionCode)")
  if(NOT QSSTV_ANDROID_BUILD MATCHES "^[0-9]+$" OR QSSTV_ANDROID_BUILD GREATER 99)
    message(FATAL_ERROR "QSSTV_ANDROID_BUILD must be a number from 0 to 99, not \"${QSSTV_ANDROID_BUILD}\"")
  endif()
  set(QSSTV_ANDROID_VERSION_NAME "${CPACK_PACKAGE_VERSION}")
  string(REGEX MATCH "^([0-9]+)\\.([0-9]+)(\\.([0-9]+))?" _ver "${QSSTV_ANDROID_VERSION_NAME}")
  if(NOT _ver)
    message(FATAL_ERROR "cannot derive the Android versionCode from CPACK_PACKAGE_VERSION=\"${CPACK_PACKAGE_VERSION}\"")
  endif()
  if(NOT CMAKE_MATCH_4)
    set(CMAKE_MATCH_4 0)
  endif()
  math(EXPR QSSTV_ANDROID_VERSION_CODE "${CMAKE_MATCH_1}*1000000 + ${CMAKE_MATCH_2}*10000 + ${CMAKE_MATCH_4}*100 + ${QSSTV_ANDROID_BUILD}")
  set_target_properties(qsstv PROPERTIES
      # the application id: permanent once the app is published, and an Android package name cannot contain a hyphen
      QT_ANDROID_PACKAGE_NAME "io.github.jbdubbs.qsstv_experimental"
      QT_ANDROID_APP_NAME "QSSTV-Experimental"
      QT_ANDROID_APP_ICON "@mipmap/ic_launcher"
      QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../packaging/android"
      QT_ANDROID_VERSION_NAME "${QSSTV_ANDROID_VERSION_NAME}"
      QT_ANDROID_VERSION_CODE "${QSSTV_ANDROID_VERSION_CODE}"
      QT_ANDROID_MIN_SDK_VERSION 29      # Android 10 (Qt 6.11 itself goes down to 9; 10 gives the per-app picture folder in the gallery and the dark theme without extra code)
      QT_ANDROID_TARGET_SDK_VERSION 36   # Android 16, what Google Play asks for
      QT_ANDROID_COMPILE_SDK_VERSION 36)
  message(STATUS "Android: ${QSSTV_ANDROID_VERSION_NAME}, versionCode ${QSSTV_ANDROID_VERSION_CODE}")
endif()
