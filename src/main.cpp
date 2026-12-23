/**************************************************************************
*   Copyright (C) 2000-2019 by Johan Maes                                 *
*   on4qz@telenet.be                                                      *
*   https://www.qsl.net/o/on4qz                                           *
*                                                                         *
*   This program is free software; you can redistribute it and/or modify  *
*   it under the terms of the GNU General Public License as published by  *
*   the Free Software Foundation; either version 2 of the License, or     *
*   (at your option) any later version.                                   *
*                                                                         *
*   This program is distributed in the hope that it will be useful,       *
*   but WITHOUT ANY WARRANTY; without even the implied warranty of        *
*   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the         *
*   GNU General Public License for more details.                          *
*                                                                         *
*   You should have received a copy of the GNU General Public License     *
*   along with this program; if not, write to the                         *
*   Free Software Foundation, Inc.,                                       *
*   59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.             *
***************************************************************************/

#include <QApplication>

#include <QtGui>
#include <QCommandLineParser>
#include <QDir>
#include <QStandardPaths>
#include <cstdio>

#ifdef Q_OS_WIN
#include <windows.h>
#endif
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)   // Qt defines Q_OS_LINUX on Android too, which has no QtDBus and no desktop portal
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QLibraryInfo>
#include <QPluginLoader>
#endif
#include "uimode.h"
#include "qmlui.h"
#include "touchpage.h"
#include "lefttabsstyle.h"
#include "appglobal.h"
#include "mainwindow.h"
#include "platformfiles.h"
#include <QPixmap>
#include <QSplashScreen>
#include <QEventLoop>
#include <QThread>
#include <QElapsedTimer>
#include <QTimer>
#include "dispatcher.h"
#include "dispatch/filedecoder.h"
#include "mainwidgets/rxwidget.h"
#include "mainwidgets/txwidget.h"
#include "sound/soundbase.h"
#include "sound/soundqtmultimedia.h"
#include "configparams.h"
#include "sstv/sstvparam.h"
#include <QAudioDevice>
#include "deviceclocks.h"
#include <QMediaDevices>
#include <QImageReader>
#include <QRegularExpression>
#include "drmtx/drmparams.h"
#include "supportfunctions.h"
#include "appimageintegration.h"
#include "templaterender.h"
#include "noisereduce.h"
#include "scunetmodule.h"


QSplashScreen *splash;

#ifdef Q_OS_WIN
/*!
  The Windows build is a GUI-subsystem executable (see CMakeLists.txt's
  WIN32_EXECUTABLE) so double-clicking qsstv.exe from Explorer never flashes a console
  window behind the GUI -- but this app also has real CLI/--batch functionality (see
  chooseHeadlessPlatform() below) that needs its printf/fprintf output to actually reach
  a terminal when launched from one. Attaching to the launching console (if any) and
  redirecting the standard streams to it is the standard fix for that combination; it's a
  no-op that fails silently when there's no parent console (i.e. launched from Explorer).
*/
static void attachParentConsoleIfAny()
{
  if(AttachConsole(ATTACH_PARENT_PROCESS))
    {
      freopen("CONOUT$","w",stdout);
      freopen("CONOUT$","w",stderr);
      freopen("CONIN$","r",stdin);
    }
}
#endif

/*!
  Options that print something or run without a window must not need a display: choose Qt's offscreen platform
  for them (before QApplication is created) unless the user picked a platform.
*/
static void chooseHeadlessPlatform(int argc,char **argv)
{
  if(!qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) return;
  for(int i=1;i<argc;i++)
    {
      QString a=QString::fromLocal8Bit(argv[i]);
      if(a=="-b" || a=="--batch" || a=="-h" || a=="--help" || a=="-v" || a=="--version" || a=="--list-modes" || a=="--listen" || a=="--list-devices" || a=="--audio-info" || a=="--install" || a=="--uninstall" || a=="--encode" || a.startsWith("--encode=")
         || a=="--denoise" || a.startsWith("--denoise=") || a=="--download-scunet" || a=="--render-template" || a.startsWith("--render-template=") || a=="--convert-template" || a.startsWith("--convert-template="))
        {
          qputenv("QT_QPA_PLATFORM","offscreen");
          return;
        }
    }
}

/*!
  The sound card inputs, one per line, the one used when none is chosen marked with a tab and "(default)". These are the
  names --device accepts (and Configure > Sound stores).
*/
static void printInputDevices(FILE *out)
{
  QStringList inputs,outputs;
  getCardList(inputs,outputs);
  const QString def=QMediaDevices::defaultAudioInput().description();
  for(const QString &d:inputs)
    fprintf(out,"%s%s\n",d.toLocal8Bit().constData(),d==def ? "\t(default)" : "");
}

/*!
  --device: the input whose description is `wanted` (ignoring case), or else the only one that contains it. On failure
  the reason and the available inputs go to stderr.
*/
static bool findInputDevice(const QString &wanted,QString &description)
{
  QStringList inputs,outputs;
  getCardList(inputs,outputs);
  QStringList partial;
  for(const QString &d:inputs)
    {
      if(d.compare(wanted,Qt::CaseInsensitive)==0)
        {
          description=d;
          return true;
        }
      if(d.contains(wanted,Qt::CaseInsensitive)) partial<<d;
    }
  if(partial.size()==1)
    {
      description=partial.first();
      return true;
    }
  fprintf(stderr,partial.isEmpty() ? "--device: no sound input \"%s\". The inputs are:\n" : "--device: \"%s\" matches more than one sound input. The inputs are:\n",
          wanted.toLocal8Bit().constData());
  printInputDevices(stderr);
  return false;
}

static bool platformThemeAvailable(const QString &name)
{
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
  QStringList dirs=qEnvironmentVariable("QT_PLUGIN_PATH").split(':',Qt::SkipEmptyParts);
  dirs<<QLibraryInfo::path(QLibraryInfo::PluginsPath);
  for(const QString &d:dirs)
    for(const QFileInfo &fi:QDir(d+"/platformthemes").entryInfoList({"*.so"},QDir::Files))
      {
        // metadata only: the plugin itself is not loaded
        const QJsonArray keys=QPluginLoader(fi.absoluteFilePath()).metaData().value("MetaData").toObject().value("Keys").toArray();
        for(const QJsonValue &k:keys)
          if(k.toString().compare(name,Qt::CaseInsensitive)==0) return true;
      }
#else
  Q_UNUSED(name)
#endif
  return false;
}

/*!
  Use the desktop's own file dialogs through xdg-desktop-portal. The AppImage bundles Qt without a GTK/KDE platform
  theme (so it would show Qt's own dialog), and an unpackaged build only gets a native one if the distro's Qt happens to
  ship a matching theme. Qt's xdgdesktopportal theme works everywhere without GTK/KDE libraries. It is opted into only
  when the user has not chosen a loadable theme (a named one that has no plugin here, e.g. kde inside the AppImage, is replaced), we are not headless or in Flatpak (which already uses it), and the portal is
  actually on the session bus: a missing portal would otherwise stop the dialog from appearing at all. Must run before
  QApplication is constructed.
*/
static void preferPortalTheme()
{
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
  if(qEnvironmentVariableIsSet("FLATPAK_ID") || qgetenv("QT_QPA_PLATFORM")=="offscreen") return;
  if(qEnvironmentVariableIsSet("QT_QPA_PLATFORMTHEME"))
    {
      // a desktop session names its own theme (kde, gtk3, qt6ct, ...); honour it only if that plugin can be loaded.
      // The AppImage bundles none of them, so there it would silently fall back to bare Fusion with no native dialogs.
      for(const QString &n:qEnvironmentVariable("QT_QPA_PLATFORMTHEME").split(':',Qt::SkipEmptyParts))
        if(platformThemeAvailable(n)) return;
    }
  QDBusConnection bus=QDBusConnection::sessionBus();
  if(!bus.isConnected() || !bus.interface()) return;
  const QString portal=QStringLiteral("org.freedesktop.portal.Desktop");
  // the portal is normally bus-activated, so it need not be running yet
  if(bus.interface()->isServiceRegistered(portal).value() ||
     bus.interface()->activatableServiceNames().value().contains(portal))
    qputenv("QT_QPA_PLATFORMTHEME","xdgdesktopportal");
#endif
}

/*!
  Qt's xdgdesktopportal theme (and bare Fusion with no theme) reports the desktop's light/dark preference but does not
  refresh the widget palette from it, so the app stayed light on a dark desktop. Build the palette from Fusion itself,
  which follows the current colour scheme, and rebuild it when the scheme changes. A light palette is near-white, which
  hides text boxes and unchecked checkboxes, so its window and button colours are darkened (Fusion paints tab pages with
  the button colour) to make the white fields and indicator boxes stand out. Real platform themes (kde, gtk3, qt6ct, ...)
  and non-Fusion styles are left alone.
*/
static void applySchemeAwareFusionPalette()
{
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
  const QString theme=qEnvironmentVariable("QT_QPA_PLATFORMTHEME");
  if(!theme.isEmpty() && theme!="xdgdesktopportal") return;
  if(QApplication::style()->name().compare("fusion",Qt::CaseInsensitive)!=0) return;
  static const auto apply=[]
    {
      QPalette pal=QApplication::style()->standardPalette();
      if(pal.color(QPalette::Window).lightness()>=200)
        {
          pal.setColor(QPalette::Window,QColor(0xe6,0xe6,0xe6));
          pal.setColor(QPalette::Button,QColor(0xdc,0xdc,0xdc));
          pal.setColor(QPalette::Base,Qt::white);
        }
      QApplication::setPalette(pal);
    };
  apply();
  QObject::connect(QGuiApplication::styleHints(),&QStyleHints::colorSchemeChanged,qApp,[]{apply();});
#endif
}

/*!
  --download-scunet: install the SCUNet module (#236) when it is missing. Blocks on a local event loop until the download is done;
  prints the progress to stderr. Returns true when the module is installed afterwards (or was already).
*/
static bool downloadScunetModule()
{
  if(scunetModule::isInstalled())
    {
      printf("The SCUNet module is already installed (version %s) in %s\n",qPrintable(scunetModule::installedVersion()),qPrintable(scunetModule::installDir()));
      return true;
    }
  scunetModule::Downloader dl;
  QEventLoop loop;
  bool ok=false;
  QString error;
  int lastPercent=-1;
  QObject::connect(&dl,&scunetModule::Downloader::progress,&dl,[&](qint64 done,qint64 total)
    {
      if(total<=0) return;
      const int percent=(int)(done*100/total);
      if(percent/10==lastPercent/10) return;      // every ten percent is enough for a log
      lastPercent=percent;
      fprintf(stderr,"Downloading the SCUNet module: %d%%\n",percent);
    });
  QObject::connect(&dl,&scunetModule::Downloader::finished,&loop,[&](bool done,const QString &why)
    {
      ok=done; error=why;
      loop.quit();
    });
  dl.start();
  if(dl.running()) loop.exec();
  if(!ok)
    {
      fprintf(stderr,"Cannot download the SCUNet module: %s\n",qPrintable(error));
      return false;
    }
  printf("The SCUNet module (version %s) is installed in %s\n",qPrintable(scunetModule::installedVersion()),qPrintable(scunetModule::installDir()));
  return true;
}

/*!
  --denoise: clean up the noise of received pictures (issue #218) without starting the receiver or showing a window. Each picture
  <dir>/<name>.<ext> is written as <name>_clean.<ext> next to it, or in outDir; the picture itself is never changed.
  quality: "" = the saved Quality setting of the Receive tab, "fast", "high" (SCUNet) or "both": the fast chain makes <name>_clean and
  SCUNet <name>_clean_scunet. Exit code 0: all done, 2: a file could not be read or written, or SCUNet was asked for (high, both) and is not installed or failed.
*/
static int denoiseCommand(const QStringList &files,const QString &outDir,const QString &quality)
{
  int rc=0;
  const QString q=quality.toLower();
  if(!q.isEmpty() && q!="fast" && q!="high" && q!="both")
    {
      fprintf(stderr,"--denoise-quality: fast, high or both (not \"%s\"). Try --help.\n",qPrintable(quality));
      return fileDecoder::EXIT_BADFILE;
    }
  // the runs to make: the mode (0 fast, 1 SCUNet) and the suffix of the file name
  struct Run {int mode; QString suffix;};
  QList<Run> runs;
  if(q=="both") runs << Run{0,"_clean"} << Run{1,"_clean_scunet"};
  else if(q=="fast") runs << Run{0,"_clean"};
  else if(q=="high") runs << Run{1,"_clean"};
  else runs << Run{noiseReduce::qualityMode(),"_clean"};
  const bool strict=(q=="high" || q=="both");   // asked for on the command line: no quiet fall back to the fast chain (the saved setting keeps it)
  if(strict && !scunetModule::isInstalled())
    {
      fprintf(stderr,"The SCUNet module is not installed. Use --download-scunet to download it (%s).\n",qPrintable(scunetModule::installDir()));
      return fileDecoder::EXIT_BADFILE;
    }
  if(!outDir.isEmpty()) QDir().mkpath(outDir);
  for(const QString &f:files)
    {
      const QFileInfo fi(f);
      const QString base=fi.completeBaseName();
      if(base.endsWith("_clean") || base.endsWith("_clean_scunet"))
        {
          fprintf(stderr,"%s: already a cleaned copy, not cleaned again\n",qPrintable(f));
          rc=fileDecoder::EXIT_BADFILE;
          continue;
        }
      for(const Run &r:runs)
        {
          const QString name=base+r.suffix+(fi.suffix().isEmpty()?QString():"."+fi.suffix());
          QString out=(outDir.isEmpty() ? (fi.path().isEmpty() ? QString(".") : fi.path()) : outDir)+"/"+name;
          noiseReduce::setQualityMode(r.mode);
          const QString err=noiseReduce::cleanFile(f,out);
          if(err.isEmpty() && r.mode==1 && !noiseReduce::lastHighQualityError().isEmpty())
            {
              // clean() fell back to the fast chain: the file exists, but it is not what was asked for
              fprintf(stderr,"%s: SCUNet failed (%s), the fast chain made %s\n",qPrintable(f),qPrintable(noiseReduce::lastHighQualityError()),qPrintable(out));
              if(strict) rc=fileDecoder::EXIT_BADFILE;
            }
          else if(err.isEmpty()) printf("%s -> %s%s\n",qPrintable(f),qPrintable(out),r.mode==1?" (SCUNet)":"");
          else
            {
              fprintf(stderr,"%s: %s\n",qPrintable(f),qPrintable(err));
              rc=fileDecoder::EXIT_BADFILE;
            }
        }
    }
  return rc;
}

/*!
  --render-template / --convert-template: work with a template file without starting the receiver or showing a window.
  Convert writes the native .qtempl (also the way to migrate a legacy .templ); render lays the template over a picture
  exactly as the transmit path does and saves the result as a PNG.
*/
static int templateCommand(const QString &file,bool convert,const QString &outFile,const QString &baseFile,
                           const QString &replayFile,const QString &sizeText,const QStringList &vars)
{
  tpl::LoadResult lr=tpl::loadFile(file);
  if(!lr.ok)
    {
      fprintf(stderr,"%s: %s\n",qPrintable(file),qPrintable(lr.error));
      return fileDecoder::EXIT_BADFILE;
    }
  for(const QString &w:lr.warnings) fprintf(stderr,"warning: %s\n",qPrintable(w));
  const QFileInfo fi(file);
  if(convert)
    {
      const QString out=outFile.isEmpty() ? fi.absolutePath()+"/"+fi.completeBaseName()+"."+tpl::nativeExtension : outFile;
      QString err;
      if(!tpl::saveFile(out,lr.doc,&err))
        {
          fprintf(stderr,"cannot write %s: %s\n",qPrintable(out),qPrintable(err));
          return 1;
        }
      printf("wrote %s\n",qPrintable(out));
      return 0;
    }
  QImage base;
  if(!baseFile.isEmpty() && !loadImageAutoRotate(base,baseFile))
    {
      fprintf(stderr,"cannot read the picture %s\n",qPrintable(baseFile));
      return fileDecoder::EXIT_BADFILE;
    }
  QSize size=base.isNull() ? QSize(qRound(lr.doc.canvas.width()),qRound(lr.doc.canvas.height())) : base.size();
  if(!sizeText.isEmpty())
    {
      const QStringList wh=sizeText.toLower().split('x');
      bool okw=false,okh=false;
      const int w=wh.value(0).toInt(&okw),h=wh.value(1).toInt(&okh);
      if(wh.size()!=2 || !okw || !okh || w<1 || h<1 || w>8192 || h>8192)
        {
          fprintf(stderr,"--template-size needs WIDTHxHEIGHT (1 to 8192), for example 320x256\n");
          return fileDecoder::EXIT_BADFILE;
        }
      size=QSize(w,h);
    }
  if(base.isNull())
    {
      base=QImage(size,QImage::Format_ARGB32);
      base.fill(QColor(128,128,128));
    }
  else if(base.size()!=size)
    {
      base=base.scaled(size,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
    }
  tpl::RenderOptions opt;
  for(const QString &v:vars)
    {
      const int eq=v.indexOf('=');
      if(eq!=1)
        {
          fprintf(stderr,"--template-var needs a single letter, '=' and a value, for example c=W1AW\n");
          return fileDecoder::EXIT_BADFILE;
        }
      opt.vars.insert(v.at(0),v.mid(2));
    }
  if(!replayFile.isEmpty() && !loadImageAutoRotate(opt.replay,replayFile))
    {
      fprintf(stderr,"cannot read the replay picture %s\n",qPrintable(replayFile));
      return fileDecoder::EXIT_BADFILE;
    }
  const QString out=outFile.isEmpty() ? fi.absoluteFilePath()+".png" : outFile;
  if(!tpl::overlay(lr.doc,base,opt).save(out))
    {
      fprintf(stderr,"cannot write %s\n",qPrintable(out));
      return 1;
    }
  printf("wrote %s\n",qPrintable(out));
  return 0;
}

#ifdef Q_OS_ANDROID
#include "openwith.h"
#include "applog.h"
#endif

int main( int argc, char ** argv )
{

  int result;
  QTimer tm;
  tm.setSingleShot(true);

#ifdef Q_OS_WIN
  attachParentConsoleIfAny();
#endif
  chooseHeadlessPlatform(argc,argv);
  preferPortalTheme();
  QCoreApplication::setOrganizationName(ORGANIZATION);
  QCoreApplication::setApplicationName(APPLICATION);
  // Wayland app id / taskbar-icon match; under Flatpak the desktop file is named after the app ID
  QGuiApplication::setDesktopFileName(qEnvironmentVariableIsSet("FLATPAK_ID") ? qEnvironmentVariable("FLATPAK_ID")
                                                                              : QStringLiteral("qsstv-experimental"));
  QApplication app( argc, argv );
#ifdef Q_OS_ANDROID
  // QDir::tempPath() is $TMPDIR, else /tmp, and there is no /tmp on Android: the JPEG 2000 encoder, the DRM preview and the
  // FTP tests write there. The app's own cache folder is private and cleaned by the system when space runs short.
  if(qEnvironmentVariableIsEmpty("TMPDIR"))
    {
      const QString cache=QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
      if(!cache.isEmpty() && QDir().mkpath(cache)) qputenv("TMPDIR",cache.toLocal8Bit());
    }
  appLogStart();   // the log file of the phone (Settings > Advanced > Share log)
  platformFiles::cleanImportCache();   // copies of files picked in an earlier run
  platformFiles::cleanExportCache();   // PNG copies made for the share sheet in an earlier run
  openWith openFilter;   // "Open with QSSTV-Experimental" for an audio recording
#endif
  applySchemeAwareFusionPalette();
#ifdef Q_OS_MACOS
  // the macOS style centers every tab bar: start them at the left edge, as on the other systems (the style underneath stays)
  if(!uiMode::touch()) QApplication::setStyle(new leftTabsStyle(QApplication::style()->name()));
#endif
  if(uiMode::touch())
    {
      QApplication::setStyle(new touchStyle(QApplication::style()->name()));   // controls big enough for a finger
      applyTouchPalette();   // light or dark with the system, all of it
    }
  if(qEnvironmentVariableIsSet("QSSTV_LOG_FORMATS"))
    {
      // diagnostic: which image formats this Qt/plugin set can read, and the dialog filter built from them
      QStringList rf;
      foreach(QByteArray f,QImageReader::supportedImageFormats()) rf<<QString::fromLatin1(f);
      fprintf(stderr,"image formats readable: %s\npicture filter: %s\nLIBHEIF_PLUGIN_PATH=%s\n",
              qPrintable(rf.join(' ')),qPrintable(pictureNameFilter()),qgetenv("LIBHEIF_PLUGIN_PATH").constData());
    }

  QCommandLineParser parser;
  // QSSTV-Experimental is built upon the original QSSTV 9.5.11 by Johan Maes, ON4QZ
  // (https://www.qsl.net/o/on4qz).
  parser.setApplicationDescription("QSSTV-Experimental: receive and transmit SSTV. Recordings (WAV, MP3, FLAC, OGG, AAC) can be decoded from the command line.");
  QCommandLineOption helpOpt(QStringList() << "h" << "help","Show this help.");
  QCommandLineOption versionOpt(QStringList() << "v" << "version","Show the version.");
  QCommandLineOption decodeOpt(QStringList() << "d" << "decode","Decode the SSTV recording <file> (repeatable; bare arguments are files too). "
                               "The window opens and you watch it decode (add --drm for a DRM recording), then the sound card receiver resumes.","file");
  QCommandLineOption batchOpt(QStringList() << "b" << "batch","Headless: decode the files without a window, save every picture, print the results and exit. "
                              "Exit code 0: every file gave a picture; 1: a file gave none; 2: unusable file or bad option; 3: timeout. "
                              "Your settings are read but never written.");
  QCommandLineOption outDirOpt(QStringList() << "o" << "out-dir","With --batch or --listen: directory for the pictures, named <file>_<n>_<MODE>.png (--listen: <MODE>_<date>_<time>.png; default: current directory).","dir");
  QCommandLineOption modeOpt(QStringList() << "m" << "mode","Receive only this mode (short name as in --list-modes, e.g. PD120, JB60) instead of auto detection.","mode");
  QCommandLineOption timeoutOpt("timeout","With --batch: give up on a file after this many seconds (default: its length + 30 s). With --listen: stop after this many seconds (default: never).","seconds");
  QCommandLineOption listenOpt("listen","Headless: receive from the sound card without a window and save every picture (named <MODE>_<date>_<time>.png, UTC, in --out-dir) until Ctrl+C, SIGTERM or --timeout. "
                               "Exit code 0: stopped; 1: --timeout and no picture; 2: unusable sound input or bad option. A picture still being received is saved when you stop, if it reaches the 'Save if Complete (%)' setting of the Receive tab (see --min-complete). "
                               "Your settings are read but never written. See --device, --mode, --drm, --out-dir.");
  QCommandLineOption minCompleteOpt("min-complete","With --batch or --listen: keep an analog picture only if at least this percentage (0 to 100) of its lines was received, instead of the 'Save if Complete (%)' "
                                    "setting of the Receive tab (default 25). Applies to interrupted and poorly received pictures alike; DRM files are not affected.","percent");
  QCommandLineOption deviceOpt("device","With --listen: the sound input to receive from (default: the one in Configure > Sound). Part of the name is enough if it is unique; see --list-devices.","name");
  QCommandLineOption listDevicesOpt("list-devices","Print the sound inputs that --device accepts and exit.");
  QCommandLineOption audioInfoOpt("audio-info","Print every sound input and output Qt reports, with its backend id, default marker and channel and sample-rate range, and exit. For reporting a device that is missing from Configure > Sound.");
  QCommandLineOption encodeOpt("encode","Headless: transmit the picture <image> through the normal SSTV TX path into a wav file (see --wav-out, --mode) and exit. "
                               "Your settings are read but never written.","image");
  QCommandLineOption wavOutOpt("wav-out","With --encode: the wav file to write (default: <image>.wav).","file");
  QCommandLineOption listOpt("list-modes","Print the mode names that --mode accepts and exit.");
  QCommandLineOption renderTplOpt("render-template","Headless: lay the template <file> (.qtempl, or a legacy .templ) over a picture exactly as the transmit path does, "
                                  "save the result as a PNG and exit (see --template-base, --template-size, --template-var, --template-replay, --template-out).","file");
  QCommandLineOption convertTplOpt("convert-template","Headless: convert the template <file> (a legacy .templ or a .qtempl) to the native .qtempl format and exit (see --template-out). The original is not touched.","file");
  QCommandLineOption tplOutOpt("template-out","With --render-template: the PNG to write (default: <file>.png). With --convert-template: the .qtempl to write (default: next to the original).","file");
  QCommandLineOption tplBaseOpt("template-base","With --render-template: the picture to lay the template over (default: a gray frame the size of the template).","image");
  QCommandLineOption tplSizeOpt("template-size","With --render-template: scale the picture to WIDTHxHEIGHT first (default: the size of the picture), as the transmit mode would.","WxH");
  QCommandLineOption tplVarOpt("template-var","With --render-template: the value of a text macro, for example c=W1AW for %c (repeatable). Unknown macros expand to nothing.","x=value");
  QCommandLineOption tplReplayOpt("template-replay","With --render-template: the picture shown in the template's replay slot.","image");
  QCommandLineOption installOpt("install","AppImage only: add QSSTV-Experimental (menu entry, icons) to your desktop and exit.");
  QCommandLineOption uninstallOpt("uninstall","AppImage only: remove the menu entry and icons added by --install and exit.");
  QCommandLineOption drmOpt("drm","With --batch or --listen: receive DRM (digital SSTV) instead of analog SSTV; the received file is saved as <file>_<n>_drm.<ext> (--listen: drm_<date>_<time>.<ext>) and with --batch a "
                            "'drm-stats:' line (sync / FAC / MSC percentages, MSC flaps, FAC and MSC MER) is printed per file. With --encode: transmit the picture as DRM.");
  QCommandLineOption drmModeOpt("drm-mode","With --encode --drm: robustness mode A, B or E (default: your TX setting).","mode");
  QCommandLineOption lengthOpt("length","With --encode --mode JB31 or JB124: seconds of transmission, 10 to 240 for JB31 (31 at first) and 30 to 290 for JB124 (124 at first); your setting is the default. The longer, the better the picture.","seconds");
  QCommandLineOption drmBwOpt("drm-bw","With --encode --drm: bandwidth 2.3, 2.8 or 4.8 (kHz; 2.2 and 2.5 are accepted for 2.3 and 2.8). 4.8 is a wide VHF/UHF extension that older versions cannot receive.","kHz");
  QCommandLineOption drmQamOpt("drm-qam","With --encode --drm: 4, 16 or 64.","qam");
  QCommandLineOption drmProtOpt("drm-prot","With --encode --drm: protection high or low.","level");
  QCommandLineOption drmIlvOpt("drm-interleave","With --encode --drm: short or long.","type");
  QCommandLineOption drmRsOpt("drm-rs","With --encode --drm: Reed-Solomon 0 (none) to 4.","n");
  QCommandLineOption drmSizeOpt("drm-size","With --encode --drm: compress the picture to about this many bytes (default: the Quality and Resolution settings of the Transmit tab).","bytes");
  QCommandLineOption drmEncOpt("drm-encoding","With --encode --drm: picture codec jpeg2000 or avif (default: your TX setting).","codec");
  QCommandLineOption denoiseOpt("denoise","Headless: reduce the noise of the picture <image> (repeatable) and save the result as <name>_clean.<ext> next to it, or in --out-dir; the picture itself is not changed. "
                                "Exit code 0: done; 2: a picture could not be read or written.","image");
  QCommandLineOption denoiseQualityOpt("denoise-quality","With --denoise: fast (the built-in chain), high (SCUNet, see --download-scunet) or both (<name>_clean from the fast chain and <name>_clean_scunet from SCUNet). "
                                       "Default: the Quality setting of the Receive tab.","mode");
  QCommandLineOption downloadScunetOpt("download-scunet","Headless: download and install the SCUNet module (for High Quality noise reduction) unless it is installed. Can be combined with --denoise, which then runs after it.");
  QCommandLineOption cleanCopyOpt("clean-copy","With --batch or --listen: next to every analog picture also save the noise-reduced copy <name>_clean.png.");
  QCommandLineOption confidenceOpt("confidence","With --batch or --listen: also save the confidence map of every analog picture, .confidence/<name>.png in the output directory.");
  QCommandLineOption rxGainOpt("rx-gain","With --batch: test aid, amplify the recording by <dB> (negative to attenuate) before the receiver.","dB");
  QCommandLineOption rxNoiseOpt("rx-noise","With --batch: test aid, add white noise of this RMS level in dB full scale (e.g. -40) to the recording.","dBFS");
  parser.addOptions(QList<QCommandLineOption>() << lengthOpt << denoiseOpt << denoiseQualityOpt << downloadScunetOpt << cleanCopyOpt << confidenceOpt << drmOpt << drmModeOpt << drmBwOpt << drmQamOpt << drmProtOpt << drmIlvOpt << drmRsOpt << drmSizeOpt << drmEncOpt << rxGainOpt << rxNoiseOpt << helpOpt << versionOpt << decodeOpt << batchOpt << outDirOpt << modeOpt << timeoutOpt << listenOpt << deviceOpt << listDevicesOpt << audioInfoOpt << minCompleteOpt << encodeOpt << wavOutOpt << listOpt << renderTplOpt << convertTplOpt << tplOutOpt << tplBaseOpt << tplSizeOpt << tplVarOpt << tplReplayOpt << installOpt << uninstallOpt);
  parser.addPositionalArgument("file","SSTV recordings to decode (same as --decode).","[file ...]");
  if(!parser.parse(app.arguments()))
    {
      fprintf(stderr,"%s\nTry --help.\n",parser.errorText().toLocal8Bit().constData());
      return fileDecoder::EXIT_BADFILE;
    }
  if(parser.isSet(helpOpt))
    {
      fputs(parser.helpText().toLocal8Bit().constData(),stdout);
      return 0;
    }
  if(parser.isSet(versionOpt))
    {
      printf("%s\n",qsstvVersion.toLocal8Bit().constData());
      return 0;
    }
  if(parser.isSet(installOpt) || parser.isSet(uninstallOpt))
    {
      QString msg;
      if(!appImageIntegration::available())
        {
          fprintf(stderr,"--install and --uninstall only work when running as an AppImage.\n");
          return fileDecoder::EXIT_BADFILE;
        }
      bool ok=parser.isSet(installOpt) ? appImageIntegration::install(msg) : appImageIntegration::uninstall(msg);
      fprintf(ok ? stdout : stderr,"%s\n",msg.toLocal8Bit().constData());
      return ok ? 0 : 1;
    }
  if(parser.isSet(listOpt))
    {
      for(int i=0;i<NUMSSTVMODES;i++) printf("%s\t%s\n",getSSTVModeNameShort((esstvMode)i).toLatin1().constData(),getSSTVModeNameLong((esstvMode)i).toLatin1().constData());
      return 0;
    }
  if(parser.isSet(listDevicesOpt))
    {
      printInputDevices(stdout);
      return 0;
    }
  if(parser.isSet(audioInfoOpt))
    {
      printf("Qt %s, QT_AUDIO_BACKEND=%s\n",qVersion(),qEnvironmentVariable("QT_AUDIO_BACKEND","(not set)").toLocal8Bit().constData());
      for(const QString &line:describeAudioDevices()) printf("%s\n",line.toLocal8Bit().constData());
      return 0;
    }
  if(parser.isSet(downloadScunetOpt) && !downloadScunetModule()) return fileDecoder::EXIT_BADFILE;
  if(parser.isSet(denoiseQualityOpt) && !parser.isSet(denoiseOpt))
    {
      fprintf(stderr,"--denoise-quality only goes with --denoise. Try --help.\n");
      return fileDecoder::EXIT_BADFILE;
    }
  if(parser.isSet(denoiseOpt)) return denoiseCommand(parser.values(denoiseOpt),parser.value(outDirOpt),parser.value(denoiseQualityOpt));
  if(parser.isSet(downloadScunetOpt)) return 0;
  if(parser.isSet(renderTplOpt) || parser.isSet(convertTplOpt))
    {
      const bool convert=parser.isSet(convertTplOpt);
      return templateCommand(parser.value(convert ? convertTplOpt : renderTplOpt),convert,parser.value(tplOutOpt),parser.value(tplBaseOpt),
                             parser.value(tplReplayOpt),parser.value(tplSizeOpt),parser.values(tplVarOpt));
    }
  QStringList files=parser.values(decodeOpt)+parser.positionalArguments();
  const bool listen=parser.isSet(listenOpt);
  const bool batch=parser.isSet(batchOpt) || listen;   // --listen is headless as well
  if(listen && (!files.isEmpty() || parser.isSet(encodeOpt)))
    {
      fprintf(stderr,"--listen receives from the sound card: it cannot be combined with files or --encode. Try --help.\n");
      return fileDecoder::EXIT_BADFILE;
    }
  if(batch && !listen && files.isEmpty())
    {
      fprintf(stderr,"--batch needs at least one file to decode (or use --listen). Try --help.\n");
      return fileDecoder::EXIT_BADFILE;
    }
  QString wantedDevice;
  if(parser.isSet(deviceOpt))
    {
      if(!listen)
        {
          fprintf(stderr,"--device only goes with --listen. Try --help.\n");
          return fileDecoder::EXIT_BADFILE;
        }
      if(!findInputDevice(parser.value(deviceOpt),wantedDevice)) return fileDecoder::EXIT_BADFILE;
    }
  if(parser.isSet(cleanCopyOpt) && !batch)
    {
      fprintf(stderr,"--clean-copy only goes with --batch or --listen. Try --help.\n");
      return fileDecoder::EXIT_BADFILE;
    }
  if(parser.isSet(confidenceOpt) && !batch)
    {
      fprintf(stderr,"--confidence only goes with --batch or --listen. Try --help.\n");
      return fileDecoder::EXIT_BADFILE;
    }
  int minComplete=-1;   // -1: the saved setting
  if(parser.isSet(minCompleteOpt))
    {
      bool ok=false;
      minComplete=parser.value(minCompleteOpt).toInt(&ok);
      if(!ok || minComplete<0 || minComplete>100)
        {
          fprintf(stderr,"--min-complete needs a percentage from 0 to 100\n");
          return fileDecoder::EXIT_BADFILE;
        }
      if(!batch)
        {
          fprintf(stderr,"--min-complete only goes with --batch or --listen. Try --help.\n");
          return fileDecoder::EXIT_BADFILE;
        }
    }
  bool timeoutOk=true;
  int timeoutSeconds=parser.isSet(timeoutOpt) ? parser.value(timeoutOpt).toInt(&timeoutOk) : 0;
  if(!timeoutOk || timeoutSeconds<0)
    {
      fprintf(stderr,"--timeout needs a number of seconds\n");
      return fileDecoder::EXIT_BADFILE;
    }
  const bool encode=parser.isSet(encodeOpt);
  bool gainOk=true,noiseOk=true;
  if(parser.isSet(rxGainOpt)) soundBase::fileGainDb=parser.value(rxGainOpt).toDouble(&gainOk);
  if(parser.isSet(rxNoiseOpt)) soundBase::fileNoiseDbfs=parser.value(rxNoiseOpt).toDouble(&noiseOk);
  if(!gainOk || !noiseOk)
    {
      fprintf(stderr,"--rx-gain and --rx-noise need a number (dB)\n");
      return fileDecoder::EXIT_BADFILE;
    }
  // DRM transmit parameters: indices of the TX combo boxes (see txwidget.ui); unset ones keep the user's setting
  struct {const QCommandLineOption *opt; const char *name; QStringList values; int drmTxParams::*field;} drmChoices[]=
    {
      {&drmModeOpt,"--drm-mode",{"A","B","E"},&drmTxParams::robMode},
      {&drmBwOpt,"--drm-bw",{"2.3","2.8","4.8"},&drmTxParams::bandwith},
      {&drmQamOpt,"--drm-qam",{"4","16","64"},&drmTxParams::qam},
      {&drmProtOpt,"--drm-prot",{"high","low"},&drmTxParams::protection},
      {&drmIlvOpt,"--drm-interleave",{"short","long"},&drmTxParams::interleaver},
      {&drmRsOpt,"--drm-rs",{"0","1","2","3","4"},&drmTxParams::reedSolomon},
    };
  QList<QPair<int drmTxParams::*,int> > drmSet;
  for(const auto &ch : drmChoices)
    {
      if(!parser.isSet(*ch.opt)) continue;
      QString val=parser.value(*ch.opt);
      if(ch.opt==&drmBwOpt)   // the old nominal labels of the two narrow bandwidths
        {
          if(val=="2.2") val="2.3";
          else if(val=="2.5") val="2.8";
        }
      int idx=ch.values.indexOf(QRegularExpression(QString("^%1$").arg(QRegularExpression::escape(val)),QRegularExpression::CaseInsensitiveOption));
      if(idx<0)
        {
          fprintf(stderr,"%s must be one of: %s\n",ch.name,ch.values.join(", ").toLocal8Bit().constData());
          return fileDecoder::EXIT_BADFILE;
        }
      drmSet.append(qMakePair(ch.field,idx));
    }

  int drmEncoding=-1;   // -1: keep the user's setting
  if(parser.isSet(drmEncOpt))
    {
      QString e=parser.value(drmEncOpt).toLower();
      if(e=="jpeg2000" || e=="jp2") drmEncoding=0;
      else if(e=="avif") drmEncoding=1;
      else
        {
          fprintf(stderr,"--drm-encoding must be one of: jpeg2000, avif\n");
          return fileDecoder::EXIT_BADFILE;
        }
    }

  QPixmap pixmap(":/icons/qsstvsplash.png");
  QSplashScreen splash(pixmap,Qt::WindowStaysOnTopHint);

  splashPtr=&splash;
#ifdef Q_OS_ANDROID
  splashPtr=nullptr;   // the start-up screen is the system's and Qt's (res/drawable/splash.xml): no window of ours, no two seconds of waiting
#endif
  QElapsedTimer splashTime;
  bool splashShown=false;
#if defined(QT_NO_DEBUG) && !defined(Q_OS_ANDROID)
  if(!batch)
    {
      splash.show();
      splashShown=true;
    }
#endif
  splashTime.start();
  splashMessage("Version "+MAJORVERSION+MINORVERSION);
  tm.start(100);
  globalInit();
  mainWindowPtr=new mainWindow;
  mainWindowPtr->setWindowIcon(QPixmap(":/icons/qsstv.png"));
  if(encode) mainWindowPtr->setHeadlessEncode(true);   // before init(): no tab is saved, no first-run question is armed
  if(listen)
    {
      // the window's constructor has read the settings: from here on only this run's choices (never written back)
      soundRoutingInput=soundBase::SNDINCARD;   // not a saved "input from file" / "record to file"
      if(!wantedDevice.isEmpty())
        {
          inputAudioDevice=wantedDevice;
          const double wantedClock=deviceClock(true,wantedDevice);   // the clock measured for that device (issue #194)
          rxClock=wantedClock>0 ? wantedClock : BASESAMPLERATE;
        }
      QStringList inputs,outputs;
      getCardList(inputs,outputs);
      // a saved device that is gone falls back to the default input (soundQtMultimedia::init)
      const QString opened=inputs.contains(inputAudioDevice) ? inputAudioDevice : QMediaDevices::defaultAudioInput().description();
      fileDecoderPtr->setListen(parser.value(outDirOpt),timeoutSeconds,opened);
    }
  else if(batch) fileDecoderPtr->setBatch(parser.value(outDirOpt),timeoutSeconds);
  fileDecoderPtr->setCleanCopy(parser.isSet(cleanCopyOpt));
  fileDecoderPtr->setConfidence(parser.isSet(confidenceOpt));
  if(!encode)
    {
      fileDecoderPtr->setDrm(parser.isSet(drmOpt));
      fileDecoderPtr->setVerbose(!files.isEmpty());
    }
  while(1)
  {
    app.processEvents();
    if(!tm.isActive()) break;
   }
  mainWindowPtr->init(); // this must follow show() because window has to be drawn first to determine fftframe window size
  mainWindowPtr->hide();
  if(minComplete>=0) rxWidgetPtr->setMinCompletion(minComplete);   // after init(): that is where the saved value is read
  if(listen && !soundIOPtr->driverOK())
    {
      fprintf(stderr,"cannot receive from the sound card: %s\n",soundIOPtr->getLastError().toLocal8Bit().constData());
      mainWindowPtr->shutdown(false);
      globalEnd();
      return fileDecoder::EXIT_BADFILE;
    }
  tm.start(100);
  while(1)
  {
    app.processEvents();
    if(!tm.isActive()) break;
   }
  // The splash stays up for at least 2 seconds so the logo is readable. The main window is not shown
  // until the splash closes, so it can never cover the splash (Wayland ignores WindowStaysOnTopHint).
  const int splashMinMs=2000;
  auto holdSplash=[&]()
  {
    if(!splashShown) return;
    splashMessage("Finished Starting");
    while(splashTime.elapsed()<splashMinMs)
      {
        app.processEvents(QEventLoop::AllEvents,50);
        QThread::msleep(10);
      }
  };
  if(encode)
    {
      // no main window is shown in encode mode
      holdSplash();
      splash.finish(mainWindowPtr);
    }
  if(parser.isSet(modeOpt) && !(encode && parser.isSet(drmOpt)) && !rxWidgetPtr->setRxModeByName(parser.value(modeOpt)))
    {
      fprintf(stderr,"unknown mode \"%s\" (see --list-modes)\n",parser.value(modeOpt).toLocal8Bit().constData());
      mainWindowPtr->shutdown(false);
      globalEnd();
      return fileDecoder::EXIT_BADFILE;
    }
  if(encode && parser.isSet(drmOpt))
    {
      // --encode --drm: send the picture through the normal DRM TX path into a wav file
      QImage img;
      loadImageAutoRotate(img,parser.value(encodeOpt));   // like the Transmit tab: a photo's EXIF/HEIF orientation is applied
      if(img.isNull())
        {
          fprintf(stderr,"--encode needs a readable image\n");
          mainWindowPtr->shutdown(false);
          globalEnd();
          return fileDecoder::EXIT_BADFILE;
        }
      mainWindowPtr->switchMode(TRXDRM);   // the window's own switch, so the tabs and both widgets follow
      drmTxParams prm=drmParams;
      for(const auto &s : drmSet) prm.*(s.first)=s.second;
      soundBase::txFileName=parser.isSet(wavOutOpt) ? parser.value(wavOutOpt) : parser.value(encodeOpt)+".wav";
      bool encodeFailed=false;   // calibrationTxFailed() comes before calibrationTxFinished()
      QObject::connect(txWidgetPtr,&txWidget::calibrationTxFailed,&app,[&encodeFailed](const QString &why)
      {
        fprintf(stderr,"--encode: %s\n",qPrintable(why));
        encodeFailed=true;
      });
      QObject::connect(txWidgetPtr,&txWidget::calibrationTxFinished,&app,[&app,&encodeFailed]()
      {
        app.exit(encodeFailed ? fileDecoder::EXIT_BADFILE : 0);
      },Qt::QueuedConnection);
      QTimer::singleShot(1800000,&app,[&app](){fprintf(stderr,"--encode timed out\n");app.exit(3);});
      mainWindowPtr->startRunning(false);   // no sound card receiver: the transmitter writes a file
      if(!txWidgetPtr->sendDrmTestImage(prm,img,parser.value(drmSizeOpt).toUInt(),drmEncoding))
        {
          fprintf(stderr,"--encode: could not start the transmission\n");
          mainWindowPtr->shutdown(false);
          globalEnd();
          return fileDecoder::EXIT_BADFILE;
        }
      result=app.exec();
      mainWindowPtr->shutdown(false);
      globalEnd();
      if(!encodeFailed) fprintf(stderr,"wrote %s\n",qPrintable(soundBase::txFileName));
      return result;
    }
  if(encode)
    {
      // --encode: send the picture through the normal TX path (the calibration transmit helper) into a wav file
      esstvMode txMode=NOTVALID;
      for(int i=0;i<NUMSSTVMODES;i++)
        {
          if(getSSTVModeNameShort((esstvMode)i).compare(parser.value(modeOpt),Qt::CaseInsensitive)==0) txMode=(esstvMode)i;
        }
      QImage img;
      loadImageAutoRotate(img,parser.value(encodeOpt));   // like the Transmit tab: a photo's EXIF/HEIF orientation is applied
      if(parser.isSet(lengthOpt) && isOfdmMode(txMode))
        {
          bool lengthOk=false;
          const int len=parser.value(lengthOpt).toInt(&lengthOk);
          const sOfdmLength limits=ofdmLengthLimits(txMode);
          if(!lengthOk || len<limits.min || len>limits.max)
            {
              fprintf(stderr,"--length needs a number of seconds from %d to %d for %s\n",limits.min,limits.max,getSSTVModeNameShort(txMode).toLatin1().constData());
              mainWindowPtr->shutdown(false);
              globalEnd();
              return fileDecoder::EXIT_BADFILE;
            }
          setOfdmSecondsOf(txMode,len);
        }
      if(txMode==NOTVALID || img.isNull())
        {
          fprintf(stderr,"--encode needs a readable image and a valid --mode (see --list-modes)\n");
          mainWindowPtr->shutdown(false);
          globalEnd();
          return fileDecoder::EXIT_BADFILE;
        }
      soundBase::txFileName=parser.isSet(wavOutOpt) ? parser.value(wavOutOpt) : parser.value(encodeOpt)+".wav";
      // only leave the event loop here: slotStop() emits this and then still calls startRX(), which needs the worker
      // threads, so they are shut down after exec() has returned
      bool encodeFailed=false;   // calibrationTxFailed() comes before calibrationTxFinished()
      QObject::connect(txWidgetPtr,&txWidget::calibrationTxFailed,&app,[&encodeFailed](const QString &why)
      {
        fprintf(stderr,"--encode: %s\n",qPrintable(why));
        encodeFailed=true;
      });
      QObject::connect(txWidgetPtr,&txWidget::calibrationTxFinished,&app,[&app,&encodeFailed]()
      {
        app.exit(encodeFailed ? fileDecoder::EXIT_BADFILE : 0);
      },Qt::QueuedConnection);
      QTimer::singleShot(900000,&app,[&app](){fprintf(stderr,"--encode timed out\n");app.exit(3);});
      if(transmissionModeIndex!=TRXSSTV) mainWindowPtr->switchMode(TRXSSTV);   // the saved tab may be DRM
      mainWindowPtr->startRunning(true);
      if(!txWidgetPtr->sendCalibrationImage(txMode,img))
        {
          fprintf(stderr,"--encode: could not start the transmission\n");
          mainWindowPtr->shutdown(false);
          globalEnd();
          return fileDecoder::EXIT_BADFILE;
        }
      result=app.exec();
      mainWindowPtr->shutdown(false);
      globalEnd();
      if(!encodeFailed) fprintf(stderr,"wrote %s\n",qPrintable(soundBase::txFileName));
      return result;
    }
  if(batch)
    {
      // queued: finished() may already be emitted by decodeFiles() (every file unusable), before exec() runs
      QObject::connect(fileDecoderPtr,&fileDecoder::finished,&app,[&app](int code)
      {
        mainWindowPtr->shutdown(false);   // no settings written, no FTP notices
        app.exit(code);
      },Qt::QueuedConnection);
    }
  else
    {
      holdSplash();
      if(uiMode::qml())
        {
          qmlUi::show();   // the Qt Quick screens are the program's window; mainWindow stays hidden and holds the state
          splash.close();
        }
      else
        {
          mainWindowPtr->show();
          splash.finish(mainWindowPtr);
        }
    }
  mainWindowPtr->startRunning(files.isEmpty() && !listen);   // decoding files replaces the sound card receiver until it is done
#ifdef Q_OS_ANDROID
  openFilter.windowIsUp();
#endif
  if(listen) fileDecoderPtr->startListening();   // starts the receiver itself, once the mode is set
  else if(!files.isEmpty()) fileDecoderPtr->decodeFiles(files);
  result=app.exec();
  globalEnd();
  return result;
}
