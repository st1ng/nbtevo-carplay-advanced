// The OpenH264 decoder on one thread (the HUD video player decodes on its own loop): WelsThreadLib without threads. Mutexes and events
// do nothing (nothing runs in parallel), creating a thread fails (the decoder then stays single-threaded), one logical CPU.
// Trace output (fprintf / vfprintf to stderr) goes nowhere: no stdio object of the unit's libc is touched.
#include "WelsThreadLib.h"
#include <stdio.h>
WELS_THREAD_ERROR_CODE WelsMutexInit(WELS_MUTEX *) { return WELS_THREAD_ERROR_OK; }
WELS_THREAD_ERROR_CODE WelsMutexLock(WELS_MUTEX *) { return WELS_THREAD_ERROR_OK; }
WELS_THREAD_ERROR_CODE WelsMutexUnlock(WELS_MUTEX *) { return WELS_THREAD_ERROR_OK; }
WELS_THREAD_ERROR_CODE WelsMutexDestroy(WELS_MUTEX *) { return WELS_THREAD_ERROR_OK; }
WELS_THREAD_ERROR_CODE WelsEventOpen(WELS_EVENT *, const char *) { return WELS_THREAD_ERROR_OK; }
WELS_THREAD_ERROR_CODE WelsEventClose(WELS_EVENT *, const char *) { return WELS_THREAD_ERROR_OK; }
WELS_THREAD_ERROR_CODE WelsEventSignal(WELS_EVENT *, WELS_MUTEX *, int *) { return WELS_THREAD_ERROR_OK; }
WELS_THREAD_ERROR_CODE WelsEventWait(WELS_EVENT *, WELS_MUTEX *, int &) { return WELS_THREAD_ERROR_OK; }
WELS_THREAD_ERROR_CODE WelsEventWaitWithTimeOut(WELS_EVENT *, uint32_t, WELS_MUTEX *) { return WELS_THREAD_ERROR_OK; }
WELS_THREAD_ERROR_CODE WelsMultipleEventsWaitSingleBlocking(uint32_t, WELS_EVENT *, WELS_EVENT *, WELS_MUTEX *) { return WELS_THREAD_ERROR_GENERAL; }
WELS_THREAD_ERROR_CODE WelsThreadCreate(WELS_THREAD_HANDLE *, LPWELS_THREAD_ROUTINE, void *, WELS_THREAD_ATTR) { return WELS_THREAD_ERROR_GENERAL; }
WELS_THREAD_ERROR_CODE WelsThreadSetName(const char *) { return WELS_THREAD_ERROR_OK; }
WELS_THREAD_ERROR_CODE WelsThreadJoin(WELS_THREAD_HANDLE) { return WELS_THREAD_ERROR_OK; }
WELS_THREAD_HANDLE WelsThreadSelf() { return 0; }
WELS_THREAD_ERROR_CODE WelsQueryLogicalProcessInfo(WelsLogicalProcessInfo *p) { p->ProcessorCount = 1; return WELS_THREAD_ERROR_OK; }
void WelsSleep(uint32_t) {}
extern "C" {
int __cpa_vfprintf(FILE *, const char *, va_list) { return 0; }
int __cpa_fprintf(FILE *, const char *, ...) { return 0; }
int __cpa_printf(const char *, ...) { return 0; }
}
// wels_decoder_thread.cpp (the decoder's own events, semaphores and threads) without threads: every call reports failure or does
// nothing; with no thread created, the decoder never waits on them
#include "wels_decoder_thread.h"
int32_t GetCPUCount() { return 1; }
int EventCreate(SWelsDecEvent *, int, int) { return -1; }
void EventPost(SWelsDecEvent *) {}
int EventWait(SWelsDecEvent *, int32_t) { return -1; }
void EventReset(SWelsDecEvent *) {}
void EventDestroy(SWelsDecEvent *) {}
int SemCreate(SWelsDecSemphore *, long, long) { return -1; }
int SemWait(SWelsDecSemphore *, int32_t) { return -1; }
void SemRelease(SWelsDecSemphore *, long *) {}
void SemDestroy(SWelsDecSemphore *) {}
int ThreadCreate(SWelsDecThread *, LPWELS_THREAD_ROUTINE, void *) { return -1; }
int ThreadWait(SWelsDecThread *) { return -1; }
