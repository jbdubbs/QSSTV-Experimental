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

#include "rigconfig.h"
#include "maclook.h"
#include "ui_rigconfig.h"
#include "appglobal.h"
#include "configparams.h"
#include "supportfunctions.h"
#include "rigcontrol.h"
#include "serialports.h"
#include "cm108lines.h"
#include "xmlinterface.h"
#include <QSettings>
#include <QMessageBox>
#include <QLineEdit>


rigConfig::rigConfig(QWidget *parent) : baseConfig(parent),  ui(new Ui::rigConfig)
{
  ui->setupUi(this);
  macLook::systemFonts(this);
  connect(ui->enableCATCheckBox,SIGNAL(clicked()),SLOT(slotEnableCAT()));
  connect(ui->enablePTTCheckBox,SIGNAL(clicked()),SLOT(slotEnablePTT()));
  // a port chosen or typed after both boxes were ticked is checked too
  connect(ui->serialPortComboBox,SIGNAL(activated(int)),SLOT(slotPortChanged()));
  connect(ui->pttSerialPortComboBox,SIGNAL(activated(int)),SLOT(slotPortChanged()));
  if(ui->serialPortComboBox->lineEdit()) connect(ui->serialPortComboBox->lineEdit(),SIGNAL(editingFinished()),SLOT(slotPortChanged()));
  if(ui->pttSerialPortComboBox->lineEdit()) connect(ui->pttSerialPortComboBox->lineEdit(),SIGNAL(editingFinished()),SLOT(slotPortChanged()));
  connect(ui->enableXMLRPCCheckBox,SIGNAL(clicked()),SLOT(slotEnableXMLRPC()));
  connect(ui->enableCM108CheckBox,SIGNAL(clicked()),SLOT(slotEnableCM108()));
  connect(ui->cm108RescanToolButton,SIGNAL(clicked()),SLOT(slotRescanCM108()));
  connect(ui->restartPushButton,SIGNAL(clicked()),SLOT(slotRestart()));
  connect(ui->rescanToolButton,SIGNAL(clicked()),SLOT(slotRescanPorts()));
  connect(ui->pttRescanToolButton,SIGNAL(clicked()),SLOT(slotRescanPorts()));
  connect(ui->RTSCheckBox,SIGNAL(clicked()),SLOT(slotCheckPTT0()));
  connect(ui->DTRCheckBox,SIGNAL(clicked()),SLOT(slotCheckPTT1()));
  connect(ui->nRTSCheckBox,SIGNAL(clicked()),SLOT(slotCheckPTT2()));
  connect(ui->nDTRCheckBox,SIGNAL(clicked()),SLOT(slotCheckPTT3()));
  rigController=NULL;
  cp=NULL;
  slotRescanPorts();
  fillCM108ComboBox();
}


rigConfig::~rigConfig()
{
  delete ui;
}

void rigConfig::attachRigController(rigControl *rigCtrl)
{
  rigController=rigCtrl;
  connect(rigController,&rigControl::connectionFinished,this,&rigConfig::slotConnected);
}

void rigConfig::readSettings()
{
  cp=rigController->params();
  QSettings qSettings;
#ifdef Q_OS_WIN
  const QString defaultSerialPort("COM1");
#else
  const QString defaultSerialPort("/dev/ttyS0");
#endif
  qSettings.beginGroup(cp->configLabel);
  cp->serialPort=qSettings.value("serialPort",defaultSerialPort).toString();
  cp->radioModel=qSettings.value("radioModel","dummy").toString();
  cp->civAddress=qSettings.value("civAddress","").toString();
  cp->baudrate=qSettings.value("baudrate",9600).toInt();
  cp->parity=qSettings.value("parity","None").toString();
  cp->stopbits=qSettings.value("stopbits",1).toInt();
  cp->databits=qSettings.value("databits",8).toInt();
  cp->handshake=qSettings.value("handshake","Default").toString();
  cp->enableCAT=qSettings.value("enableCAT",0).toBool();
  cp->enableSerialPTT=qSettings.value("enableSerialPTT",0).toBool();
  cp->pttSerialPort=qSettings.value("pttSerialPort",defaultSerialPort).toString();
  cp->activeRTS=qSettings.value("activeRTS",1).toBool();
  cp->activeDTR=qSettings.value("activeDTR",0).toBool();
  cp->nactiveRTS=qSettings.value("nactiveRTS",1).toBool();
  cp->nactiveDTR=qSettings.value("nactiveDTR",0).toBool();
  cp->enableCM108PTT=qSettings.value("enableCM108PTT",0).toBool();
  cp->cm108Device=qSettings.value("cm108Device","auto").toString();
  cp->cm108Gpio=qSettings.value("cm108Gpio",3).toInt();
  cp->enableXMLRPC=qSettings.value("enableXMLRPC",0).toBool();
  cp->XMLRPCPort=qSettings.value("XMLRPCPort","7362").toInt();
  cp->txOnDelay=qSettings.value("txOnDelay",0.0).toDouble();
  cp->pttType=(ptt_type_t)qSettings.value("pttType",(int)RIG_PTT_RIG).toInt();
  qSettings.endGroup();
  setParams();
}

void rigConfig::writeSettings()
{
  QSettings qSettings;
  getParams();
  applyXmlRpc();
  qSettings.beginGroup(cp->configLabel);
  qSettings.setValue("serialPort",cp->serialPort);
  qSettings.setValue("radioModel",cp->radioModel);
  qSettings.setValue("civAddress",cp->civAddress);
  qSettings.setValue("baudrate",cp->baudrate);
  qSettings.setValue("parity",cp->parity);
  qSettings.setValue("stopbits",cp->stopbits);
  qSettings.setValue("databits",cp->databits);
  qSettings.setValue("handshake",cp->handshake);
  qSettings.setValue("enableCAT",cp->enableCAT);
  qSettings.setValue("enableSerialPTT",cp->enableSerialPTT);
  qSettings.setValue("pttSerialPort",cp->pttSerialPort);
  qSettings.setValue("activeRTS",cp->activeRTS);
  qSettings.setValue("activeDTR",cp->activeDTR);
  qSettings.setValue("nactiveRTS",cp->nactiveRTS);
  qSettings.setValue("nactiveDTR",cp->nactiveDTR);
  qSettings.setValue("pttType",(int) cp->pttType);
  qSettings.setValue("enableCM108PTT",cp->enableCM108PTT);
  qSettings.setValue("cm108Device",cp->cm108Device);
  qSettings.setValue("cm108Gpio",cp->cm108Gpio);
  qSettings.setValue("enableXMLRPC",cp->enableXMLRPC);
  qSettings.setValue("XMLRPCPort",cp->XMLRPCPort);
  qSettings.setValue("txOnDelay",cp->txOnDelay);
  qSettings.endGroup();
}

void rigConfig::getParams()
{
  scatParams *cpCopy=new scatParams;
  *cpCopy=*cp;
  cp->serialPort=ui->serialPortComboBox->currentText().trimmed();
  if(ui->radioModelComboBox->count()!=0) getValue(cp->radioModel,ui->radioModelComboBox);
  getValue(cp->civAddress,ui->civAddressLineEdit);
  getValue(cp->baudrate,ui->baudrateComboBox);
  getValue(cp->parity,ui->parityComboBox);
  getValue(cp->stopbits,ui->stopbitsComboBox);
  getValue(cp->databits,ui->databitsComboBox);
  getValue(cp->handshake,ui->handshakeComboBox);
  getValue(cp->enableCAT,ui->enableCATCheckBox);
  getValue(cp->enableSerialPTT,ui->enablePTTCheckBox);
  cp->pttSerialPort=ui->pttSerialPortComboBox->currentText().trimmed();
  getValue(cp->activeRTS,ui->RTSCheckBox);
  getValue(cp->activeDTR,ui->DTRCheckBox);
  getValue(cp->nactiveRTS,ui->nRTSCheckBox);
  getValue(cp->nactiveDTR,ui->nDTRCheckBox);
  if(ui->noPttRadioButton->isChecked()) cp->pttType=RIG_PTT_NONE;
  if(ui->catVoiceRadioButton->isChecked()) cp->pttType=RIG_PTT_RIG;
  if(ui->catDataRadioButton->isChecked()) cp->pttType=RIG_PTT_RIG_MICDATA;
  if(ui->rtsRadioButton->isChecked()) cp->pttType=RIG_PTT_SERIAL_RTS;
  if(ui->dtrRadioButton->isChecked()) cp->pttType=RIG_PTT_SERIAL_DTR;
  getValue(cp->enableCM108PTT,ui->enableCM108CheckBox);
  cp->cm108Device=ui->cm108DeviceComboBox->currentText().trimmed();
  if(cm108Ptt::isAuto(cp->cm108Device)) cp->cm108Device="auto";
  cp->cm108Gpio=ui->cm108GpioComboBox->currentText().toInt();
  if(cp->cm108Gpio<1 || cp->cm108Gpio>4) cp->cm108Gpio=3;
  getValue(cp->txOnDelay,ui->txOnDelayDoubleSpinBox);
  getValue(cp->enableXMLRPC,ui->enableXMLRPCCheckBox);
  getValue(cp->XMLRPCPort,ui->XMLRPCPortLineEdit);
  changed=false;
  if( cpCopy->serialPort!=cp->serialPort
      || cpCopy->radioModel!=cp->radioModel
      || cpCopy->civAddress!=cp->civAddress
      || cpCopy->baudrate!=cp->baudrate
      || cpCopy->stopbits!=cp->stopbits
      || cpCopy->databits!=cp->databits
      || cpCopy->handshake!=cp->handshake
      || cpCopy->enableCAT!=cp->enableCAT
      || cpCopy->enableSerialPTT!=cp->enableSerialPTT
      || cpCopy->pttSerialPort!=cp->pttSerialPort
      || cpCopy->activeRTS!=cp->activeRTS
      || cpCopy->activeDTR!=cp->activeDTR
      || cpCopy->nactiveRTS!=cp->nactiveRTS
      || cpCopy->nactiveDTR!=cp->nactiveDTR
      || cpCopy->pttType!=cp->pttType
      || cpCopy->enableCM108PTT!=cp->enableCM108PTT
      || cpCopy->cm108Device!=cp->cm108Device
      || cpCopy->cm108Gpio!=cp->cm108Gpio
      || cpCopy->enableXMLRPC!=cp->enableXMLRPC
      || cpCopy->XMLRPCPort!=cp->XMLRPCPort
      )
    changed=true;
  delete cpCopy;
}


void rigConfig::setParams()
{
  if(rigController->getRadioList(ui->radioModelComboBox)) setValue(cp->radioModel,ui->radioModelComboBox);
  ui->serialPortComboBox->setCurrentText(cp->serialPort);
  setValue(cp->civAddress,ui->civAddressLineEdit);
  setValue(cp->baudrate,ui->baudrateComboBox);
  setValue(cp->parity,ui->parityComboBox);
  setValue(cp->stopbits,ui->stopbitsComboBox);
  setValue(cp->databits,ui->databitsComboBox);
  setValue(cp->handshake,ui->handshakeComboBox);
  setValue(cp->enableCAT,ui->enableCATCheckBox);
  setValue(cp->enableSerialPTT,ui->enablePTTCheckBox);
  ui->pttSerialPortComboBox->setCurrentText(cp->pttSerialPort);
  if(cp->activeRTS) cp->nactiveRTS=false;
  if(cp->activeDTR) cp->nactiveDTR=false;

  setValue(cp->activeRTS,ui->RTSCheckBox);
  setValue(cp->activeDTR,ui->DTRCheckBox);
  setValue(cp->nactiveRTS,ui->nRTSCheckBox);
  setValue(cp->nactiveDTR,ui->nDTRCheckBox);
  switch(cp->pttType)
    {
    case RIG_PTT_RIG:
      setValue(true,ui->catVoiceRadioButton);
    break;
    case RIG_PTT_RIG_MICDATA:
      setValue(true,ui->catDataRadioButton);
    break;
    case RIG_PTT_SERIAL_RTS:
      setValue(true,ui->rtsRadioButton);
    break;
    case RIG_PTT_SERIAL_DTR:
      setValue(true,ui->dtrRadioButton);
    break;
    default:
      setValue(true,ui->noPttRadioButton);
    break;
    }
  if(cp->enableCAT && cp->enableSerialPTT)
    {
      if(samePort(cp->serialPort,cp->pttSerialPort))
        {
          cp->enableSerialPTT=false;
        }
    }
  setValue(cp->enableSerialPTT,ui->enablePTTCheckBox);
  setValue(cp->enableCM108PTT,ui->enableCM108CheckBox);
  ui->cm108DeviceComboBox->setCurrentText(cm108Ptt::isAuto(cp->cm108Device) ? QStringLiteral("Auto") : cp->cm108Device);
  ui->cm108GpioComboBox->setCurrentText(QString::number(cp->cm108Gpio));
  setValue(cp->txOnDelay,ui->txOnDelayDoubleSpinBox);
  setValue(cp->enableXMLRPC,ui->enableXMLRPCCheckBox);
  setValue(cp->XMLRPCPort,ui->XMLRPCPortLineEdit);
}



void rigConfig::slotEnableCAT()
{
  if(ui->enableCATCheckBox->isChecked() && ui->enablePTTCheckBox->isChecked())
    {
      if(samePort(ui->pttSerialPortComboBox->currentText().trimmed(),ui->serialPortComboBox->currentText().trimmed()))
        {
          QMessageBox::critical(this,"Configuration error",
                                "The PTT serialport must be different from the CAT serial port if both are enabled");
          ui->enablePTTCheckBox->setChecked(false);
        }

    }
  if(ui->enableCATCheckBox->isChecked())
    {
      ui->enableXMLRPCCheckBox->setChecked(false);
      rigController->init();
    }
  else
    {
      rigController->disable();
    }
  getParams();
}



void rigConfig::slotEnablePTT()
{
  if(ui->enableCATCheckBox->isChecked() && ui->enablePTTCheckBox->isChecked())
    {
      if(samePort(ui->pttSerialPortComboBox->currentText().trimmed(),ui->serialPortComboBox->currentText().trimmed()))
        {
          QMessageBox::critical(this,"Configuration error",
                                "The PTT serialport must be different from the CAT serial port if both are enabled");
          ui->enablePTTCheckBox->setChecked(false);
          return;
        }

    }
  if(ui->enablePTTCheckBox->isChecked())
    {
      ui->enableXMLRPCCheckBox->setChecked(false);
      ui->enableCM108CheckBox->setChecked(false);   // one PTT interface of its own at a time
    }
  getParams();
}

// the CAT connection and the serial PTT cannot share a port, whichever of the two was changed last
void rigConfig::slotPortChanged()
{
  if(ui->enableCATCheckBox->isChecked() && ui->enablePTTCheckBox->isChecked() &&
     samePort(ui->pttSerialPortComboBox->currentText().trimmed(),ui->serialPortComboBox->currentText().trimmed()))
    {
      ui->enablePTTCheckBox->setChecked(false);
      QMessageBox::critical(this,"Configuration error",
                            "The PTT serialport must be different from the CAT serial port if both are enabled");
      getParams();
    }
}

void rigConfig::slotEnableCM108()
{
  if(ui->enableCM108CheckBox->isChecked())
    {
      ui->enableXMLRPCCheckBox->setChecked(false);
      ui->enablePTTCheckBox->setChecked(false);
    }
  getParams();
}

// the devices to offer: Auto, then each CM108 that is connected (its label as the tooltip); what is typed or chosen stays
void rigConfig::fillCM108ComboBox()
{
  QComboBox *box=ui->cm108DeviceComboBox;
  const QString keep=box->currentText();
  box->clear();
  box->addItem(QStringLiteral("Auto"));
  for(const cm108Device &dev : cm108Ptt::list())
    {
      box->addItem(dev.path);
      box->setItemData(box->count()-1,dev.label,Qt::ToolTipRole);
    }
  if(!keep.isEmpty()) box->setCurrentText(keep);
}

void rigConfig::slotRescanCM108()
{
  fillCM108ComboBox();
}

// the CAT port and the PTT port are chosen from the same list
void rigConfig::slotRescanPorts()
{
  fillPortComboBox(ui->serialPortComboBox);
  fillPortComboBox(ui->pttSerialPortComboBox);
}

void rigConfig::slotEnableXMLRPC()
{
  ui->enableCATCheckBox->setChecked(false);
  ui->enablePTTCheckBox->setChecked(false);
  ui->enableCM108CheckBox->setChecked(false);
  getParams();
  applyXmlRpc();
}

// the XML-RPC server listens only while the setting is on (#220)
void rigConfig::applyXmlRpc()
{
  if(xmlIntfPtr) xmlIntfPtr->setServerEnabled(cp->enableXMLRPC,cp->XMLRPCPort);
}

void rigConfig::slotRestart()
{
  getParams();
  ui->restartPushButton->setStyleSheet(QString());
  ui->restartPushButton->setToolTip(QString());
  if(ui->enableCATCheckBox->isChecked())
    {
      // the radio may take a while to answer: the button says so until slotConnected()
      if(restartText.isEmpty()) restartText=ui->restartPushButton->text();
      restartPending=true;
      ui->restartPushButton->setText(tr("Connecting…"));
      ui->restartPushButton->setEnabled(false);
      rigController->init();
    }
  else
    {
      rigController->disable();
    }
}

void rigConfig::slotConnected()
{
  if(!restartPending) return;
  restartPending=false;
  ui->restartPushButton->setText(restartText);
  ui->restartPushButton->setEnabled(true);
  if(!rigController->initError.isEmpty())
    {
      ui->restartPushButton->setStyleSheet("background-color: red");
      ui->restartPushButton->setToolTip(rigController->initError);   // the reason, without a look into the log
    }
  else if(rigController->enabled()) ui->restartPushButton->setStyleSheet("background-color: green");
}


void rigConfig::slotCheckPTT0()
{
  checkPTT(0,ui->RTSCheckBox->isChecked());
}
void rigConfig::slotCheckPTT1()
{checkPTT(1,ui->DTRCheckBox->isChecked());
}
void rigConfig::slotCheckPTT2()
{
  checkPTT(2,ui->nRTSCheckBox->isChecked());
}
void rigConfig::slotCheckPTT3()
{
  checkPTT(3,ui->nDTRCheckBox->isChecked());
}

void rigConfig::checkPTT(int p,bool b)
{
  if(!b) return;
  switch (p)
    {
    case 0:
      setValue(false,ui->nRTSCheckBox);
    break;
    case 1:
      setValue(false,ui->nDTRCheckBox);
    break;
    case 2:
      setValue(false,ui->RTSCheckBox);
    break;
    case 3:
      setValue(false,ui->DTRCheckBox);
    break;
    }
}

