#include "modecombobox.h"

#include <QCoreApplication>
#include <QFontMetricsF>
#include <QMenu>
#include <algorithm>

namespace
{
  // the modes most often used on the air, alphabetically
  const esstvMode commonModes[]={M1,M2,PD120,R36,S1,S2};

  struct sFamily
  {
    const char *name;
    QVector<esstvMode> modes;
  };

  // alphabetically, "Other" last
  const QVector<sFamily> &families()
  {
    static const QVector<sFamily> list={
      {QT_TRANSLATE_NOOP("sstvModeBox","AVT"),{AVT24,AVT90,AVT94}},
      {QT_TRANSLATE_NOOP("sstvModeBox","B/W"),{BW8,BW12}},
      {QT_TRANSLATE_NOOP("sstvModeBox","Martin"),{M1,M2}},
      {QT_TRANSLATE_NOOP("sstvModeBox","MC Narrow"),{MC110N,MC140N,MC180N}},
      {QT_TRANSLATE_NOOP("sstvModeBox","ML"),{ML180,ML240,ML280,ML320}},
      {QT_TRANSLATE_NOOP("sstvModeBox","MP"),{MP73,MP115,MP140,MP175}},
      {QT_TRANSLATE_NOOP("sstvModeBox","MP Narrow"),{MP73N,MP110N,MP140N}},
      {QT_TRANSLATE_NOOP("sstvModeBox","MR"),{MR73,MR90,MR115,MR140,MR175}},
      {QT_TRANSLATE_NOOP("sstvModeBox","Pasokon"),{P3,P5,P7}},
      {QT_TRANSLATE_NOOP("sstvModeBox","PD"),{PD50,PD90,PD120,PD120W,PD160,PD180,PD240,PD290}},
      {QT_TRANSLATE_NOOP("sstvModeBox","Robot"),{R24,R36,R72}},
      {QT_TRANSLATE_NOOP("sstvModeBox","SC2"),{SC2_60,SC2_120,SC2_180}},
      {QT_TRANSLATE_NOOP("sstvModeBox","Scottie"),{S1,S2,SDX}},
      {QT_TRANSLATE_NOOP("sstvModeBox","Other"),{JB60,FAX480}},
    };
    return list;
  }

  QVector<esstvMode> shortestFirst(QVector<esstvMode> modes)
  {
    std::stable_sort(modes.begin(),modes.end(),[](esstvMode a,esstvMode b) {return SSTVTable[a].imageTime<SSTVTable[b].imageTime;});
    return modes;
  }

  QString secondsText(esstvMode m)
  {
    return QString("%1 s").arg(int(SSTVTable[m].imageTime+0.5));
  }

  /* The time of a mode, filled up at the left with hair spaces to the given width, so that the times end at the same place.
     A menu draws this column left aligned, and in many fonts a "1" is narrower than an "8", so counting digits will not do. */
  QString paddedSeconds(esstvMode m,const QFont &font,qreal width)
  {
    const QFontMetricsF metrics(font);
    const QChar hair(0x200A);
    const qreal half=metrics.horizontalAdvance(hair)/2;
    QString text=secondsText(m);
    for(int i=0;i<100 && metrics.horizontalAdvance(hair+text)<=width+half;i++) text.prepend(hair);
    return text;
  }
}

void sstvModeBox::fill(QComboBox *box,const QString &firstEntry,const QVector<esstvMode> &only)
{
  box->clear();
  if(!firstEntry.isEmpty()) box->addItem(firstEntry,int(NOTVALID));

  auto add=[box,&only](esstvMode m)
  {
    if((only.isEmpty() || only.contains(m)) && box->findData(int(m))<0) box->addItem(SSTVTable[m].name,int(m));
  };
  for(esstvMode m:commonModes) add(m);
  for(const sFamily &family:families())
    {
      for(esstvMode m:shortestFirst(family.modes)) add(m);
    }
  box->setCurrentIndex(0);
}

esstvMode sstvModeBox::mode(const QComboBox *box)
{
  const QVariant data=box->currentData();
  return data.isValid() ? esstvMode(data.toInt()) : NOTVALID;
}

bool sstvModeBox::select(QComboBox *box,esstvMode mode)
{
  const int row=box->findData(int(mode));
  if(row<0) return false;
  box->setCurrentIndex(row);
  return true;
}

QMenu *modeComboBox::createMenu()
{
  QMenu *top=new QMenu(this);
  const esstvMode current=sstvModeBox::mode(this);
  QAction *currentAction=nullptr;
  top->ensurePolished();
  const QFont normal=top->font();
  QFont bold=normal;   // the chosen mode, and the family that holds it: it shows without opening them all
  bold.setBold(true);
  qreal timeWidth=0;   // of the widest time, bold as that of the chosen mode
  for(int row=0;row<count();row++)
    {
      const esstvMode m=esstvMode(itemData(row).toInt());
      if(m!=NOTVALID) timeWidth=qMax(timeWidth,QFontMetricsF(bold).horizontalAdvance(secondsText(m)));
    }

  // a row of the menu; the text after the tab is put at the right, where a menu has its shortcuts
  auto addEntry=[this,current,&currentAction,&bold](QMenu *to,esstvMode m,const QString &text)
  {
    QAction *action=to->addAction(text);
    action->setData(int(m));
    connect(action,&QAction::triggered,this,[this,m]() {choose(m);});
    if(m!=current) return;
    action->setFont(bold);
    if(!currentAction) currentAction=action;
  };
  auto modeText=[current,&normal,&bold,&timeWidth](esstvMode m)
  {
    return QString("%1\t%2").arg(SSTVTable[m].name,paddedSeconds(m,m==current ? bold : normal,timeWidth));
  };

  const int first=findData(int(NOTVALID));
  if(first>=0)
    {
      addEntry(top,NOTVALID,itemText(first));
      top->addSeparator();
    }
  for(esstvMode m:commonModes)
    {
      if(findData(int(m))>=0) addEntry(top,m,modeText(m));
    }
  top->addSeparator();
  for(const sFamily &family:families())
    {
      QMenu *sub=nullptr;
      bool holdsCurrent=false;
      for(esstvMode m:shortestFirst(family.modes))
        {
          if(findData(int(m))<0) continue;
          if(!sub) sub=top->addMenu(QCoreApplication::translate("sstvModeBox",family.name));
          addEntry(sub,m,modeText(m));
          if(m==current) holdsCurrent=true;
        }
      if(holdsCurrent) sub->menuAction()->setFont(bold);
    }
  // where the arrow keys start
  if(currentAction && top->actions().contains(currentAction)) top->setActiveAction(currentAction);
  return top;
}

void modeComboBox::showPopup()
{
  delete menu;
  menu=createMenu();
  menu->setMinimumWidth(width());
  connect(menu,&QMenu::aboutToHide,this,[this]()
    {
      QComboBox::hidePopup();   // the arrow of the box comes up again
      menu->deleteLater();
    });
  menu->popup(mapToGlobal(QPoint(0,height())));
}

void modeComboBox::hidePopup()
{
  if(menu) menu->close();
  QComboBox::hidePopup();
}

void modeComboBox::choose(esstvMode mode)
{
  if(!sstvModeBox::select(this,mode)) return;
  // what a choice in a combo box's own list does
  emit activated(currentIndex());
  emit textActivated(currentText());
}
