#ifndef RIGCONFIG_H
#define RIGCONFIG_H

#include "baseconfig.h"

class rigControl;
struct scatParams;


namespace Ui {
class rigConfig;
}

class rigConfig : public baseConfig
{
  Q_OBJECT
  
public:
  explicit rigConfig(QWidget *parent = 0);
  ~rigConfig();
  void attachRigController(rigControl *rigCtrl);
  void readSettings();
  void writeSettings();
  void getParams();
  void applyXmlRpc();
  void setParams();

public slots:
  void slotEnableCAT();
  void slotEnablePTT();
  void slotPortChanged();
  void slotEnableCM108();
  void slotRescanCM108();
  void slotEnableXMLRPC();
  void slotRestart();
  void slotRescanPorts();
  void slotCheckPTT0();
  void slotCheckPTT1();
  void slotCheckPTT2();
  void slotCheckPTT3();
  void slotConnected();   // the connection asked for with Restart CAT is there, or is not going to be
  
private:

  Ui::rigConfig *ui;
  scatParams *cp;
  rigControl *rigController;
  bool restartPending=false;   // Restart CAT was pressed: the button waits for the answer
  QString restartText;         // what the button says otherwise
  void checkPTT(int p,bool b);
  void fillCM108ComboBox();
};

#endif // RIGCONFIG_H
