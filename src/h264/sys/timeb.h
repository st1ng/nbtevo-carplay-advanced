#pragma once
#include <time.h>
struct timeb { time_t time; unsigned short millitm; short timezone, dstflag; };
#ifdef __cplusplus
extern "C" {
#endif
int ftime(struct timeb *);
#ifdef __cplusplus
}
#endif
