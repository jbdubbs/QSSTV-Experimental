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

#include "cwconfig.h"
#include "ui_cwconfig.h"

QString cwText;
int cwTone;
int cwWPM;
bool useCW;
bool useFSKID;

cwConfig::cwConfig(QWidget *parent) :  baseConfig(parent), ui(new Ui::cwConfig)
{
  ui->setupUi(this);
  connect(ui->cwEnableCheckBox,&QCheckBox::toggled,this,&cwConfig::slotCwToggled);
}

// without CW its options have nothing to do
void cwConfig::slotCwToggled(bool on)
{
  for(QWidget *w:{static_cast<QWidget *>(ui->wpmLabel),static_cast<QWidget *>(ui->cwWPMSpinBox),static_cast<QWidget *>(ui->textToSendLabel),
                  static_cast<QWidget *>(ui->cwTextLineEdit),static_cast<QWidget *>(ui->toneLabel),static_cast<QWidget *>(ui->cwToneSpinBox)})
    w->setEnabled(on);
}

cwConfig::~cwConfig()
{
  delete ui;
}

void cwConfig::readSettings()
{
  QSettings qSettings;
  qSettings.beginGroup("CW");
  cwText=qSettings.value("cwtext","").toString();
  cwTone=qSettings.value("cwtone",800).toInt();
  cwWPM=qSettings.value("cwWPM",12).toInt();
  // the check boxes used to be on the Transmit tab (TX/useCW), and the FSK ID went out whenever CW was off
  const QVariant oldCw=QSettings().value("TX/useCW",false);
  useCW=qSettings.value("useCW",oldCw).toBool();
  useFSKID=qSettings.value("useFSKID",!useCW).toBool();
  qSettings.endGroup();
  setParams();
}

void cwConfig::writeSettings()
{
  QSettings qSettings;
  getParams();

  qSettings.beginGroup("CW");
  qSettings.setValue("cwtext",cwText);
  qSettings.setValue("cwtone",cwTone);
  qSettings.setValue("cwWPM",cwWPM);
  qSettings.setValue("useCW",useCW);
  qSettings.setValue("useFSKID",useFSKID);
  qSettings.endGroup();
}

void cwConfig::getParams()
{
  QString cwTextCopy=cwText;
  int cwToneCopy=cwTone;
  int cwWPMCopy=cwWPM;
  const bool useCWCopy=useCW,useFSKIDCopy=useFSKID;
  getValue(cwText,ui->cwTextLineEdit);
  getValue(cwTone,ui->cwToneSpinBox);
  getValue(cwWPM,ui->cwWPMSpinBox);
  getValue(useCW,ui->cwEnableCheckBox);
  getValue(useFSKID,ui->fskIdCheckBox);
  changed=false;
  if(cwTextCopy!=cwText
     || cwToneCopy!=cwTone
     || cwWPMCopy!=cwWPM
     || useCWCopy!=useCW
     || useFSKIDCopy!=useFSKID)
    changed=true;
}

void cwConfig::setParams()
{
  setValue(cwText,ui->cwTextLineEdit);
  setValue(cwTone,ui->cwToneSpinBox);
  setValue(cwWPM,ui->cwWPMSpinBox);
  setValue(useCW,ui->cwEnableCheckBox);
  setValue(useFSKID,ui->fskIdCheckBox);
  slotCwToggled(useCW);   // (setValue does not toggle when the box already has the value)

}
