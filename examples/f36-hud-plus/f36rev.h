// F36 HUD-only, local records. CLOCK_MONOTONIC milliseconds, wrapping at 32 bits.
#pragma once
#define REV_DATA "/dev/shmem/cpa-f36-rev.data"
#define REV_HOLD "/dev/shmem/cpa-f36-rev.idle"
#define REV_MAGIC 0x33564552u
struct RevData {
  unsigned magic, at;
  int rpm, gear, mode, nav;
  unsigned end;
};
static inline int revFresh(unsigned now, unsigned at, unsigned limit) {
  return now - at <= limit || at - now < 50;
}
static inline int revNumber(const char *s, const char *key) {
  for (; *s; ++s) {
    if (*s != '"') continue;
    unsigned i = 0;
    while (key[i] && s[i+1] == key[i]) ++i;
    if (key[i] || s[i+1] != '"') continue;
    const char *p = s+i+2;
    while (*p == ' ' || *p == '\t') ++p;
    if (*p++ != ':') return -1;
    while (*p == ' ' || *p == '\t') ++p;
    if (*p < '0' || *p > '9') return -1;
    int v = 0;
    while (*p >= '0' && *p <= '9') {
      v = v*10 + *p++ - '0';
      if (v > 16000) return -1;
    }
    if (*p == '.') {
      ++p;
      if (*p < '0' || *p > '9') return -1;
      while (*p >= '0' && *p <= '9') ++p;
    }
    while (*p == ' ' || *p == '\t') ++p;
    return *p == ',' || *p == '}' ? v : -1;
  }
  return -1;
}
