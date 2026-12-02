#pragma once
#include "_qnx.h"
/* no stdio object of the unit's libc is touched: trace output goes to a no-op (src/h264/threads.cpp) */
#define stderr ((FILE *)0)
#define stdout ((FILE *)0)
#define vfprintf __cpa_vfprintf
#define fprintf __cpa_fprintf
#define printf __cpa_printf
#ifdef __cplusplus
extern "C" {
#endif
int __cpa_vfprintf(FILE *, const char *, va_list);
int __cpa_fprintf(FILE *, const char *, ...);
int __cpa_printf(const char *, ...);
#ifdef __cplusplus
}
#endif
