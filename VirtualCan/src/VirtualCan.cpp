#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <string>
#include <cctype>
#include "VirtualCan.h"

namespace {
constexpr uint32_t MAGIC=0x5643414E, VERSION=1, CLIENTS=32, QUEUE=256;
struct Slot { uint32_t pid, head, tail, dropped; VC_Frame frames[QUEUE]; };
struct Shared { uint32_t magic,version; Slot slots[CLIENTS]; };
std::string safeName(const char* s){std::string n=s&&*s?s:"Default"; if(n.size()>80)n.resize(80); for(char&c:n) if(!(isalnum((unsigned char)c)||c=='_'||c=='-')) c='_'; return n;}
thread_local char lastError[512]="";
void err(const char*s){snprintf(lastError,sizeof(lastError),"%s",s?s:"unknown error");}
}
struct VC_Handle { HANDLE mapping=nullptr, mutex=nullptr, event=nullptr; Shared* shared=nullptr; uint32_t slot=0; VC_Filter filters[VC_FILTER_MAX]{}; uint32_t filterCount=0; std::string base; };
extern "C" {
const char* VC_GetVersion(void){return "1.0.0";}
const char* VC_GetLastError(void){return lastError;}
VC_Status VC_Open(const char* bus, VC_Handle** out){
 if(!out){err("out_handle is null");return VC_ERR_ARGUMENT;} *out=nullptr;
 auto h=new VC_Handle; h->base="Local\\VirtualCan_"+safeName(bus);
 h->mapping=CreateFileMappingA(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,sizeof(Shared),(h->base+"_SHM").c_str());
 if(!h->mapping){err("CreateFileMapping failed");delete h;return VC_ERR_SYSTEM;}
 h->shared=(Shared*)MapViewOfFile(h->mapping,FILE_MAP_ALL_ACCESS,0,0,sizeof(Shared));
 h->mutex=CreateMutexA(nullptr,FALSE,(h->base+"_MUTEX").c_str());
 if(!h->shared||!h->mutex){err("MapView/CreateMutex failed");if(h->shared)UnmapViewOfFile(h->shared);if(h->mutex)CloseHandle(h->mutex);CloseHandle(h->mapping);delete h;return VC_ERR_SYSTEM;}
 WaitForSingleObject(h->mutex,INFINITE);
 if(h->shared->magic!=MAGIC||h->shared->version!=VERSION){ZeroMemory(h->shared,sizeof(Shared));h->shared->magic=MAGIC;h->shared->version=VERSION;}
 bool found=false;
 for(uint32_t i=0;i<CLIENTS;i++) {
   Slot &slot=h->shared->slots[i];
   if(slot.pid){HANDLE process=OpenProcess(SYNCHRONIZE,FALSE,slot.pid);if(!process||WaitForSingleObject(process,0)==WAIT_OBJECT_0)ZeroMemory(&slot,sizeof(Slot));if(process)CloseHandle(process);}
   if(!slot.pid&&!found){h->slot=i;found=true;}
 }
 if(!found){ReleaseMutex(h->mutex);err("No free client slots on bus");UnmapViewOfFile(h->shared);CloseHandle(h->mutex);CloseHandle(h->mapping);delete h;return VC_ERR_FULL;}
 h->shared->slots[h->slot].pid=GetCurrentProcessId(); ReleaseMutex(h->mutex);
 char ev[256];snprintf(ev,sizeof(ev),"%s_EVENT_%u",h->base.c_str(),h->slot);h->event=CreateEventA(nullptr,FALSE,FALSE,ev);
 if(!h->event){WaitForSingleObject(h->mutex,INFINITE);h->shared->slots[h->slot].pid=0;ReleaseMutex(h->mutex);UnmapViewOfFile(h->shared);CloseHandle(h->mutex);CloseHandle(h->mapping);delete h;err("CreateEvent failed");return VC_ERR_SYSTEM;}
 *out=h;return VC_OK;
}
VC_Status VC_Close(VC_Handle*h){if(!h)return VC_ERR_ARGUMENT;WaitForSingleObject(h->mutex,INFINITE);ZeroMemory(&h->shared->slots[h->slot],sizeof(Slot));ReleaseMutex(h->mutex);UnmapViewOfFile(h->shared);CloseHandle(h->event);CloseHandle(h->mutex);CloseHandle(h->mapping);delete h;return VC_OK;}
VC_Status VC_Send(VC_Handle*h,const VC_Frame*f){if(!h||!f||f->length>64||f->id>0x1FFFFFFF){err("Invalid handle/frame");return VC_ERR_ARGUMENT;}WaitForSingleObject(h->mutex,INFINITE);for(uint32_t i=0;i<CLIENTS;i++){if(i==h->slot||!h->shared->slots[i].pid)continue;Slot&s=h->shared->slots[i];uint32_t next=(s.head+1)%QUEUE;if(next==s.tail){s.tail=(s.tail+1)%QUEUE;s.dropped++;}VC_Frame copy=*f;copy.source_pid=GetCurrentProcessId();if(!copy.timestamp_us)copy.timestamp_us=GetTickCount64()*1000ULL;if(!h->shared->slots[i].pid)continue;s.frames[s.head]=copy;s.head=next;char ev[256];snprintf(ev,sizeof(ev),"%s_EVENT_%u",h->base.c_str(),i);HANDLE e=OpenEventA(EVENT_MODIFY_STATE,FALSE,ev);if(e){SetEvent(e);CloseHandle(e);}}ReleaseMutex(h->mutex);return VC_OK;}
static bool accept(VC_Handle*h,const VC_Frame&f){if(!h->filterCount)return true;for(uint32_t i=0;i<h->filterCount;i++){auto&a=h->filters[i];if((f.id&a.mask)==(a.id&a.mask)&&((f.flags&a.flags_mask)==(a.flags_value&a.flags_mask)))return true;}return false;}
VC_Status VC_Receive(VC_Handle*h,VC_Frame*out,uint32_t timeout){if(!h||!out)return VC_ERR_ARGUMENT;ULONGLONG start=GetTickCount64();for(;;){WaitForSingleObject(h->mutex,INFINITE);Slot&s=h->shared->slots[h->slot];while(s.tail!=s.head){VC_Frame f=s.frames[s.tail];s.tail=(s.tail+1)%QUEUE;if(accept(h,f)){*out=f;ReleaseMutex(h->mutex);return VC_OK;}}ReleaseMutex(h->mutex);ULONGLONG elapsed=GetTickCount64()-start;if(timeout!=INFINITE&&elapsed>=timeout)return VC_ERR_TIMEOUT;DWORD remain=timeout==INFINITE?INFINITE:(DWORD)(timeout-elapsed);WaitForSingleObject(h->event,remain);}}
VC_Status VC_SetFilters(VC_Handle*h,const VC_Filter*f,uint32_t n){if(!h||n>VC_FILTER_MAX||(!f&&n))return VC_ERR_ARGUMENT;h->filterCount=n;if(n)memcpy(h->filters,f,n*sizeof(VC_Filter));return VC_OK;}
VC_Status VC_ClearFilters(VC_Handle*h){if(!h)return VC_ERR_ARGUMENT;h->filterCount=0;return VC_OK;}
}
