#include "maclook.h"
#include "uimode.h"
#include <QApplication>
#include <QColor>
#include <QFontInfo>
#include <QHash>
#include <QIconEngine>
#include <QPainter>
#include <QToolButton>
#include <QTranslator>
#include <QWidget>

namespace
{
  const int symbolSize=18;          // of a toolbar symbol, in points
  const int emulatedFontPixels=13;  // the size of the macOS system font, for QSSTV_MAC_LOOK elsewhere

  // autoRaise alone leaves a border around a tool button in the macOS style
  const char flatButtonSheet[]=
    "QToolButton { border: none; border-radius: 5px; padding: 4px; background: transparent; }"
    "QToolButton:hover { background: rgba(128,128,128,45); }"
    "QToolButton:pressed, QToolButton:checked { background: rgba(128,128,128,90); }"
    "QToolButton:disabled { background: transparent; }";

  // Qt titles the item of the application menu "Preferences..." whatever the action says; macOS calls it Settings
  class settingsMenuName : public QTranslator
  {
  public:
    using QTranslator::QTranslator;
    bool isEmpty() const override {return false;}
    QString translate(const char *context,const char *sourceText,const char *,int) const override
    {
      if(qstrcmp(context,"MAC_APPLICATION_MENU")==0 && qstrcmp(sourceText,"Preferences...")==0) return QStringLiteral("Settings...");
      return QString();
    }
  };

  // An icon drawn higher than Apple lays it out, by a ninth of its height (2 points at symbolSize). Every pixmap still comes from
  // the symbol, so it keeps following the text color.
  class raisedIcon : public QIconEngine
  {
  public:
    explicit raisedIcon(const QIcon &source) : icon(source) {}
    QPixmap scaledPixmap(const QSize &size,QIcon::Mode mode,QIcon::State state,qreal scale) override
    {
      const QPixmap source=icon.pixmap(size,scale,mode,state);
      QPixmap raised(source.size());
      raised.setDevicePixelRatio(source.devicePixelRatio());
      raised.fill(Qt::transparent);
      QPainter painter(&raised);
      painter.drawPixmap(QPointF(0,-size.height()/9.0),source);
      return raised;
    }
    QPixmap pixmap(const QSize &size,QIcon::Mode mode,QIcon::State state) override {return scaledPixmap(size,mode,state,1.0);}
    void paint(QPainter *painter,const QRect &rect,QIcon::Mode mode,QIcon::State state) override
    {
      painter->drawPixmap(rect.topLeft(),scaledPixmap(rect.size(),mode,state,painter->device()->devicePixelRatio()));
    }
    QIconEngine *clone() const override {return new raisedIcon(icon);}
  private:
    const QIcon icon;
  };

  // our icon -> the SF Symbol that stands for it (all of them exist on macOS 12, the oldest we support)
  QString symbolName(const QString &resource)
  {
    static const QHash<QString,QString> names=
    {
      {"tb_start","play.fill"},       {"tb_stop","stop.fill"},          {"tb_replay","arrow.clockwise"},
      {"tb_decode","waveform"},       {"tb_save","square.and.arrow.down"}, {"tb_erase","xmark.circle"},
      {"tb_open","photo"},            {"tb_edit","pencil"},             {"tb_camera","camera"},
      {"tb_beacon","antenna.radiowaves.left.and.right"},                {"tb_beacon_pause","pause"},
      {"tb_beacon_now","paperplane"}, {"tb_binary","doc"},              {"tb_upload","icloud.and.arrow.up"},
      {"tb_tone_rep","repeat"},       {"tb_doubletone","speaker.wave.2"}, {"tb_sweep","waveform.path"},
      {"tb_gal_begin","backward.end"},{"tb_gal_prev","chevron.left"},   {"tb_gal_next","chevron.right"},
      {"tb_gal_end","forward.end"}
    };
    return names.value(resource.section('/',-1).section('.',0,0));
  }

  // the buttons of the .ui files and of imageMatrix by name; a button not named here keeps what it has (Edit..., GPS)
  QString buttonResource(const QString &objectName)
  {
    static const QHash<QString,QString> resources=
    {
      {"startStopToolButton","tb_start"},   {"resyncToolButton","tb_replay"},   {"decodeFileToolButton","tb_decode"},
      {"saveToolButton","tb_save"},         {"eraseToolButton","tb_erase"},     {"openToolButton","tb_open"},
      {"editToolButton","tb_edit"},         {"snapshotToolButton","tb_camera"}, {"beaconToolButton","tb_beacon"},
      {"beaconPauseToolButton","tb_beacon_pause"}, {"beaconNowToolButton","tb_beacon_now"},
      {"binaryToolButton","tb_binary"},     {"uploadToolButton","tb_upload"},   {"repeaterToneToolButton","tb_tone_rep"},
      {"generateToneToolButton","tb_doubletone"},  {"sweepToneToolButton","tb_sweep"},
      {"beginPushButton","tb_gal_begin"},   {"prevPushButton","tb_gal_prev"},   {"nextPushButton","tb_gal_next"},
      {"endPushButton","tb_gal_end"}
    };
    const QString name=resources.value(objectName);
    return name.isEmpty() ? QString() : ":/icons/"+name+".png";
  }
}

bool macLook::enabled()
{
#ifdef Q_OS_MACOS
  return !uiMode::touch();
#else
  static const bool forced=qEnvironmentVariableIsSet("QSSTV_MAC_LOOK");
  return forced && !uiMode::touch();
#endif
}

void macLook::setup()
{
  if(!enabled()) return;
  QApplication::installTranslator(new settingsMenuName(qApp));
#ifndef Q_OS_MACOS
  QFont f=QApplication::font();
  f.setPixelSize(emulatedFontPixels);
  QApplication::setFont(f);
#endif
}

void macLook::systemFonts(QWidget *root)
{
  if(!enabled()) return;
  const QFont system=QApplication::font();
  const int smallest=QFontInfo(system).pixelSize();
  QList<QWidget *> widgets=root->findChildren<QWidget *>();
  widgets.prepend(root);
  for(QWidget *w:widgets)
    {
      const QFont own=w->font();
      const int size=QFontInfo(own).pixelSize();
      // "Ubuntu Mono" is named in some .ui files and a Mac does not have it
      if(size>=smallest && own.family()!="Ubuntu Mono") continue;
      QFont f=system;
      if(size>smallest) f.setPixelSize(size);
      f.setBold(own.bold());
      f.setItalic(own.italic());
      w->setFont(f);
    }
}

QIcon macLook::toolIcon(const QString &resource)
{
  if(enabled())
    {
      const QString name=symbolName(resource);
      // Qt hands a name it has no freedesktop meaning for to the SF Symbol lookup of macOS; the symbol takes the text color
      // of the light or dark appearance, also when disabled
      if(!name.isEmpty())
        {
          const QIcon symbol=QIcon::fromTheme(name);
          // the box of the save symbol, under its arrow, would sit lower than the symbols next to it
          if(!symbol.isNull()) return name=="square.and.arrow.down" ? QIcon(new raisedIcon(symbol)) : symbol;
        }
    }
  return QIcon(resource);
}

QIcon macLook::toolIcon(const QString &resource,const QColor &color)
{
  if(enabled())
    {
      const QString name=symbolName(resource);
      const QIcon symbol=name.isEmpty() ? QIcon() : QIcon::fromTheme(name);
      if(!symbol.isNull())
        {
          QPixmap pm=symbol.pixmap(QSize(symbolSize,symbolSize),2.0);
          QPainter painter(&pm);
          painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
          painter.fillRect(QRect(QPoint(0,0),pm.deviceIndependentSize().toSize()),color);
          painter.end();
          return QIcon(pm);
        }
    }
  return QIcon(resource);
}

void macLook::toolButtons(QWidget *parent)
{
  if(!enabled()) return;
  for(QToolButton *b:parent->findChildren<QToolButton *>())
    {
      const QString resource=buttonResource(b->objectName());
      if(resource.isEmpty()) continue;
      // Play and Stop keep their color
      if(resource.endsWith("tb_start.png")) b->setIcon(toolIcon(resource,QColor(40,180,70)));
      else b->setIcon(toolIcon(resource));
      b->setIconSize(QSize(symbolSize,symbolSize));
      b->setAutoRaise(true);
      b->setStyleSheet(QLatin1String(flatButtonSheet));
    }
}
