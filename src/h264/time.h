#pragma once
#include <stdint.h>
typedef long time_t;
struct timespec { time_t tv_sec; long tv_nsec; };
#ifdef __cplusplus
extern "C" {
#endif
time_t time(time_t *);
int clock_gettime(int, struct timespec *);
#ifdef __cplusplus
}
#endif
#define CLOCK_REALTIME 0
#define CLOCK_MONOTONIC 2
struct tm { int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst; long tm_gmtoff; const char *tm_zone; };
#ifdef __cplusplus
extern "C" {
#endif
struct tm *localtime(const time_t *);
size_t strftime(char *, size_t, const char *, const struct tm *);
#ifdef __cplusplus
}
#endif
