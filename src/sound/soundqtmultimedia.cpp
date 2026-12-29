#include "soundqtmultimedia.h"
#include "configparams.h" // inputAudioDevice/outputAudioDevice (via soundconfig.h)
#ifdef Q_OS_ANDROID
#include "androidaudio.h"
#endif

#include <QElapsedTimer>
#include <QMediaDevices>
#include <QAudioDevice>
#include <QAudioFormat>

// The persisted inputAudioDevice/outputAudioDevice strings (config/soundconfig.cpp) are
// QAudioDevice::description() text, matching the combo box's plain display text via the
// existing generic getValue/setValue(QString&, QComboBox*) helpers (supportfunctions.cpp)
// -- no bespoke lookup code needed there. "default" (soundconfig.cpp's own default
// QSettings value, predating this backend) and an empty/no-longer-present device both
// fall back to the platform default, which is a strictly better failure mode than the
// old ALSA backend's hard failure on an invalid saved device name.
static QAudioDevice findAudioDevice(const QString &saved, const QList<QAudioDevice> &devices,
                                     const QAudioDevice &fallback, const QString &kind)
{
  if(saved.isEmpty() || saved=="default") return fallback;
  for(const QAudioDevice &d : devices)
    if(d.description()==saved) return d;
  addToLog(QString("The saved sound %1 \"%2\" is not in the device list; using the default \"%3\"")
           .arg(kind,saved,fallback.description()),LOGSOUND);
  return fallback;
}

// QAudioSource/QAudioSink report failures via error() (a QAudio::Error enum), unlike
// QIODevice's errorString(); stringify it ourselves for errorHandler()'s free-text log.
static QString audioErrorString(QAudio::Error e)
{
  switch(e)
    {
    case QAudio::NoError: return "no error";
    case QAudio::OpenError: return "the audio device could not be opened";
    case QAudio::IOError: return "an I/O error occurred";
    case QAudio::FatalError: return "a fatal error occurred";
    default: return "unknown audio error";
    }
}

void getCardList(QStringList &inputList, QStringList &outputList)
{
  inputList.clear();
  outputList.clear();
#ifdef Q_OS_ANDROID
  // Qt names an Android device by its type only; androidAudioDevices() adds the product name of a USB or Bluetooth device, which
  // is what makes a saved choice find the same device again (and is what soundAndroid looks up)
  for(const androidAudioDevice &d : androidAudioDevices(true)) inputList.append(d.description);
  outputList.append(QStringLiteral("default"));   // the system chooses (the screens say "System default"): the sound goes where the volume keys act (#182)
  for(const androidAudioDevice &d : androidAudioDevices(false)) outputList.append(d.description);
  return;
#endif
  const auto inputs=QMediaDevices::audioInputs();
  for(const QAudioDevice &d : inputs) inputList.append(d.description());
  const auto outputs=QMediaDevices::audioOutputs();
  for(const QAudioDevice &d : outputs) outputList.append(d.description());
}

// One line per device. id() is whatever the Qt backend uses to name it (an ALSA PCM name, a
// PulseAudio or PipeWire node name, a WASAPI endpoint id), so its shape shows which backend
// produced the list. A description can hold a newline (ALSA's two-line hints); show it
// escaped to keep one device on one line.
static QString describeAudioDevice(const QAudioDevice &d)
{
  QString description=d.description();
  description.replace('\n',"\\n");
  const QAudioFormat pf=d.preferredFormat();
  return QString("  %1 [id %2]%3, %4-%5 channels, %6-%7 Hz, preferred %8 Hz %9 channels")
         .arg(description,QString::fromUtf8(d.id()),d.isDefault() ? QString(" (default)") : QString())
         .arg(d.minimumChannelCount()).arg(d.maximumChannelCount())
         .arg(d.minimumSampleRate()).arg(d.maximumSampleRate())
         .arg(pf.sampleRate()).arg(pf.channelCount());
}

QStringList describeAudioDevices()
{
  QStringList lines;
  lines.append("Sound inputs:");
  const auto inputs=QMediaDevices::audioInputs();
  for(const QAudioDevice &d : inputs) lines.append(describeAudioDevice(d));
  lines.append("Sound outputs:");
  const auto outputs=QMediaDevices::audioOutputs();
  for(const QAudioDevice &d : outputs) lines.append(describeAudioDevice(d));
  return lines;
}

soundQtMultimedia::soundQtMultimedia()
{
  audioSourcePtr=nullptr;
  audioSinkPtr=nullptr;
  captureDevicePtr=nullptr;
  playbackDevicePtr=nullptr;
}

soundQtMultimedia::~soundQtMultimedia()
{
  closeDevices();
}

bool soundQtMultimedia::init(int samplerate)
{
  soundDriverOK=false;
  sampleRate=samplerate;

  QAudioDevice inDev=findAudioDevice(inputAudioDevice,QMediaDevices::audioInputs(),
                                      QMediaDevices::defaultAudioInput(),"input");
  QAudioDevice outDev=findAudioDevice(outputAudioDevice,QMediaDevices::audioOutputs(),
                                       QMediaDevices::defaultAudioOutput(),"output");

  // Capture mono, same as soundPulse (PulseAudio does the downmix if the hardware is
  // stereo) rather than soundAlsa's "open stereo and downmix ourselves" fallback -- one
  // less thing for this backend to get wrong, and every current Qt Multimedia backend
  // handles the channel conversion internally.
  QAudioFormat inFormat;
  inFormat.setSampleRate(sampleRate);
  inFormat.setChannelCount(MONOCHANNEL);
  inFormat.setSampleFormat(QAudioFormat::Int16);
  // isFormatSupported() is only advisory here, not a real capability probe: it can say no
  // for a format the device (or the backend underneath it) will happily deliver once
  // actually opened. Concretely, under Wine, mmdevapi/winepulse cache a device's WASAPI
  // engine mix format -- always 32-bit float, since PipeWire's internal graph is float --
  // and reject any request that doesn't match it exactly, even though the real Windows
  // WASAPI shared-mode engine (and PulseAudio itself, once a stream is opened) freely
  // converts sample format for you. So log a mismatch instead of treating it as fatal, and
  // let the QAudioSource::start() result below -- an actual open attempt, not a metadata
  // query -- be what decides whether this is really a failure.
  if(!inDev.isFormatSupported(inFormat))
    addToLog(QString("%1 reports no support for %2 Hz mono 16-bit capture; trying anyway")
             .arg(inDev.description()).arg(sampleRate),LOGSOUND);

  // Playback is stereo -- tempTXBuffer packs one interleaved L+R Int16 pair per quint32
  // entry (see soundbase.h), matching what soundPulse already sends.
  QAudioFormat outFormat;
  outFormat.setSampleRate(sampleRate);
  outFormat.setChannelCount(STEREOCHANNEL);
  outFormat.setSampleFormat(QAudioFormat::Int16);
  if(!outDev.isFormatSupported(outFormat))
    addToLog(QString("%1 reports no support for %2 Hz stereo 16-bit playback; trying anyway")
             .arg(outDev.description()).arg(sampleRate),LOGSOUND);

  delete audioSourcePtr; // restartSound() calls init() again on an already-initialized backend
  delete audioSinkPtr;
  captureDevicePtr=nullptr;
  playbackDevicePtr=nullptr;
  rxFilled=0;

  audioSourcePtr=new QAudioSource(inDev,inFormat,this);
  audioSinkPtr=new QAudioSink(outDev,outFormat,this);

  captureDevicePtr=audioSourcePtr->start();
  playbackDevicePtr=audioSinkPtr->start();
  // A backend can hand back a device yet already be stopped/errored (e.g. PipeWire's
  // pw_stream_connect failing, issue #73). Report that through the return value; the
  // deviceLost() connections below are made only afterwards so an init-time failure can't
  // re-enter restartSound() while this init() is still running.
  if(!captureDevicePtr || !playbackDevicePtr ||
     audioSourcePtr->state()==QAudio::StoppedState || audioSourcePtr->error()!=QAudio::NoError ||
     audioSinkPtr->state()==QAudio::StoppedState || audioSinkPtr->error()!=QAudio::NoError)
    {
      QString why;
      if(audioSourcePtr->error()!=QAudio::NoError) why=QString("capture: %1").arg(audioErrorString(audioSourcePtr->error()));
      else if(audioSinkPtr->error()!=QAudio::NoError) why=QString("playback: %1").arg(audioErrorString(audioSinkPtr->error()));
      else why="Unable to start the audio input/output device";
      closeDevices();
      errorHandler("Audio init error",why);
      return false;
    }

  // See soundbase.h's deviceLost() doc comment. error()!=NoError excludes our own
  // clean stop()s (flushPlayback()'s stop()/start() cycle, closeDevices()'s teardown)
  // from being mistaken for an unexpected device loss -- those always leave error()
  // at NoError.
  connect(audioSourcePtr,&QAudioSource::stateChanged,this,[this](QAudio::State state)
    {
      if(state==QAudio::StoppedState && audioSourcePtr->error()!=QAudio::NoError)
        emit deviceLost(QString("capture: %1").arg(audioErrorString(audioSourcePtr->error())));
    });
  connect(audioSinkPtr,&QAudioSink::stateChanged,this,[this](QAudio::State state)
    {
      if(state==QAudio::StoppedState && audioSinkPtr->error()!=QAudio::NoError)
        emit deviceLost(QString("playback: %1").arg(audioErrorString(audioSinkPtr->error())));
    });


  // what the backend really opened, in case it is not what was asked for (#214)
  addToLog(QString("Sound opened: capture %1 Hz %2 ch (device prefers %3 Hz), playback %4 Hz %5 ch (device prefers %6 Hz)")
           .arg(audioSourcePtr->format().sampleRate()).arg(audioSourcePtr->format().channelCount()).arg(inDev.preferredFormat().sampleRate())
           .arg(audioSinkPtr->format().sampleRate()).arg(audioSinkPtr->format().channelCount()).arg(outDev.preferredFormat().sampleRate()),LOGSOUND);
  isStereo=false;
  soundDriverOK=true;
  return true;
}

int soundQtMultimedia::read(int &countAvailable)
{
  if(!soundDriverOK || !captureDevicePtr) return 0;
  // --encode writes a wav file and never needs the card; reading it from this worker thread while its QAudioSource
  // lives in the main thread crashes the macOS (CoreAudio) backend (issue #98)
  if(!txFileName.isEmpty()) return 0;
  const qint64 wanted=qint64(DOWNSAMPLESIZE)*sizeof(qint16);
  // Don't gate on bytesAvailable(): Qt 6.4's PulseAudio capture device (what Ubuntu 24.04's
  // Qt, and so the AppImage, ships) reports 0 there in pull mode even while read() delivers
  // data, so waiting for it to reach a full block never reads anything. read() is
  // non-blocking everywhere (0 = nothing yet), so accumulate partial reads until a block fills.
  qint64 got=captureDevicePtr->read(((char*)tempRXBuffer)+rxFilled,wanted-rxFilled);
  if(got<0)
    {
      rxFilled=0;
      errorHandler("Audio capture error",audioErrorString(audioSourcePtr->error()));
      return -1;
    }
  rxFilled+=got;
  countAvailable=int(rxFilled);
  if(rxFilled<wanted) return 0; // not a full block yet -- soundBase::run()'s own polling loop retries
  rxFilled=0;
  return DOWNSAMPLESIZE;
}

int soundQtMultimedia::write(uint numFrames)
{
  if(!soundDriverOK || !playbackDevicePtr) return 0;
  if(numFrames==0) return 0;
  const char *p=(const char*)tempTXBuffer;
  qint64 remaining=qint64(numFrames)*sizeof(quint32);
  // This must not return before the device has room for the whole block: that is what paces
  // the transmitter in real time, as pa_simple_write's blocking did for soundPulse. Offer the
  // sink only what bytesFree() says it can take. write() alone does not do it everywhere: Qt
  // up to 6.9.1 (Debian 13 has 6.8.2) with PulseAudio/PipeWire accepts all it is given, the
  // whole picture went out in about a second and most of it was never heard.
  // Bounded (issue #73): bail out if the thread is stopping, the sink died, or no
  // progress is made for a while, instead of spinning forever on a dead device.
  QElapsedTimer stallTimer;
  stallTimer.start();
  while(remaining>0)
    {
      if(stopThread) return -1;
      if(audioSinkPtr->state()==QAudio::StoppedState)
        {
          // a device that stopped under a running transmission (USB sound card hiccup, Windows audio service): start it again and go on
          // with this block rather than throw the rest of the transmission away (#229)
          if(!recoverSink("the audio output stopped")) return -1;
          stallTimer.restart();
          continue;
        }
      // whole stereo frames only
      const qint64 room=qMin<qint64>(remaining,audioSinkPtr->bytesFree()) & ~qint64(sizeof(quint32)-1);
      qint64 written=room>0 ? playbackDevicePtr->write(p,room) : 0;
      if(written<0)
        {
          errorHandler("Audio playback error",audioErrorString(audioSinkPtr->error()));
          if(recoverSink("the audio output reported an error")) {stallTimer.restart(); continue;}
          return -1;
        }
      if(written==0)
        {
          if(stallTimer.elapsed()>2000)
            {
              errorHandler("Audio playback error","Audio output stalled");
              if(recoverSink("the audio output stalled")) {stallTimer.restart(); continue;}
              return -1;
            }
          msleep(1);
          continue;
        }
      stallTimer.restart();
      p+=written;
      remaining-=written;
    }
  return numFrames;
}

void soundQtMultimedia::flushCapture()
{
  rxFilled=0;
  if(!txFileName.isEmpty()) return;   // --encode: the card is not used (issue #98)
  if(captureDevicePtr) captureDevicePtr->readAll(); // discard whatever's buffered
}

void soundQtMultimedia::flushPlayback()
{
  // Stop and restart rather than QAudioSink::reset() (which also leaves the sink
  // stopped): guarantees a clean, known state -- a fresh QIODevice -- regardless of
  // exactly which internal state reset() would have left it in.
  if(!audioSinkPtr) return;
  // --encode: the sink belongs to the main thread and nothing is played; stop()/start() from this worker thread
  // makes Qt's macOS audio backend touch QSocketNotifiers cross-thread and crash (issue #98)
  if(!txFileName.isEmpty()) return;
  sinkRestarts=0;
  restartSink();
}

void soundQtMultimedia::restartSink()
{
  // The sink still belongs to the thread that created it (the GUI thread) while this runs on the sound
  // worker thread. Qt's PulseAudio backend then enables/disables its QSocketNotifiers cross-thread, leaves one
  // invalid, and the GUI event loop spins warning about it forever -- a frozen app on every send (issue #113).
  // So run the restart on the sink's own thread and wait for it; stopSoundThread() keeps pumping events meanwhile.
  auto restart=[this]()
    {
      audioSinkPtr->stop();
      playbackDevicePtr=audioSinkPtr->start();
    };
  if(QThread::currentThread()==thread()) restart();
  else if(!stopThread) QMetaObject::invokeMethod(this,restart,Qt::BlockingQueuedConnection);
}

bool soundQtMultimedia::recoverSink(const char *why)
{
  // only while a transmission is running and the user has not stopped it; a few tries, so a dead device still ends the transmission
  if(!txFileName.isEmpty() || stopThread || playbackState!=PBRUNNING || abortPlaybackRequested || sinkRestarts>=3 || !audioSinkPtr) return false;
  sinkRestarts++;
  addToLog(QString("%1 after %2 s of audio: restarting it (%3 of 3)").arg(why).arg(txFramesPlayed.load()/double(BASESAMPLERATE),0,'f',1).arg(sinkRestarts),LOGSOUND);
  restartSink();
  return playbackDevicePtr!=nullptr && audioSinkPtr->state()!=QAudio::StoppedState;
}

void soundQtMultimedia::closeDevices()
{
  if(audioSourcePtr)
    {
      audioSourcePtr->stop();
      delete audioSourcePtr;
      audioSourcePtr=nullptr;
    }
  if(audioSinkPtr)
    {
      audioSinkPtr->stop();
      delete audioSinkPtr;
      audioSinkPtr=nullptr;
    }
  captureDevicePtr=nullptr;
  playbackDevicePtr=nullptr;
}

void soundQtMultimedia::waitPlaybackEnd()
{
  // soundPulse's equivalent is a no-op too: write()'s own blocking/pacing has already
  // ensured every buffered sample was handed to the device by the time playback stops.
}
