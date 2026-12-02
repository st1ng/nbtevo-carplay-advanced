#pragma once
#include <time.h>
struct timeval { time_t tv_sec; long tv_usec; };
#ifdef __cplusplus
extern "C" {
#endif
int gettimeofday(struct timeval *, void *);
#ifdef __cplusplus
}
#endif
