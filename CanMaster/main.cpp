#include <QApplication>
#include <QMainWindow>
#include <QComboBox>
#include <QPushButton>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QTableWidget>
#include <QHeaderView>
#include <QFileDialog>
#include <QMessageBox>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QTimer>
#include <QDoubleValidator>
#include <QDateTime>
#include <QThread>
#include <atomic>
#include <cmath>
#include <cstring>
#include <thread>
#include <memory>
#include "VirtualCan.h"
#include "dbc/DbcDatabase.h"

using namespace as::dbc;
static bool putSignal(QByteArray &bytes,const Signal&s,double physical){
 if(s.length<1||s.length>64)return false; double rv=(physical-s.offset)/s.factor; if(!std::isfinite(rv))return false; quint64 raw=(quint64)(qint64)llround(rv); int n=bytes.size()*8;
 for(int i=0;i<s.length;i++){int pos;if(s.isBigEndian()){int b=s.startBit;for(int k=0;k<i;k++)b=(b%8==0)?b+15:b-1;pos=b;}else pos=s.startBit+i;if(pos<0||pos>=n)return false;int bit=s.isBigEndian()?((raw>>(s.length-1-i))&1):((raw>>i)&1);int byte=pos/8,bitInByte=s.isBigEndian()?7-(pos%8):pos%8;unsigned char v=(unsigned char)bytes[byte];v=(unsigned char)((v&~(1u<<bitInByte))|(bit<<bitInByte));bytes[byte]=(char)v;}return true;
}
class MainWindow:public QMainWindow{Q_OBJECT
 VC_Handle*bus=nullptr; DbcDatabase dbc; std::atomic_bool running{false};std::thread rx;
 QComboBox *busName,*frameType,*msgBox;QLineEdit *idEdit,*dataEdit,*sigEdit,*valueEdit;QPlainTextEdit*log;QTableWidget*table;QPushButton*sendBtn;
 void addLog(QString s){log->appendPlainText(QDateTime::currentDateTime().toString("hh:mm:ss.zzz ")+s);}
 void loadDbc(){QString p=QFileDialog::getOpenFileName(this,"导入 DBC",{},"DBC (*.dbc)");if(p.isEmpty())return;if(!dbc.loadFromFile(p)){QMessageBox::critical(this,"DBC 导入失败",dbc.lastError());return;}msgBox->clear();for(auto&m:dbc.messages())msgBox->addItem(QString("%1 %2").arg(m.idText(),m.name),m.id);addLog(QString("DBC 已导入：%1 条报文").arg(dbc.messages().size()));}
 void send(){VC_Frame f{};bool ok=false;f.id=idEdit->text().toUInt(&ok,0);if(!ok){addLog("CAN ID 格式错误");return;}f.flags=frameType->currentData().toUInt();QByteArray d=QByteArray::fromHex(dataEdit->text().toLatin1());if(d.size()>64){addLog("数据长度超过 64 字节");return;}f.length=(uint8_t)d.size();f.dlc=f.length;memcpy(f.data,d.constData(),d.size());if(VC_Send(bus,&f)!=VC_OK)addLog(QString("发送失败：%1").arg(VC_GetLastError()));else addLog(QString("TX %1 [%2] %3").arg(QString::number(f.id,16).toUpper()).arg(f.length).arg(QString(dataEdit->text())));}
 void sendByDbc(){int idx=msgBox->currentIndex();if(idx<0||!dbc.isLoaded())return;const Message*m=dbc.messageById(msgBox->currentData().toUInt(),false);if(!m){for(auto&x:dbc.messages())if(x.id==msgBox->currentData().toUInt()){m=&x;break;}}if(!m)return;QByteArray data(m->dlc,'\0');if(m->isFd&&data.size()>64)data.resize(64);if(!sigEdit->text().isEmpty()){const Signal*s=m->findSignal(sigEdit->text());bool ok=false;double v=valueEdit->text().toDouble(&ok);if(!s||!ok||!putSignal(data,*s,v)){addLog("DBC 信号编码失败：检查信号名、数值、位长度或 DLC");return;}}VC_Frame f{};f.id=m->id;f.flags=(m->isExtended?VC_FLAG_EXT:0)|(m->isFd?VC_FLAG_FD:0);f.length=data.size();f.dlc=f.length;memcpy(f.data,data.constData(),data.size());if(VC_Send(bus,&f)==VC_OK)addLog(QString("DBC TX %1 %2").arg(m->name,QString(data.toHex(' ').toUpper())));else addLog(VC_GetLastError());}
 void receiveLoop(){while(running){VC_Frame f{};if(VC_Receive(bus,&f,100)==VC_OK){QMetaObject::invokeMethod(this,[this,f]{QString bytes=QString::fromLatin1(QByteArray((const char*)f.data,f.length).toHex(' ').toUpper());QString desc;if(dbc.isLoaded()){auto r=dbc.decode(f.id,(f.flags&VC_FLAG_EXT)!=0,(const quint8*)f.data,f.length);if(r.ok){for(auto&s:r.signalValues)desc+=QString(" %1=%2%3").arg(s.name,formatNumber(s.physical),s.unit);}}int row=table->rowCount();table->insertRow(row);QStringList cols{QDateTime::currentDateTime().toString("hh:mm:ss.zzz"),QString("0x%1").arg(f.id,0,16).toUpper(),(f.flags&VC_FLAG_FD)?"CAN FD":"CAN",QString::number(f.length),bytes,desc};for(int c=0;c<cols.size();c++)table->setItem(row,c,new QTableWidgetItem(cols[c]));if(row>2000)table->removeRow(0);addLog(QString("RX 0x%1 %2").arg(f.id,0,16).arg(desc));},Qt::QueuedConnection);}}}
public:MainWindow(){setWindowTitle("Virtual CAN - CanMaster");resize(1100,700);auto*w=new QWidget;auto*v=new QVBoxLayout(w);auto*top=new QHBoxLayout;busName=new QComboBox;busName->setEditable(true);busName->addItem("Default");top->addWidget(new QLabel("总线"));top->addWidget(busName);auto*connectBtn=new QPushButton("连接总线");top->addWidget(connectBtn);auto*dbcBtn=new QPushButton("导入 DBC");top->addWidget(dbcBtn);v->addLayout(top);
 auto*sendRow=new QHBoxLayout;frameType=new QComboBox;frameType->addItem("CAN",0);frameType->addItem("CAN 扩展帧",VC_FLAG_EXT);frameType->addItem("CAN FD",VC_FLAG_FD);frameType->addItem("CAN FD 扩展帧",VC_FLAG_FD|VC_FLAG_EXT);idEdit=new QLineEdit("0x123");dataEdit=new QLineEdit("01 02 03 04");sendRow->addWidget(frameType);sendRow->addWidget(new QLabel("ID"));sendRow->addWidget(idEdit);sendRow->addWidget(new QLabel("Data HEX"));sendRow->addWidget(dataEdit);sendBtn=new QPushButton("发送原始报文");sendRow->addWidget(sendBtn);v->addLayout(sendRow);
 auto*dbcrow=new QHBoxLayout;msgBox=new QComboBox;sigEdit=new QLineEdit;sigEdit->setPlaceholderText("信号名");valueEdit=new QLineEdit;valueEdit->setPlaceholderText("物理值");auto*dbcSend=new QPushButton("按 DBC 发送");dbcrow->addWidget(msgBox,3);dbcrow->addWidget(sigEdit,2);dbcrow->addWidget(valueEdit,1);dbcrow->addWidget(dbcSend);v->addLayout(dbcrow);
 table=new QTableWidget(0,6);table->setHorizontalHeaderLabels({"时间","CAN ID","类型","长度","数据","DBC 信号解码"});table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);table->horizontalHeader()->setStretchLastSection(true);v->addWidget(table,4);log=new QPlainTextEdit;log->setReadOnly(true);v->addWidget(log,1);setCentralWidget(w);
 connect(connectBtn,&QPushButton::clicked,this,[this,connectBtn]{if(!bus){QByteArray n=busName->currentText().toLocal8Bit();auto r=VC_Open(n.constData(),&bus);if(r!=VC_OK){addLog(VC_GetLastError());return;}running=true;rx=std::thread([this]{receiveLoop();});connectBtn->setText("断开总线");addLog("总线已连接");}else{running=false;if(rx.joinable())rx.join();VC_Close(bus);bus=nullptr;connectBtn->setText("连接总线");addLog("总线已断开");}});connect(dbcBtn,&QPushButton::clicked,this,[this]{loadDbc();});connect(sendBtn,&QPushButton::clicked,this,[this]{if(bus)send();});connect(dbcSend,&QPushButton::clicked,this,[this]{if(bus)sendByDbc();});connect(msgBox,&QComboBox::currentIndexChanged,this,[this](int i){if(i<0||!dbc.isLoaded())return;for(auto&m:dbc.messages())if(m.id==msgBox->currentData().toUInt()){sigEdit->setText(m.signalList.isEmpty()?"":m.signalList.first().name);break;}});}
 ~MainWindow(){if(bus){running=false;if(rx.joinable())rx.join();VC_Close(bus);}}
};
#include "main.moc"
int main(int argc,char**argv){QApplication app(argc,argv);MainWindow w;w.show();return app.exec();}
