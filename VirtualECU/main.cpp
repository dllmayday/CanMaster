#include <windows.h>
#include <cstdio>
#include <string>
#include <iostream>
#include "VirtualCan.h"
static volatile LONG g_stop=0;
static BOOL WINAPI onConsole(DWORD type){if(type==CTRL_C_EVENT||type==CTRL_BREAK_EVENT||type==CTRL_CLOSE_EVENT){InterlockedExchange(&g_stop,1);return TRUE;}return FALSE;}
int main(int argc,char**argv){std::string name=argc>1?argv[1]:"Default";VC_Handle*h=nullptr;if(VC_Open(name.c_str(),&h)!=VC_OK){std::cerr<<"VC_Open failed: "<<VC_GetLastError()<<"\n";return 2;}SetConsoleCtrlHandler(onConsole,TRUE);std::cout<<"VirtualECU connected to bus '"<<name<<"'. Press Ctrl+C to exit.\n";ULONGLONG last=GetTickCount64();uint8_t counter=0;while(!g_stop){VC_Frame f{};if(VC_Receive(h,&f,50)==VC_OK){std::cout<<"RX id=0x"<<std::hex<<f.id<<std::dec<<" len="<<(int)f.length<<" data=";for(int i=0;i<f.length;i++)printf("%02X ",f.data[i]);std::cout<<"\n";if(f.id==0x100){VC_Frame reply{};reply.id=0x101;reply.length=reply.dlc=2;reply.data[0]=0x5A;reply.data[1]=f.length?f.data[0]:0;VC_Send(h,&reply);}}if(GetTickCount64()-last>=100){last=GetTickCount64();VC_Frame beat{};beat.id=0x700;beat.length=beat.dlc=2;beat.data[0]=counter++;beat.data[1]=0xA5;VC_Send(h,&beat);}}VC_Close(h);std::cout<<"VirtualECU disconnected.\n";return 0;}
