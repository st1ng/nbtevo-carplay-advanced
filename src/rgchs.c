/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* rgchs.c — part of librghook-chs.so (rghook.c built with RGHOOK_CHS). EXPERIMENTAL.

   The CarPlay directions as a client of the clusterhud service (MIT, a separate project): this file turns the iPhone's route
   guidance (struct rg_view, rgview.h) into struct chs_guidance and hands it to the service, which owns every output to the cluster and
   the HUD and decides who is shown where. This build draws nothing itself: no MOST client, no SOME/IP.

   Built in: build.sh compiles the client library from a clusterhud checkout ($CLUSTERHUD_SRC) into this object: the .c files of src/client,
   src/maneuver/maneuver.c (chs_from_iap2) and src/port/chs_aeabi.c (the hidden __aeabi_mem* copies, linked once: rghook.c has none).
   The client allocates once in chs_open and never blocks.

   * rghook.c calls rgc_kick() after every route-guidance message; the first starts one worker thread (priority 10 at most, as the
     KOMBI worker's: mm-ipod's own threads must never wait on it).
   * Every 250 ms the worker takes rg_view_get(), maps it (rgchs_map below), and calls chs_guidance() when the content changed and once
     a second as a keep-alive; chs_poll() runs every cycle (the session's heartbeat, the events).
   * Claims GUIDANCE on both displays; the service decides which shows it (BMW's own navigation first, then the user's order). The
     events OWNED / PREEMPTED / RESUMED / FACTORY / RESTARTED are logged to rghook.log.
   * No service: chs_open starts it from $CLUSTERHUD_HOME if it is installed. When chs_poll reports CHS_E_NOSVC for more than 10 s the
     worker stops quietly (the routeguidance file is written as always, so a plugin that draws from it is unaffected).
   * The end of the route is the iPhone's: state 0 for longer than 8 s (shorter gaps are the iPhone's reset between a reroute and the
     new route: the picture stays) or no maneuver left sends CHS_NAV_INACTIVE; "arrived" is shown for 10 s first. When mm-ipod ends
     (one CarPlay session) the destructor sends INACTIVE and closes the session; if it never runs, the service drops the session
     itself (its pid is gone: within a second; 3 s of silence at the latest).

   Lane mapping (angles as the exit angle: 0 straight on, positive to the right, the iPhone's LaneGuidanceInformation): the ranges are
   those the HUD drawing uses (hudshapes.h laneKind), with the turn split into turn and sharp turn:
       |a| <= 20   CHS_LANE_STRAIGHT
       21..59      CHS_LANE_SLIGHT_LEFT / _RIGHT (by sign)
       60..119     CHS_LANE_LEFT / _RIGHT
       120..159    CHS_LANE_SHARP_LEFT / _RIGHT
       >= 160      CHS_LANE_UTURN_LEFT / _RIGHT; exactly +-180 goes to the driving side's U-turn side (left in right-hand traffic)
   shapes = every angle of the lane and its highlighted angle; take = the shape of the highlighted angle when the iPhone names one, else
   (the lane is "good" or "preferred") of the angle nearest the maneuver's exit angle; 0 for a lane that is not good. */
#include "chs_port.h"
#include "clusterhud.h"
#include "rgview.h"

#ifdef CHS_HOST
#include <pthread.h>
typedef pthread_t rgc_thr;
#else
extern int pthread_create(int *, const void *, void *(*)(void *), void *);
typedef int rgc_thr;
#endif

#define RGC_CYCLE_US 250000u
#define RGC_KEEPALIVE_MS 1000u
#define RGC_NOSVC_MS 10000u  /* the service never answered: give up */
#define RGC_GAP_MS 8000u     /* route state 0 / no maneuver this long ends the route (the iPhone's resets are shorter) */
#define RGC_ARRIVED_MS 10000u /* "arrived" stays this long, then the area is given back */

/* ---------------------------------------------------------------- the mapping (pure: no I/O, host-tested) */

static void rgc_copy(char *d, unsigned cap, const char *s) {
  unsigned k = 0;
  while (s[k] && k + 1 < cap) {
    d[k] = s[k];
    k++;
  }
  d[k] = 0;
}

/* "450 m" -> "450", "1.4 km" -> "1.4": the number as the phone words it; "" when the text starts with none (the service then
   formats distance_m itself) */
static void rgc_number(char *d, unsigned cap, const char *s) {
  unsigned k = 0;
  while (s[k] && k + 1 < cap && ((s[k] >= '0' && s[k] <= '9') || s[k] == '.' || s[k] == ','))
    d[k] = s[k], k++;
  d[k] = 0;
}

/* iAP2 units of the phone's text (0 km, 1 mi, 2 m, 3 yd, 4 ft, rghook.c fmt_dist) */
static uint8_t rgc_unit(unsigned u) {
  switch (u) {
    case 0: return CHS_UNIT_KM;
    case 1: return CHS_UNIT_MI;
    case 2: return CHS_UNIT_M;
    case 3: return CHS_UNIT_YD;
    case 4: return CHS_UNIT_FT;
    default: return CHS_UNIT_NONE;
  }
}

static int rgc_norm(int a) { /* -180..180 */
  while (a > 180) a -= 360;
  while (a < -180) a += 360;
  return a;
}

/* one lane arrow for a way out of the lane: the ranges in the header comment */
static uint16_t rgc_shape(int a, unsigned side) {
  int m;
  a = rgc_norm(a);
  m = a < 0 ? -a : a;
  if (m <= 20) return CHS_LANE_STRAIGHT;
  if (m < 60) return a < 0 ? CHS_LANE_SLIGHT_LEFT : CHS_LANE_SLIGHT_RIGHT;
  if (m < 120) return a < 0 ? CHS_LANE_LEFT : CHS_LANE_RIGHT;
  if (m < 160) return a < 0 ? CHS_LANE_SHARP_LEFT : CHS_LANE_SHARP_RIGHT;
  if (m == 180) return side == 1 ? CHS_LANE_UTURN_RIGHT : CHS_LANE_UTURN_LEFT;
  return a < 0 ? CHS_LANE_UTURN_LEFT : CHS_LANE_UTURN_RIGHT;
}

static void rgc_lanes(const struct rg_view *v, struct chs_guidance *g) {
  unsigned i, j;
  for (i = 0; i < v->nl && i < 8; i++) {
    const struct rg_lane *L = &v->lanes[i];
    uint16_t shapes = 0, take = 0;
    int best = 1000;
    for (j = 0; j < L->na && j < 4; j++)
      shapes |= rgc_shape(L->ang[j], v->side);
    if (L->hl != 1000)
      shapes |= rgc_shape(L->hl, v->side);
    if (!shapes) /* a lane with no angle at all is a plain straight lane */
      shapes = CHS_LANE_STRAIGHT;
    if (L->status != 0) {
      if (L->hl != 1000) {
        take = rgc_shape(L->hl, v->side);
      } else {
        for (j = 0; j < L->na && j < 4; j++) { /* the way nearest the maneuver's exit angle */
          int d = rgc_norm(L->ang[j] - v->angle);
          if (d < 0) d = -d;
          if (d < best) best = d, take = rgc_shape(L->ang[j], v->side);
        }
        if (!take) take = shapes;
      }
    }
    g->lanes[i].shapes = shapes;
    g->lanes[i].take = take;
  }
  g->n_lanes = (uint8_t)(v->nl < 8 ? v->nl : 8);
}

/* The view as struct chs_guidance. have = rg_view_get()'s result. Returns the CHS_NAV_* state it filled: INACTIVE when there is no
   route or no current maneuver (the caller decides how long a gap lasts); Loading / Locating (route state 3, 4) keep the last
   maneuver the view still holds and stay ACTIVE. index is the iPhone's maneuver index (the worker numbers pictures itself). */
int rgchs_map(const struct rg_view *v, int have, struct chs_guidance *g) {
  unsigned i;
  memset(g, 0, sizeof *g);
  g->raw_type = 0xFFFF;
  g->source = CHS_NAVSRC_IAP2;
  g->side = (uint8_t)(v->side == 1 ? 1 : 0);
  if (!have || v->rs == 0) {
    g->state = CHS_NAV_INACTIVE;
    return CHS_NAV_INACTIVE;
  }
  g->state = v->rs == 2 ? CHS_NAV_ARRIVED : v->rs == 5 ? CHS_NAV_REROUTING : CHS_NAV_ACTIVE;
  g->index = v->index;
  if (v->known) { /* the maneuver's own data (0x5202) arrived; before that its type is a guess */
    chs_from_iap2(g, (uint16_t)v->type, (int16_t)v->angle, (uint8_t)(v->side == 1 ? 1 : 0));
    if (g->maneuver == CHS_MAN_NONE) /* a type the table does not know: keep the number for the logs */
      g->raw_type = (uint16_t)v->type;
  }
  if (v->jtype == 1)
    g->junction = 1;
  for (i = 0; i < v->nang && i < 8; i++)
    g->angles[i] = (int16_t)v->ang[i];
  g->n_angles = (uint8_t)(v->nang < 8 ? v->nang : 8);
  g->distance_m = v->dist;
  g->step_m = v->step_m;
  g->dest_m = v->rem;
  g->dist_unit = rgc_unit(v->units);
  rgc_number(g->dist_text, sizeof g->dist_text, v->dist_s);
  /* the maneuver's road; when it names none, rghook.c hands over the road driven now there, as the HUD shows it */
  rgc_copy(g->road, sizeof g->road, v->road);
  rgc_copy(g->now_road, sizeof g->now_road, v->curroad[0] ? v->curroad : v->roadfb ? v->road : "");
  rgc_lanes(v, g);
  return g->state;
}

/* ---------------------------------------------------------------- the worker */

static volatile int rgc_started, rgc_stop, rgc_done;
static chs_t *rgc_c;

static unsigned rgc_now_ms(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (unsigned)t.tv_sec * 1000u + (unsigned)(t.tv_nsec / 1000000);
}

static const char *rgc_ev_name(int t) {
  switch (t) {
    case CHS_EV_OWNED: return "OWNED";
    case CHS_EV_PREEMPTED: return "PREEMPTED";
    case CHS_EV_RESUMED: return "RESUMED";
    case CHS_EV_FACTORY: return "FACTORY";
    case CHS_EV_CAPS_CHANGED: return "CAPS_CHANGED";
    case CHS_EV_RESTARTED: return "RESTARTED";
    case CHS_EV_REFUSED: return "REFUSED";
    default: return "?";
  }
}

static void rgc_log(const char *what, const struct chs_event *ev) {
  char b[120];
  snprintf(b, sizeof b, "chs: %s %s display %u area %u detail %u app '%s'", what, rgc_ev_name(ev->type), (unsigned)ev->display,
           (unsigned)ev->area, (unsigned)ev->detail, ev->app);
  rg_log_line(b);
}

static void rgc_marker(int on) {
  static int has;
  char m[16];
  if (on == has)
    return;
  has = on;
  if (on) {
    snprintf(m, sizeof m, "%d\n", getpid());
    rg_file_write(RG_CHS_MARKER, m);
  } else {
    rg_file_unlink(RG_CHS_MARKER);
  }
}

static void rgc_finish(int sent_active) {
  if (rgc_c) {
    if (sent_active) {
      struct chs_guidance g;
      memset(&g, 0, sizeof g);
      g.raw_type = 0xFFFF;
      g.state = CHS_NAV_INACTIVE;
      chs_guidance(rgc_c, &g);
      struct chs_event ev;
      chs_poll(rgc_c, &ev); /* lets the datagram go out before the session ends */
    }
    chs_close(rgc_c);
    rgc_c = 0;
  }
  rgc_marker(0);
}

static void *rgc_worker(void *arg) {
  struct rg_view v;
  struct chs_guidance g, last;
  struct chs_event ev;
  unsigned now, nosvc_since = 0, last_send = 0, claim_ms = 0, gap_since = 0, arrived_since = 0, index = 0, last_key = 0xFFFFFFFFu;
  int have_last = 0, sent_active = 0, arrived_over = 0, nosvc = 0, claim_tried = 0, claimed[CHS_DISPLAYS] = {0, 0}, n, d;
  (void)arg;
  rg_lower_priority(10);
  rgc_c = chs_open("carplay", CHS_ABI);
  if (!rgc_c) {
    rg_log_line("chs: chs_open failed: the clusterhud client is off for this session");
    rgc_done = 1;
    return 0;
  }
  rg_log_line("chs: CarPlay directions through the clusterhud service (this build draws nothing itself)");
  memset(&last, 0, sizeof last);
  for (;;) {
    int have = rg_view_get(&v), st, fresh = 1;
    now = rgc_now_ms();
    if (rgc_stop)
      break;

    /* the session: events, heartbeat */
    for (;;) {
      n = chs_poll(rgc_c, &ev);
      if (n > 0) {
        if (rg_debug_log() || ev.type != CHS_EV_CAPS_CHANGED)
          rgc_log("event", &ev);
        if (ev.type == CHS_EV_RESTARTED)
          last_send = 0; /* the library resent its copy; the present state goes out again at once */
        if (ev.type == CHS_EV_CAPS_CHANGED)
          claimed[0] = claimed[1] = 0; /* a claim refused before may be possible now */
        nosvc = 0;
        continue;
      }
      if (n == CHS_E_NOSVC) {
        if (!nosvc) {
          nosvc = 1;
          nosvc_since = now;
        }
      } else if (n >= 0) {
        nosvc = 0;
      }
      break;
    }
    if (nosvc && now - nosvc_since > RGC_NOSVC_MS) {
      rg_log_line("chs: the clusterhud service does not answer (not installed?): stopping; the routeguidance file is written as always");
      break;
    }
    if (nosvc)
      rgc_marker(0);

    /* claims, once per display (again after a caps change); a second between tries */
    if (!claim_tried || now - claim_ms >= 1000u) {
      claim_tried = 1;
      claim_ms = now;
      for (d = 0; d < CHS_DISPLAYS; d++) {
        if (claimed[d])
          continue;
        n = chs_claim(rgc_c, (uint8_t)d, CHS_AREA_GUIDANCE, CHS_KIND_GUIDANCE, 0);
        if (n == CHS_E_PENDING || n == CHS_E_NOSVC)
          continue; /* no WELCOME yet */
        claimed[d] = 1;
        if (n == CHS_OK) {
          rgc_marker(1);
        } else {
          char b[96];
          snprintf(b, sizeof b, "chs: claim of display %d refused: %d (%s)", d, n,
                   n == CHS_E_UNSUPPORTED ? "not fitted" : n == CHS_E_NOT_ALLOWED ? "not allowed" : n == CHS_E_OFF ? "switched off" : "?");
          rg_log_line(b);
        }
      }
    }

    /* what to send */
    st = rgchs_map(&v, have, &g);
    if (st != CHS_NAV_ARRIVED) {
      arrived_since = 0;
      arrived_over = 0;
    }
    if (st == CHS_NAV_INACTIVE) {
      if (!sent_active) {
        gap_since = 0;
        goto next; /* nothing shown, nothing to take back */
      }
      if (!gap_since)
        gap_since = now;
      if (now - gap_since < RGC_GAP_MS) {
        g = last; /* the iPhone's reset between a reroute and the new route: the picture stays (repeated as the keep-alive) */
        fresh = 0;
      }
    } else {
      gap_since = 0;
      if (st == CHS_NAV_ARRIVED) {
        if (!arrived_since)
          arrived_since = now;
        if (now - arrived_since >= RGC_ARRIVED_MS)
          arrived_over = 1;
        if (arrived_over) {
          if (!sent_active)
            goto next;
          memset(&g, 0, sizeof g);
          g.raw_type = 0xFFFF;
          g.state = CHS_NAV_INACTIVE;
        }
      }
    }
    if (fresh && g.state != CHS_NAV_INACTIVE) { /* a new maneuver is a new picture: counted here, whatever the iPhone's numbers do */
      unsigned key = (g.index << 8) ^ g.raw_type ^ ((unsigned)g.maneuver << 24);
      if (key != last_key) {
        last_key = key;
        index++;
      }
      g.index = index;
    }
    if (!last_send || memcmp(&g, &last, sizeof g) != 0 || now - last_send >= RGC_KEEPALIVE_MS) {
      n = chs_guidance(rgc_c, &g);
      last_send = now ? now : 1;
      if (g.state != CHS_NAV_INACTIVE) {
        sent_active = 1;
        last = g;
        have_last = 1;
      } else {
        sent_active = 0;
        have_last = 0;
        last_key = 0xFFFFFFFFu;
        memset(&last, 0, sizeof last);
        gap_since = 0;
      }
      if (n != CHS_OK && n != CHS_E_PENDING && n != CHS_E_NO_CLAIM && rg_debug_log()) {
        char b[64];
        snprintf(b, sizeof b, "chs: chs_guidance returned %d", n);
        rg_log_line(b);
      }
    }
  next:
    usleep(RGC_CYCLE_US);
  }
  rgc_finish(sent_active);
  rgc_done = 1;
  (void)have_last;
  return 0;
}

void rgc_kick(void) {
  rgc_thr t;
  if (__atomic_exchange_n(&rgc_started, 1, __ATOMIC_ACQ_REL))
    return;
  if (pthread_create(&t, 0, rgc_worker, 0) != 0)
    rg_log_line("chs: start thread failed: the clusterhud client is off for this session");
}

/* mm-ipod ends with the CarPlay session: take the picture back and end the service session at once, when the process gets to run its
   destructors (not seen on a unit yet). Otherwise the service notices the missing process itself. */
#ifndef RGCHS_NO_DTOR
__attribute__((destructor)) static void rgc_fini(void) {
  unsigned k;
  if (!rgc_started || rgc_done)
    return;
  rgc_stop = 1;
  for (k = 0; k < 40 && !rgc_done; k++) /* the worker sends INACTIVE and closes: at most about 600 ms */
    usleep(15000);
}
#endif
