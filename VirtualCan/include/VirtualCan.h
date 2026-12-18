#pragma once
#include <stdint.h>
#ifdef _WIN32
# ifdef VIRTUALCAN_BUILD
#  define VC_API __declspec(dllexport)
# else
#  define VC_API __declspec(dllimport)
# endif
#else
# define VC_API
#endif
#ifdef __cplusplus
extern "C" {
#endif
#define VC_MAX_DATA 64
#define VC_FILTER_MAX 32
typedef enum VC_Status { VC_OK=0, VC_ERR_ARGUMENT=-1, VC_ERR_SYSTEM=-2, VC_ERR_FULL=-3, VC_ERR_TIMEOUT=-4, VC_ERR_NOT_OPEN=-5 } VC_Status;
typedef enum VC_FrameFlags { VC_FLAG_EXT=1, VC_FLAG_RTR=2, VC_FLAG_FD=4, VC_FLAG_BRS=8, VC_FLAG_ESI=16 } VC_FrameFlags;
typedef struct VC_Frame { uint32_t id; uint8_t flags; uint8_t dlc; /* v1: payload byte count */ uint8_t length; uint8_t reserved; uint8_t data[VC_MAX_DATA]; uint64_t timestamp_us; uint32_t source_pid; uint32_t reserved2; } VC_Frame;
typedef struct VC_Filter { uint32_t id; uint32_t mask; uint8_t flags_mask; uint8_t flags_value; } VC_Filter;
typedef struct VC_Handle VC_Handle;
VC_API const char* VC_GetVersion(void);
VC_API VC_Status VC_Open(const char* bus_name, VC_Handle** out_handle);
VC_API VC_Status VC_Close(VC_Handle* handle);
VC_API VC_Status VC_Send(VC_Handle* handle, const VC_Frame* frame);
VC_API VC_Status VC_Receive(VC_Handle* handle, VC_Frame* out_frame, uint32_t timeout_ms);
VC_API VC_Status VC_SetFilters(VC_Handle* handle, const VC_Filter* filters, uint32_t count);
VC_API VC_Status VC_ClearFilters(VC_Handle* handle);
VC_API const char* VC_GetLastError(void);
#ifdef __cplusplus
}
#endif
