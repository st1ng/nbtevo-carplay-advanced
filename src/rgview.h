/* rgview.h — the iPhone's current route guidance as librghook.so (src/rghook.c, C) hands it to its KOMBI sender
   (src/rgkombi.cpp, kombi.h) and to the clusterhud client (src/rgchs.c): the same fields hud.h reads from the routeguidance file,
   taken under rghook's lock. */
#ifndef RGVIEW_H
#define RGVIEW_H

#ifdef __cplusplus
extern "C" {
#endif

struct rg_lane { unsigned status, na; int hl, ang[4]; };   /* status 0 not good, 1 good, 2 preferred; hl 1000 = none */
struct rg_view {
  int active, hold;              /* a maneuver on an active route (route state 1, 5, 6); Loading / Locating (3, 4): keep the last */
  unsigned index, type, side;    /* maneuver index, iAP2 maneuver type, driving side (1 = left-hand traffic) */
  int angle;                     /* exit angle, positive = right */
  unsigned dist, units;          /* metres to the maneuver, iAP2 units of the iPhone's text (0 km, 1 mi, 2 m, 3 yd, 4 ft) */
  char dist_s[32], road[128];    /* the iPhone's distance text ("450 m"), the maneuver's road (else the current road) */
  unsigned char roadfb;          /* 1 = road is the current road (the maneuver names none): it changes as the car drives */
  char exitno[16];               /* the maneuver's exit number (ExitInfo, else "Take exit 23B" -> "23B"), "" = none */
  unsigned nl;                   /* lanes the iPhone shows now, left to right */
  struct rg_lane lanes[8];
  unsigned rs;                   /* the route state as the iPhone sent it (0 none, 1 set, 2 arrived, 3 loading, 4 locating, 5 rerouting,
                                    6 proceed to route) */
  unsigned known;                /* 1 = the current maneuver's own data (0x5202) arrived */
  unsigned lane_index;           /* the iPhone's current lane guidance index */
  unsigned next_known;           /* 1 = the iPhone lists a maneuver after this one now, and its data arrived (1.5.4): */
  unsigned next_type, next_side; /* as type, side, angle */
  int next_angle;
  char next_dist_s[32], next_road[128]; /* from the current maneuver to it, in the iPhone's units ("" = not sent: Google Maps); its road */
#ifdef RGHOOK_CHS /* appended for the clusterhud client (src/rgchs.c); only that build has them, so the other builds stay byte for byte as they were */
  unsigned jtype, nang;          /* the maneuver's JunctionType (0 intersection, 1 roundabout), roads of the junction in ang[] */
  int ang[8];                    /* the junction's roads, degrees, as the exit angle (positive = right) */
  unsigned step_m;               /* the maneuver's step length in metres (0x5202 field 5), 0 = unknown */
  unsigned rem;                  /* distance remaining to the destination in metres (0x5201 field 7), 0 = unknown */
  char curroad[128];             /* the road driven now (0x5201 field 3), "" = unknown */
  char desc[128];                /* the maneuver's description (0x5202 field 2): hud.h's street line when no road is named */
#endif
};

int rg_view_get(struct rg_view *v);                        /* rghook.c: 1 = guidance state filled in, 0 = none yet */
int rg_file_read(const char *path, char *buf, unsigned cap); /* rghook.c: bytes read (NUL-terminated), -1 = no file */
int rg_file_write(const char *path, const char *text);     /* rghook.c: 0 ok */
void rg_file_unlink(const char *path);
long rg_fd_read(int fd, void *buf, unsigned n);            /* rghook.c: libc's read() (this library's own read() is the hook) */
void rg_log_line(const char *s);                           /* rghook.c: one line to rghook.log */
int rg_lower_priority(int max);                            /* rghook.c: the calling thread's priority to at most max; the old one */
int rg_debug_log(void);                                    /* rghook.c: 1 = switch debug_log set (per-event lines), read once */
int rg_switch(const char *name);                           /* rghook.c: 1 = the switch file is in the settings folder (read now) */
unsigned rg_start(void);                                   /* rghook.c: rg_ms when mm-ipod started */
unsigned rg_ms(void);                                      /* rghook.c: CLOCK_MONOTONIC in ms (0 = no clock) */
/* rgusb.cpp: "Save logs to USB" from mm-ipod where the menu plugin does not copy (usblog.h); rghook.c's weak stand-in does nothing */
void rgu_start(void);
void rgk_kick(void);                                       /* rgkombi.cpp: guidance arrived; starts the KOMBI worker once */
void rgh_kick(void);                                       /* rghud.cpp: guidance arrived; starts the MOST HUD drawing once */
void rgc_kick(void);                                       /* rgchs.c: guidance arrived; starts the clusterhud client once */
/* rghook.c: once per mm-ipod, a watcher removes its session's route file when its pid ends. Drawing variants also run libcpprobe.so
   with CPM_CLEAR=<pid> to clear arrows whose markers still name that pid. */
int rg_watch_once(void);                                   /* 1 only after successful spawn; 0 = do not publish/draw yet */
#define RG_KOMBI_MARKER "/dev/shmem/carplaymenu-kombi.shown"
#define RG_MOST_MARKER "/dev/shmem/carplaymenu-most.shown"
/* rgchs.c (librghook-chs.so): holds mm-ipod's pid while the clusterhud service answers this client; gone when it does not (or the
   session ended). Nothing in this project reads it yet: it is what a plugin that draws itself would check (AGENTS.md, "clusterhud"). */
#define RG_CHS_MARKER "/dev/shmem/carplaymenu-chs.active"
#ifdef RGHOOK_CHS
/* rgaddon.c (librghook-chs.so): the first renderer addon's junction picture (docs/ADDONS.md), looked for once per process; 0 = none */
struct cpa_junction;
const struct cpa_junction *rga_junction(void);
#endif

#ifdef __cplusplus
}
#endif

#endif
