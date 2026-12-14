/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* rgchs.c — part of librghook-chs.so (rghook.c built with RGHOOK_CHS; tried on a computer and in emulation only, never on a car).

   The CarPlay directions through the clusterhud service (MIT, a separate project). The service owns every output to the cluster and
   the HUD and decides who is shown where; it draws nothing of its own. So CarPlay draws its pictures itself, as 1.5.x did, and the
   service delivers them:
   * On a unit that takes drawings (MOST HUDTerminal: MINI HUD, BMW 6WA / 6WB, the MINI digital cluster; the area's caps offer
     CHS_KIND_DRAWING) this file sends a finished struct chs_drawing with chs_draw(): the maneuver, lanes and roundabouts from this
     project's own renderer (src/hudshapes.h, made into polygons by src/rgchsdraw.cpp and laid out into the area the service reports),
     the street, distance and unit worded as 1.5.x worded them (hud.h splitDist / textChar), the menu's "HUD effects" (fill toward the
     turn, blink near the turn, effect colour) as further drawings.
   * On a unit that draws guidance itself (SOME/IP: G30, Supra, RR; caps CHS_KIND_GUIDANCE) only the data goes: struct chs_guidance.
   * struct chs_guidance goes on every update anyway (the service ranks apps by it), and once a second while a route is on.

   Built in: build.sh compiles the client library from a clusterhud checkout ($CLUSTERHUD_SRC) into this object: the .c files of src/client,
   src/maneuver/maneuver.c (chs_from_iap2) and src/port/chs_aeabi.c (the hidden __aeabi_mem* copies, linked once: rghook.c and
   rgchsdraw.cpp have none). The client allocates once in chs_open and never blocks.

   * rghook.c calls rgc_kick() after every route-guidance message; the first starts one worker thread (priority 10 at most, as the
     KOMBI worker's: mm-ipod's own threads must never wait on it).
   * Every 250 ms (100 ms while a blink runs) the worker takes rg_view_get(), maps it (rgchs_map below), calls chs_guidance() when the
     content changed and once a second as a keep-alive, and sends a new drawing to each drawing area whose picture changed, never
     sooner after the last one than the area's refresh_ms; chs_poll() runs every cycle (the session's heartbeat, the events).
   * Claims GUIDANCE on every display the car has and allows, with the kinds the area offers (DRAWING on MOST, GUIDANCE on SOME/IP);
     again whenever the caps change. The service decides which is shown (BMW's own navigation first, then the user's order). The
     events go to rghook.log.
   * The menu's switches (carplaymenu/, read when the worker starts, i.e. at every CarPlay session as the HUD-only 1.5.x did): hud_fill
     ("<cap metres> <colour>"), hud_blink, hud_colour, hud_colour_day, hud_comma, hud_street, hud_mono, hud_convex, hud_text_enc
     "roman"; hud_debug (every 5 s) logs every drawing, as debug_log does. The transport switches of hud.h (handles, terminals, boxes,
     layout, car type, text codings) are the service's business and are not read here.
   * No service: chs_open starts it from $CLUSTERHUD_HOME if it is installed. When chs_poll reports CHS_E_NOSVC for more than 10 s the
     worker stops quietly (the routeguidance file is written as always, so a plugin that draws from it is unaffected).
   * The end of the route is the iPhone's: state 0 for longer than 8 s (shorter gaps are the iPhone's reset between a reroute and the
     new route: the picture stays) or no maneuver left sends CHS_NAV_INACTIVE and removes the drawings; "arrived" is sent for 10 s
     first (the drawing goes at once, as hud.h cleared at arrival). When mm-ipod ends (one CarPlay session) the destructor removes the
     drawings, sends INACTIVE and closes the session; if it never runs, the service drops the session itself (its pid is gone: within a
     second; 3 s of silence at the latest).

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
#include "rgchsdraw.h"

#ifdef CHS_HOST
#include <pthread.h>
typedef pthread_t rgc_thr;
#else
extern int pthread_create(int *, const void *, void *(*)(void *), void *);
typedef int rgc_thr;
#endif

/* ---------------------------------------------------------------- the mapping (pure: no I/O, host-tested) */

/* An exit (an off ramp, keep left / right, a highway change; kombi.h exitManeuver) with the iPhone's exit number (ExitInfo, or
   "Take exit 23B" in the description): the street line reads "Exit 23B  Ring Road", as the KOMBI's does; the number comes first so a
   cut line keeps it whole. Only the maneuver's own road follows it (not the road driven now); without one, "Exit 23B" alone. */
static int rgc_exit_maneuver(unsigned type) {
  return type == 8 || type == 13 || type == 14 || type == 22 || type == 23 || (type >= 49 && type <= 53);
}
int rgchs_exit_line(const struct rg_view *v, char *d, unsigned cap) {
  unsigned k = 0;
  const char *q;
  if (!v->exitno[0] || !rgc_exit_maneuver(v->type) || cap < 16)
    return 0;
  for (q = "Exit "; *q; q++)
    d[k++] = *q;
  for (q = v->exitno; *q && k + 1 < cap && k < 5 + 15; q++)
    d[k++] = *q;
  if (!v->roadfb && v->road[0] && v->road[0] != ' ' && k + 3 < cap) {
    d[k++] = ' ';
    d[k++] = ' ';
    for (q = v->road; *q && k + 1 < cap; q++)
      d[k++] = *q;
  }
  d[k] = 0;
  return 1;
}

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
  /* no distance known yet (0x5201 not arrived: no metres, no text) is no distance, never "near"; at arrival 0 is a real 0 */
  g->distance_m = (g->state != CHS_NAV_ARRIVED && v->dist == 0 && !v->dist_s[0]) ? CHS_DIST_NONE : v->dist;
  g->step_m = v->step_m;
  g->dest_m = v->rem;
  g->dist_unit = rgc_unit(v->units);
  rgc_number(g->dist_text, sizeof g->dist_text, v->dist_s);
  /* the maneuver's road; when it names none, rghook.c hands over the road driven now there, as the HUD shows it */
  if (!rgchs_exit_line(v, g->road, sizeof g->road))
    rgc_copy(g->road, sizeof g->road, v->road);
  rgc_copy(g->now_road, sizeof g->now_road, v->curroad[0] ? v->curroad : v->roadfb ? v->road : "");
  rgc_lanes(v, g);
  return g->state;
}

/* ---------------------------------------------------------------- the look: the menu's switches (pure but for the file reads) */

/* a / b for b > 0 by shift and subtract: the head unit's libc.so.3 has no __aeabi_uidiv */
static unsigned rgc_udiv(unsigned a, unsigned b) {
  unsigned q = 0, r = 0;
  int i;
  for (i = 31; i >= 0; i--) {
    r = (r << 1) | ((a >> i) & 1u);
    if (r >= b) {
      r -= b;
      q |= 1u << i;
    }
  }
  return q;
}

struct rgc_look {
  int fill, blink;        /* hud_fill, hud_blink */
  unsigned cap;           /* the effects' range at most (hud_fill's first number, 50..5000 m; 300) */
  unsigned colour;        /* the effect colour index (hud_colour, else hud_fill's second number; 5 Orange) */
  int day;                /* hud_colour_day: the effect colour while the car says day, -1 none */
  int comma, mono, pieces, road_only, roman; /* hud_comma, hud_mono, hud_convex, hud_street "road", hud_text_enc "roman" */
  int outline;            /* hud_outline: every polygon also as an outline, where the area offers CHS_POLY_OUTLINE */
};

/* a switch file of the menu's folder ($RGHOOK_CFG in tests; /var may not be linked yet when mm-ipod starts, as rghook.c cfg_switch):
   bytes read, -1 = none */
static int rgc_cfg_read(const char *name, char *buf, unsigned cap) {
  const char *dirs[3];
  char p[192];
  int i, n;
  dirs[0] = getenv("RGHOOK_CFG");
  dirs[1] = "/var/opt/hmi/data/rw/carplaymenu";
  dirs[2] = "/fs/sda1/opt/hmi/data/ID5/carplaymenu";
  for (i = 0; i < 3; i++) {
    if (!dirs[i] || !dirs[i][0])
      continue;
    snprintf(p, sizeof p, "%s/%s", dirs[i], name);
    n = rg_file_read(p, buf, cap);
    if (n >= 0)
      return n;
  }
  return -1;
}

/* hud.h readSwitch: present -> 1; up to two decimal numbers in it go to a and b */
static int rgc_switch(const char *name, unsigned *a, unsigned *b) {
  char t[64];
  unsigned *out[2];
  unsigned k = 0;
  const char *q;
  if (rgc_cfg_read(name, t, sizeof t) < 0)
    return 0;
  out[0] = a;
  out[1] = b;
  for (q = t; *q && k < 2;) {
    if (*q >= '0' && *q <= '9') {
      unsigned v = 0;
      while (*q >= '0' && *q <= '9')
        v = v * 10 + (unsigned)(*q++ - '0');
      if (out[k])
        *out[k] = v;
      k++;
    } else {
      q++;
    }
  }
  return 1;
}

/* hud.h readWord: the first word, lower case, '-' read as '_'; "" without the file */
static void rgc_word(const char *name, char *w, unsigned cap) {
  char t[16];
  int n = rgc_cfg_read(name, t, sizeof t), i;
  unsigned k = 0;
  for (i = 0; i < n && k + 1 < cap; i++) {
    char c = t[i];
    if (c >= 'A' && c <= 'Z')
      c = (char)(c - 'A' + 'a');
    if (c == '-')
      c = '_';
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'))
      break;
    w[k++] = c;
  }
  w[k] = 0;
}

/* the switches as hud.h chooseBox reads them (read when the worker starts: "applies after restart", as in 1.5.x) */
static void rgc_read_look(struct rgc_look *L) {
  unsigned cap = 300, col = 5, day = 0;
  char w[16];
  memset(L, 0, sizeof *L);
  L->pieces = rgc_switch("hud_convex", 0, 0);
  L->fill = rgc_switch("hud_fill", &cap, &col);
  L->blink = rgc_switch("hud_blink", 0, 0); /* the menu writes "1": no colour in it */
  rgc_switch("hud_colour", &col, 0);
  L->cap = cap >= 50 && cap <= 5000 ? cap : 300;
  if (col == 4) /* White before 1.5.2: the route's own index, it never showed; the menu's Black took its place */
    col = 9;
  L->colour = col < 20 ? col : 5;
  L->day = rgc_switch("hud_colour_day", &day, 0) && day < 20 ? (int)day : -1;
  L->comma = rgc_switch("hud_comma", 0, 0);
  L->mono = rgc_switch("hud_mono", 0, 0);
  L->outline = rgc_switch("hud_outline", 0, 0);
  rgc_word("hud_street", w, sizeof w);
  L->road_only = w[0] == 'r';
  rgc_word("hud_text_enc", w, sizeof w);
  L->roman = w[0] == 'r' && w[1] == 'o';
}

/* ---------------------------------------------------------------- the texts, as hud.h words them (pure, host-tested) */

/* hud.h textChar: one character for the cluster's font (a code point; 0: left out). Typographic spaces, dashes and quotes become
   plain ones, invisible format characters go; a comma: in the distance a point (hud_comma: the comma), elsewhere a space. */
static unsigned rgc_text_char(unsigned c, int dist, int comma) {
  if (c == ',')
    return dist ? (comma ? ',' : '.') : ' ';
  if (c < 0x20 || c == 0x7f || (c >= 0x80 && c < 0xa0) || c > 0xffff)
    return ' ';
  if (c == 0xa0 || (c >= 0x2000 && c <= 0x200a) || c == 0x202f || c == 0x205f || c == 0x3000)
    return ' ';
  if (c == 0xad || (c >= 0x200b && c <= 0x200f) || (c >= 0x202a && c <= 0x202e) || (c >= 0x2060 && c <= 0x2069) || c == 0xfeff)
    return 0;
  if ((c >= 0x2010 && c <= 0x2015) || c == 0x2212)
    return '-';
  if (c == 0x2018 || c == 0x2019 || c == 0x201a || c == 0x2032)
    return '\'';
  if (c == 0x201c || c == 0x201d || c == 0x201e || c == 0xab || c == 0xbb)
    return '"';
  if (c == 0x2026)
    return '.';
  return c;
}

/* hud.h romanSyllable: one Hangul syllable (U+AC00..U+D7A3) in Latin letters (Revised Romanization), into o (8 bytes); its length */
static unsigned rgc_roman_syl(unsigned c, char *o) {
  static const char *const kL[19] = { "g", "kk", "n", "d", "tt", "r", "m", "b", "pp", "s", "ss", "", "j", "jj", "ch", "k", "t", "p", "h" };
  static const char *const kV[21] = { "a", "ae", "ya", "yae", "eo", "e", "yeo", "ye", "o", "wa", "wae",
                                      "oe", "yo", "u", "wo", "we", "wi", "yu", "eu", "ui", "i" };
  static const char *const kT[28] = { "", "k", "k", "k", "n", "n", "n", "t", "l", "k", "l", "l", "l", "l",
                                      "p", "l", "m", "p", "p", "t", "t", "ng", "t", "t", "k", "t", "p", "t" };
  unsigned x = c - 0xac00, t = x % 28, v = (x / 28) % 21, l = x / 588, n = 0;
  const char *p;
  for (p = kL[l]; *p; p++)
    o[n++] = *p;
  for (p = kV[v]; *p; p++)
    o[n++] = *p;
  for (p = kT[t]; *p; p++)
    o[n++] = *p;
  return n;
}

/* A text line as hud.h setText words it: the iPhone's UTF-8 decoded (a broken sequence or a character outside the BMP is a space),
   every character through textChar, at most max characters (1.5.x: 32; the area's text_chars when it is smaller), Hangul romanized
   with hud_text_enc "roman"; back to UTF-8 into d, cut at a character boundary when cap bytes run out. */
void rgchs_text(char *d, unsigned cap, const char *s, int dist, unsigned max, int comma, int roman) {
  unsigned cp[32], k = 0, n = 0, i, hangul = 0;
  const unsigned char *q = (const unsigned char *)s;
  if (max > 32)
    max = 32;
  while (*q && k < max) {
    unsigned c = *q++, more = 0;
    if (c >= 0xf0) {
      c &= 0x07;
      more = 3;
    } else if (c >= 0xe0) {
      c &= 0x0f;
      more = 2;
    } else if (c >= 0xc0) {
      c &= 0x1f;
      more = 1;
    } else if (c >= 0x80) {
      c = ' ';
    }
    for (; more && (*q & 0xc0) == 0x80; more--)
      c = c << 6 | (*q++ & 0x3f);
    c = more ? ' ' : rgc_text_char(c, dist, comma);
    if (!c)
      continue;
    if (c >= 0xac00 && c <= 0xd7a3)
      hangul = 1;
    cp[k++] = c;
  }
  if (hangul && roman) { /* each word capitalised; at most max characters as before */
    unsigned r[32], m = 0, ws = 1;
    for (i = 0; i < k && m < max; i++) {
      if (cp[i] >= 0xac00 && cp[i] <= 0xd7a3) {
        char syl[8];
        unsigned sn = rgc_roman_syl(cp[i], syl), j;
        for (j = 0; j < sn && m < max; j++) {
          char ch = syl[j];
          r[m++] = (unsigned)(ws && j == 0 && ch >= 'a' && ch <= 'z' ? ch - 32 : ch);
        }
        ws = 0;
      } else {
        r[m++] = cp[i];
        ws = cp[i] == ' ';
      }
    }
    for (i = 0; i < m; i++)
      cp[i] = r[i];
    k = m;
  }
  for (i = 0; i < k; i++) {
    unsigned c = cp[i], len = c < 0x80 ? 1 : c < 0x800 ? 2 : 3;
    if (n + len + 1 > cap)
      break;
    if (len == 1) {
      d[n++] = (char)c;
    } else if (len == 2) {
      d[n++] = (char)(0xc0 | c >> 6);
      d[n++] = (char)(0x80 | (c & 0x3f));
    } else {
      d[n++] = (char)(0xe0 | c >> 12);
      d[n++] = (char)(0x80 | (c >> 6 & 0x3f));
      d[n++] = (char)(0x80 | (c & 0x3f));
    }
  }
  if (cap)
    d[n < cap ? n : cap - 1] = 0;
}

/* hud.h splitDist: "450 m" -> "450" + "m" (the number up to 8 characters); without the iPhone's text, metres / km; a text without a
   unit gets the iPhone's units (0 km, 1 mi, 2 m, 3 yd, 4 ft). num: 9 bytes, unit: 8. */
void rgchs_split_dist(const char *dist_s, unsigned dist, unsigned units, char *num, char *unit) {
  static const char *const kU[5] = { "km", "mi", "m", "yd", "ft" };
  num[0] = unit[0] = 0;
  if (dist_s[0]) {
    unsigned i = 0, k = 0;
    while (dist_s[i] == ' ')
      i++;
    while (dist_s[i] && dist_s[i] != ' ' && k < 8)
      num[k++] = dist_s[i++];
    num[k] = 0;
    while (dist_s[i] == ' ')
      i++;
    rgc_copy(unit, 8, dist_s + i);
    if (!unit[0] && units < 5)
      rgc_copy(unit, 8, kU[units]);
  } else if (dist >= 1000) {
    snprintf(num, 9, "%u.%u", dist / 1000, (dist % 1000) / 100);
    rgc_copy(unit, 8, "km");
  } else {
    snprintf(num, 9, "%u", dist);
    rgc_copy(unit, 8, "m");
  }
}

/* hud.h's effects for one distance: the fill level 0..8 and whether the blink's zone is reached. Range (mib2q-carplay-rgi's bargraph
   rule): the step length, at most the cap. The start marker (type 11) neither fills nor blinks. */
void rgchs_effects(unsigned type, unsigned dist, unsigned step, unsigned cap, int fill, int blink, unsigned *level, int *zone_in) {
  *level = 0;
  *zone_in = 0;
  if ((fill || blink) && type != 11) {
    unsigned zone = step && step < cap ? step : cap, d = dist < zone ? dist : zone;
    if (fill)
      *level = rgc_udiv((zone - d) * 8, zone);
    *zone_in = blink && dist <= rgc_udiv(zone, 5);
  }
}

/* ---------------------------------------------------------------- the worker */

#define RGC_CYCLE_US 250000u
#define RGC_BLINK_CYCLE_US 100000u /* while a blink runs: its 600 ms phases kept to 100 ms */
#define RGC_KEEPALIVE_MS 1000u
#define RGC_NOSVC_MS 10000u   /* the service never answered: give up */
#define RGC_GAP_MS 8000u      /* route state 0 / no maneuver this long ends the route (the iPhone's resets are shorter) */
#define RGC_ARRIVED_MS 10000u /* "arrived" stays this long, then the area is given back */
#define RGC_BLINK_MS 600u     /* hud.h: 600 ms a phase */
#define RGC_BLINK_MAX_MS 1200u /* a unit that takes longer for one drawing does not blink: the effect colour stays */
#define RGC_DEBUG_MS 5000u    /* hud_debug looked at this often (hud.h: every 5 s) */

static volatile int rgc_started, rgc_stop, rgc_done;
static chs_t *rgc_c;

/* one display's GUIDANCE area as this session uses it */
struct rgc_disp {
  uint8_t want;        /* kinds the caps offer here (DRAWING and / or GUIDANCE), 0 none */
  uint8_t claimed;     /* kinds claimed (also when the claim was refused: not asked again until the caps change) */
  uint8_t want_said;   /* the want last logged, + 1 */
  int claim_res;       /* the claim's answer */
  unsigned claim_ms;
  int have_info;       /* info holds the area's description (drawing areas) */
  struct chs_area_info info;
  int drawn;           /* a drawing of ours is up (not removed) */
  unsigned key;        /* what it showed (rgc_key) */
  unsigned sent_ms;    /* when it went */
  unsigned degrade;    /* after refusals: 1 without lanes, 2 texts only, 3 no drawing here */
  unsigned said;       /* RGD_* and other notes logged once */
  unsigned count;      /* drawings sent this session */
};
static struct rgc_disp rgc_d[CHS_DISPLAYS];
static struct chs_drawing rgc_dr; /* about 5 KB: not on the worker's stack */

/* everything a drawing is made of but the area: the picture, the raw texts, the effect colour index */
struct rgc_frame {
  struct rgd_pic pic;
  char road[128], num[12], unit[12];
  unsigned fx;
  unsigned night; /* chs_caps.night as seen (0 day, 1 night, 255 unknown): a flip is a new picture, the service maps the tones afresh */
};
static struct rgc_frame rgc_f;
static int rgc_verbose;

static unsigned rgc_now_ms(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (unsigned)t.tv_sec * 1000u + (unsigned)(t.tv_nsec / 1000000);
}

static unsigned rgc_fnv(unsigned h, const void *p, unsigned n) {
  const unsigned char *b = (const unsigned char *)p;
  while (n--) {
    h ^= *b++;
    h *= 16777619u;
  }
  return h;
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

static const char *rgc_err(int n) {
  switch (n) {
    case CHS_OK: return "ok";
    case CHS_E_PENDING: return "pending";
    case CHS_E_ARG: return "bad argument";
    case CHS_E_NOSVC: return "no service";
    case CHS_E_UNSUPPORTED: return "not fitted / not supported";
    case CHS_E_NOT_ALLOWED: return "not allowed";
    case CHS_E_NO_CLAIM: return "not claimed";
    case CHS_E_TOO_BIG: return "too big";
    case CHS_E_BUSY: return "busy";
    case CHS_E_ABI: return "ABI";
    case CHS_E_OFF: return "switched off";
    default: return "?";
  }
}

static const char *rgc_lim_name(int w) {
  static const char *const k[] = { "?", "width", "height", "x", "y", "bytes", "slot", "text", "points", "polygons" };
  return w >= 0 && w <= CHS_LIM_POLYS ? k[w] : "?";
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

/* the claims: GUIDANCE on every display the car has and allows, with the kinds its area offers; again when the caps change */
static void rgc_claims(const struct chs_caps *caps, unsigned now) {
  int d, n;
  for (d = 0; d < CHS_DISPLAYS; d++) {
    struct rgc_disp *D = &rgc_d[d];
    const struct chs_display_caps *dc = &caps->display[d];
    const struct chs_area_caps *ac = &dc->area[CHS_AREA_GUIDANCE];
    uint8_t want = dc->installed && dc->allowed ? (uint8_t)(ac->installed & (CHS_KIND_GUIDANCE | CHS_KIND_DRAWING)) : 0;
    D->want = want;
    if (D->want_said != want + 1) {
      char b[160];
      D->want_said = (uint8_t)(want + 1);
      snprintf(b, sizeof b, "chs: display %d (%s, family %s): %s", d, d == CHS_DISPLAY_HUD ? "HUD" : "cluster", caps->family,
               !dc->installed ? "not fitted" : !dc->allowed ? "not allowed (coding or a switch)"
               : (want & CHS_KIND_DRAWING) ? "takes drawings: CarPlay draws its own pictures there"
               : want ? "draws guidance itself: guidance data only" : "no guidance area");
      rg_log_line(b);
    }
    if (want == D->claimed || !want)
      continue;
    if (D->claim_ms && now - D->claim_ms < 1000u)
      continue;
    D->claim_ms = now ? now : 1;
    n = chs_claim(rgc_c, (uint8_t)d, CHS_AREA_GUIDANCE, want, 0);
    if (n == CHS_E_PENDING || n == CHS_E_NOSVC)
      continue; /* no WELCOME yet */
    D->claimed = want;
    D->claim_res = n;
    if (n == CHS_OK) {
      rgc_marker(1);
    } else {
      char b[96];
      snprintf(b, sizeof b, "chs: claim of display %d refused: %d (%s)", d, n, rgc_err(n));
      rg_log_line(b);
    }
  }
}

/* the drawing areas' descriptions; a new one (an answer, a caps change, another MOST transmission type) draws again */
static void rgc_infos(void) {
  int d;
  for (d = 0; d < CHS_DISPLAYS; d++) {
    struct rgc_disp *D = &rgc_d[d];
    struct chs_area_info ai;
    if (!(D->claimed & CHS_KIND_DRAWING) || D->claim_res != CHS_OK)
      continue;
    if (chs_area_info(rgc_c, (uint8_t)d, CHS_AREA_GUIDANCE, &ai) != CHS_OK)
      continue;
    if (D->have_info && !memcmp(&ai, &D->info, sizeof ai))
      continue;
    D->info = ai;
    D->have_info = 1;
    D->key = 0;
    D->degrade = 0;
    D->said = 0;
    {
      char b[300];
      snprintf(b, sizeof b,
               "chs: display %d: drawing area %u x %u, arrow box (%d,%d) %u x %u, polygons of %u points, %u a picture, flags %x, texts %x "
               "(%u characters), bar %u, %u colours, tones day %u/%u/%u night %u/%u/%u, refresh %u ms",
               d, ai.width, ai.height, ai.arrow.x, ai.arrow.y, ai.arrow.w, ai.arrow.h, ai.poly_points, ai.poly_count, ai.poly_flags,
               ai.text_roles, ai.text_chars, ai.bar, ai.colours, ai.tone_day[0], ai.tone_day[1], ai.tone_day[2],
               ai.tone_night[0], ai.tone_night[1], ai.tone_night[2], ai.refresh_ms);
      rg_log_line(b);
    }
  }
}

static void rgc_say(struct rgc_disp *D, int d, unsigned bit, const char *text) {
  char b[200];
  if (D->said & bit)
    return;
  D->said |= bit;
  snprintf(b, sizeof b, "chs: display %d: %s", d, text);
  rg_log_line(b);
}

#define RGC_SAID_COLOUR 0x1000u
#define RGC_SAID_FIRST 0x2000u
#define RGC_SAID_FAIL 0x4000u
#define RGC_SAID_OUTLINE 0x8000u

/* a drawing refused (at once, or later as CHS_EV_REFUSED): said once per step, and drawn again with less */
static void rgc_refused(int d, int code) {
  struct rgc_disp *D = &rgc_d[d];
  struct chs_limit lim;
  char b[220];
  int have = chs_last_limit(rgc_c, &lim) == CHS_OK;
  static const char *const kStep[4] = { "", "drawn again without the lanes", "texts only from now on",
                                        "no drawing on this display for this session" };
  if (D->degrade >= 3)
    return;
  D->degrade++;
  D->key = 0;
  snprintf(b, sizeof b, "chs: display %d: drawing refused: %d (%s)%s%s%s%d%s%d: %s", d, code, rgc_err(code), have ? ", limit " : "",
           have ? rgc_lim_name(lim.what) : "", have ? " " : "", have ? lim.limit : 0, have ? ", asked " : "", have ? lim.asked : 0,
           kStep[D->degrade]);
  rg_log_line(b);
}

/* takes every drawing of ours down */
static void rgc_remove_all(void) {
  int d;
  for (d = 0; d < CHS_DISPLAYS; d++) {
    struct rgc_disp *D = &rgc_d[d];
    if (!D->drawn)
      continue;
    chs_draw(rgc_c, (uint8_t)d, CHS_AREA_GUIDANCE, 0);
    D->drawn = 0;
    D->key = 0;
    D->sent_ms = 0;
    if (rgc_verbose) {
      char b[64];
      snprintf(b, sizeof b, "chs: drawing removed from display %d", d);
      rg_log_line(b);
    }
  }
}

/* one display's drawing for the frame, when it changed and the unit is ready for another */
static void rgc_draw(int d, const struct rgc_look *L, unsigned now) {
  struct rgc_disp *D = &rgc_d[d];
  const struct chs_area_info *ai = &D->info;
  struct rgd_look lk;
  unsigned key, res = 0, ncol, max, i, fx = 0;
  int n;
  if (!(D->claimed & CHS_KIND_DRAWING) || D->claim_res != CHS_OK || !D->have_info || D->degrade >= 3)
    return;
  /* The effect colour. Automatic (5, "Orange" up to 2026-12-11, the menu's default) is the unit's own effect colour: colour 0 = tone EFFECT, which the service maps
     per unit and per day / night (chs_area_info.tone_day / tone_night: the 6WB cluster 11 day and night, the 6WB HUD 11 by day and 6 at
     night: what 1.5.x sent). Any other index goes as that palette colour (colour = 1 + index) when the unit's reported palette has it
     (ai->colours > index); the choice between hud_colour and hud_colour_day follows chs_caps.night (rgc_f.fx). Where the palette is
     empty (colours 0: 6WA, L6BO, generic: no colour table known) the index is sent as it is, as 1.5.x sent it, for the indices below 12
     (the area's own table size); the unit then takes it as its colour index. Grey (3) is the unit's context tone (2026-12-11): its own
     dim colour, day and night (3 on the units with no colour table, as before). */
  ncol = ai->colours ? ai->colours : 12;
  if (rgc_f.fx != 5 && rgc_f.fx != 3) {
    if (rgc_f.fx < ncol) {
      fx = rgc_f.fx + 1;
    } else if (!(D->said & RGC_SAID_COLOUR)) {
      char b[110];
      snprintf(b, sizeof b, "effect colour %u is not in the unit's %u colours: its own effect colour instead", rgc_f.fx, ncol);
      rgc_say(D, d, RGC_SAID_COLOUR, b);
    }
  }
  if (L->outline && !(ai->poly_flags & CHS_POLY_OUTLINE))
    rgc_say(D, d, RGC_SAID_OUTLINE, "hud_outline ignored: the area draws filled polygons only (no CHS_POLY_OUTLINE)");
  memset(&lk, 0, sizeof lk);
  lk.mono = (unsigned char)L->mono;
  lk.pieces = (unsigned char)L->pieces;
  lk.outline = (unsigned char)(L->outline && (ai->poly_flags & CHS_POLY_OUTLINE));
  lk.fx_colour = (unsigned char)fx;
  lk.fx_context = (unsigned char)(rgc_f.fx == 3);
  lk.no_lanes = (unsigned char)(D->degrade >= 1);
  key = rgc_fnv(2166136261u, &rgc_f, sizeof rgc_f);
  key = rgc_fnv(key, &lk, sizeof lk);
  key = rgc_fnv(key, &D->degrade, sizeof D->degrade);
  if (!key)
    key = 1;
  if (D->drawn && key == D->key)
    return;
  if (D->sent_ms && now - D->sent_ms < ai->refresh_ms)
    return; /* the unit is still busy with the last one: a faster sender only loses drawings */
  memset(&rgc_dr, 0, sizeof rgc_dr);
  rgc_dr.bar = CHS_DRAW_NO_BAR; /* 1.5.x never set the bar (it hid the frame's bar, PR #13) */
  if (D->degrade < 2) {
    res = rgd_picture(&rgc_f.pic, &lk, ai, &rgc_dr);
    if (res & RGD_NO_FILL)
      rgc_say(D, d, RGD_NO_FILL, "the area takes no filled polygons (poly_flags): texts only");
    if (res & RGD_NO_ROOM)
      rgc_say(D, d, RGD_NO_ROOM, "the area has no picture (0 x 0): texts only");
    if (res & RGD_LANES_DROPPED)
      rgc_say(D, d, RGD_LANES_DROPPED, "a picture with its lanes is over the area's polygon limits: drawn without the lanes");
    if (res & RGD_TOO_BIG)
      rgc_say(D, d, RGD_TOO_BIG, "a picture is over the area's polygon limits even without lanes: texts only for it");
    if (res & RGD_CONVEX)
      rgc_say(D, d, RGD_CONVEX, "the unit takes convex polygons only: whole polygons joined only while convex");
    if (res & RGD_CLAMPED)
      rgc_say(D, d, RGD_CLAMPED, "a picture reached past the area's edge: those points moved onto it");
  }
  /* the texts the area has, at most its characters (1.5.x: 32) */
  max = ai->text_chars && ai->text_chars < 32 ? ai->text_chars : 32;
  if (ai->text_roles & (1u << CHS_TEXT_ROAD)) {
    rgc_dr.text[rgc_dr.n_text].role = CHS_TEXT_ROAD;
    rgchs_text(rgc_dr.text[rgc_dr.n_text++].text, sizeof rgc_dr.text[0].text, rgc_f.road, 0, max, L->comma, L->roman);
  }
  if (ai->text_roles & (1u << CHS_TEXT_DISTANCE)) {
    rgc_dr.text[rgc_dr.n_text].role = CHS_TEXT_DISTANCE;
    rgchs_text(rgc_dr.text[rgc_dr.n_text++].text, sizeof rgc_dr.text[0].text, rgc_f.num, 1, max, L->comma, L->roman);
  }
  if (ai->text_roles & (1u << CHS_TEXT_UNIT)) {
    rgc_dr.text[rgc_dr.n_text].role = CHS_TEXT_UNIT;
    rgchs_text(rgc_dr.text[rgc_dr.n_text++].text, sizeof rgc_dr.text[0].text, rgc_f.unit, 0, max, L->comma, L->roman);
  }
  n = chs_draw(rgc_c, (uint8_t)d, CHS_AREA_GUIDANCE, &rgc_dr);
  if (n == CHS_E_BUSY)
    return; /* the service has not read the last one yet: again next cycle */
  if (n == CHS_E_TOO_BIG || n == CHS_E_UNSUPPORTED) {
    rgc_refused(d, n);
    return;
  }
  D->key = key;
  D->sent_ms = now ? now : 1;
  if (n != CHS_OK && n != CHS_E_PENDING) {
    if (!(D->said & RGC_SAID_FAIL)) {
      char b[80];
      snprintf(b, sizeof b, "chs_draw returned %d (%s)", n, rgc_err(n));
      rgc_say(D, d, RGC_SAID_FAIL, b);
    }
    return;
  }
  D->drawn = 1;
  D->count++;
  if (rgc_verbose || !(D->said & RGC_SAID_FIRST)) {
    char b[300];
    unsigned eff = 0;
    for (i = 0; i < rgc_dr.n_poly; i++)
      eff += rgc_dr.poly[i].tone == CHS_TONE_EFFECT;  /* Grey's effect goes as the context tone: not counted */
    D->said |= RGC_SAID_FIRST;
    snprintf(b, sizeof b, "chs: drawing %u on display %d: %u polygons, %u points, %u in the effect colour, level %u, high %u, texts '%s' '%s' '%s'",
             D->count, d, rgc_dr.n_poly, rgc_dr.n_pt, eff, rgc_f.pic.level, rgc_f.pic.high, rgc_dr.n_text > 0 ? rgc_dr.text[0].text : "",
             rgc_dr.n_text > 1 ? rgc_dr.text[1].text : "", rgc_dr.n_text > 2 ? rgc_dr.text[2].text : "");
    rg_log_line(b);
  }
}

static void rgc_finish(int sent_active) {
  if (rgc_c) {
    rgc_remove_all();
    if (sent_active) {
      struct chs_guidance g;
      memset(&g, 0, sizeof g);
      g.raw_type = 0xFFFF;
      g.state = CHS_NAV_INACTIVE;
      chs_guidance(rgc_c, &g);
    }
    {
      struct chs_event ev;
      chs_poll(rgc_c, &ev); /* lets the datagrams go out before the session ends */
    }
    chs_close(rgc_c);
    rgc_c = 0;
  }
  rgc_marker(0);
}

/* For a tester's log (always on, rghook.log): a line when the worker starts, with mm-ipod's pid, and every 30 s (with the seconds since
   it started) what went to the service and what came back; a line when it ends, but only when mm-ipod ends by returning or exit():
   a process stopped by a signal (SIGTERM included) runs no destructors and leaves none. The pids and seconds of successive "worker
   started" lines show how often mm-ipod is started again; a crash leaves a dump in /var/dump. */
#define RGC_SUMMARY_MS 30000u
static unsigned rgc_t0, rgc_sum_next, rgc_g_sent, rgc_g_sent_sum, rgc_g_bad, rgc_g_last_rc, rgc_events, rgc_nosvc_polls;

static void rgc_summary(unsigned now, const struct rg_view *v, int have, int caps_ok, const struct chs_caps *caps, int sent_active,
                        int nosvc) {
  char b[400];
  int k, d;
  if (rgc_sum_next && (int)(now - rgc_sum_next) < 0)
    return;
  rgc_sum_next = now + RGC_SUMMARY_MS;
  k = snprintf(b, sizeof b,
               "chs: %u s: route state %d%s, guidance %s, %u updates to the service (+%u), last answer %d, %u not taken, %u events, "
               "service %s (%u polls without it), family %s",
               rgc_udiv(now - rgc_t0, 1000), have ? (int)v->rs : -1, have && v->active ? " (guiding)" : "",
               sent_active ? "on" : "off", rgc_g_sent, rgc_g_sent - rgc_g_sent_sum, (int)rgc_g_last_rc, rgc_g_bad, rgc_events,
               nosvc ? "NOT ANSWERING" : "answering", rgc_nosvc_polls, caps_ok ? caps->family : "not known yet");
  for (d = 0; d < CHS_DISPLAYS && k > 0 && k < (int)sizeof b; d++)
    k += snprintf(b + k, sizeof b - (unsigned)k, " | %s: offered %u, claimed %u (answer %d), drawn %d", d ? "HUD" : "cluster",
                  (unsigned)rgc_d[d].want, (unsigned)rgc_d[d].claimed, rgc_d[d].claim_res, rgc_d[d].drawn);
  rg_log_line(b);
  rgc_g_sent_sum = rgc_g_sent;
}

static void *rgc_worker(void *arg) {
  struct rg_view v;
  struct chs_guidance g, last;
  struct chs_event ev;
  struct chs_caps caps;
  struct rgc_look L;
  unsigned now, nosvc_since = 0, last_send = 0, gap_since = 0, arrived_since = 0, index = 0, last_key = 0xFFFFFFFFu;
  unsigned live_ms = 0, blink_t = 0, debug_ms = 0, cycle = RGC_CYCLE_US;
  int sent_active = 0, arrived_over = 0, nosvc = 0, n, d, blinking = 0, high = 0, caps_ok = 0, night = 255, slow_said = 0;
  (void)arg;
  rg_lower_priority(10);
  memset(rgc_d, 0, sizeof rgc_d);
  rgc_read_look(&L);
  rgc_t0 = rgc_now_ms();
  {
    char b[96];
    snprintf(b, sizeof b, "chs: worker started in mm-ipod pid %d", getpid());
    rg_log_line(b);
  }
  rgc_c = chs_open("carplay", CHS_ABI);
  if (!rgc_c) {
    rg_log_line("chs: chs_open failed: the clusterhud client is off for this session");
    rgc_done = 1;
    return 0;
  }
  {
    char b[240];
    snprintf(b, sizeof b,
             "chs: CarPlay directions through the clusterhud service: CarPlay draws, the service delivers. Look: fill %d, blink %d, effect "
             "colour %u (by day %d), range %u m, comma %d, mono %d, pieces %d, street %s, Hangul %s",
             L.fill, L.blink, L.colour, L.day, L.cap, L.comma, L.mono, L.pieces, L.road_only ? "road names only" : "road / description",
             L.roman ? "romanized" : "as sent");
    rg_log_line(b);
  }
  memset(&last, 0, sizeof last);
  for (;;) {
    int have = rg_view_get(&v), st, fresh = 1, show, keep, any_drawn;
    now = rgc_now_ms();
    if (rgc_stop)
      break;
    if (!debug_ms || now - debug_ms >= RGC_DEBUG_MS) { /* the menu's "HUD debug log": every drawing to rghook.log */
      char t[4];
      debug_ms = now ? now : 1;
      rgc_verbose = rg_debug_log() || rgc_cfg_read("hud_debug", t, sizeof t) >= 0;
    }

    /* the session: events, heartbeat */
    for (;;) {
      n = chs_poll(rgc_c, &ev);
      if (n > 0) {
        rgc_events++;
        if (rgc_verbose || ev.type != CHS_EV_CAPS_CHANGED)
          rgc_log("event", &ev);
        if (ev.type == CHS_EV_RESTARTED)
          last_send = 0; /* the library resent its copy; the present state goes out again at once */
        if (ev.type == CHS_EV_CAPS_CHANGED)
          for (d = 0; d < CHS_DISPLAYS; d++)
            rgc_d[d].claimed = 0; /* a claim refused before may be possible now, the kinds may differ */
        if (ev.type == CHS_EV_REFUSED && ev.display < CHS_DISPLAYS && ev.area == CHS_AREA_GUIDANCE) {
          /* ev.app names the refused call */
          if (!strcmp(ev.app, "draw")) {
            if (rgc_d[ev.display].drawn && (ev.detail == (uint8_t)-CHS_E_TOO_BIG || ev.detail == (uint8_t)-CHS_E_UNSUPPORTED))
              rgc_refused(ev.display, -(int)ev.detail); /* the service found the drawing over a limit only it knows */
          } else if (!strcmp(ev.app, "claim")) {
            rgc_d[ev.display].claim_res = -(int)ev.detail; /* no drawing on this display: not asked again until the caps change */
            rgc_d[ev.display].drawn = 0;
          }
        }
        nosvc = 0;
        continue;
      }
      if (n == CHS_E_NOSVC) {
        rgc_nosvc_polls++;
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

    /* the car, the claims, the drawing areas */
    if (chs_caps(rgc_c, &caps) == CHS_OK) {
      caps_ok = 1;
      night = caps.night;
    }
    if (caps_ok) {
      rgc_claims(&caps, now);
      rgc_infos();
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
        goto drawing; /* nothing shown, nothing to take back */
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
            goto drawing;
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
      rgc_g_sent++;
      rgc_g_last_rc = (unsigned)n;
      if (n != CHS_OK && n != CHS_E_PENDING)
        rgc_g_bad++;
      last_send = now ? now : 1;
      if (g.state != CHS_NAV_INACTIVE) {
        sent_active = 1;
        last = g;
      } else {
        sent_active = 0;
        last_key = 0xFFFFFFFFu;
        memset(&last, 0, sizeof last);
        gap_since = 0;
        rgc_remove_all(); /* the route is over: the drawings go with it */
      }
      if (n != CHS_OK && n != CHS_E_PENDING && n != CHS_E_NO_CLAIM && rgc_verbose) {
        char b[64];
        snprintf(b, sizeof b, "chs: chs_guidance returned %d", n);
        rg_log_line(b);
      }
    }

  drawing:
    /* The drawings, as hud.h's worker drew: a maneuver on an active route is shown; Loading / Locating (route state 3, 4) and a gap
       of no route shorter than 8 s keep the picture as it is; arrival (2) and a longer gap take it down. */
    any_drawn = rgc_d[0].drawn || rgc_d[1].drawn;
    show = have && v.active && sent_active;
    if (show || (have && v.hold && any_drawn))
      live_ms = now ? now : 1;
    keep = !show && any_drawn && !(have && v.rs == 2) && live_ms && now - live_ms < RGC_GAP_MS;
    cycle = RGC_CYCLE_US;
    if (show) {
      unsigned level, phase = RGC_BLINK_MS;
      int zone_in;
      memset(&rgc_f, 0, sizeof rgc_f);
      rgc_f.pic.type = v.type;
      rgc_f.pic.side = v.side;
      rgc_f.pic.angle = v.angle;
      rgc_f.pic.jtype = v.jtype;
      rgc_f.pic.nang = v.nang < 8 ? v.nang : 8;
      for (n = 0; n < (int)rgc_f.pic.nang; n++)
        rgc_f.pic.ang[n] = v.ang[n];
      rgc_f.pic.nl = v.nl < 8 ? v.nl : 8;
      for (n = 0; n < (int)rgc_f.pic.nl; n++)
        rgc_f.pic.lanes[n] = v.lanes[n];
      /* the street line (hud.h readGuide): the maneuver's road, else the road driven now (rghook.c hands that over in v.road), else
         the maneuver's description (hud_street "road": not that) */
      if (!rgchs_exit_line(&v, rgc_f.road, sizeof rgc_f.road)) /* an exit: "Exit 23B  Ring Road" */
        rgc_copy(rgc_f.road, sizeof rgc_f.road, v.road[0] || L.road_only ? v.road : v.desc);
      rgchs_split_dist(v.dist_s, v.dist, v.units, rgc_f.num, rgc_f.unit);
      rgc_f.night = night;
      rgc_f.fx = night == 0 && L.day >= 0 ? (unsigned)L.day : L.colour;
      rgchs_effects(v.type, v.dist, v.step_m, L.cap, L.fill, L.blink, &level, &zone_in);
      for (d = 0; d < CHS_DISPLAYS; d++) /* one rhythm for both displays: the slower unit's */
        if (rgc_d[d].have_info && (rgc_d[d].claimed & CHS_KIND_DRAWING) && rgc_d[d].info.refresh_ms > phase)
          phase = rgc_d[d].info.refresh_ms;
      if (zone_in) { /* hud.h: the low phase first (the route colour, no fill), then the bright one, 600 ms each */
        if (!blinking) {
          blinking = 1;
          high = 0;
          blink_t = now;
        }
        if (phase > RGC_BLINK_MAX_MS) {
          high = 1; /* one drawing takes longer than a blink's phase is worth: the effect colour stays on */
          if (!slow_said) {
            char b[160];
            slow_said = 1;
            snprintf(b, sizeof b, "chs: Blink near the turn: a drawing takes %u ms on this unit: the maneuver stays in the effect colour", phase);
            rg_log_line(b);
          }
        } else {
          if (now - blink_t >= phase) {
            high = !high;
            blink_t = now - blink_t >= 2 * phase ? now : blink_t + phase;
          }
          cycle = RGC_BLINK_CYCLE_US;
        }
        rgc_f.pic.level = 0;
        rgc_f.pic.high = (unsigned)high;
      } else {
        blinking = 0;
        high = 0;
        rgc_f.pic.level = level;
      }
      for (d = 0; d < CHS_DISPLAYS; d++)
        rgc_draw(d, &L, now);
    } else {
      blinking = 0;
      high = 0;
      if (!keep && any_drawn)
        rgc_remove_all();
    }
    rgc_summary(now, &v, have, caps_ok, &caps, sent_active, nosvc);
    usleep(cycle);
  }
  {
    char b[160];
    snprintf(b, sizeof b, "chs: worker ends after %u s (%s), %u updates sent, %u not taken", rgc_udiv(rgc_now_ms() - rgc_t0, 1000),
             rgc_stop ? "mm-ipod is ending normally" : "the service did not answer", rgc_g_sent, rgc_g_bad);
    rg_log_line(b);
  }
  rgc_finish(sent_active);
  rgc_done = 1;
  return 0;
}

void rgc_kick(void) {
  rgc_thr t;
  if (__atomic_exchange_n(&rgc_started, 1, __ATOMIC_ACQ_REL))
    return;
  if (pthread_create(&t, 0, rgc_worker, 0) != 0)
    rg_log_line("chs: start thread failed: the clusterhud client is off for this session");
}

/* mm-ipod ends with the CarPlay session: take the pictures back and end the service session at once, when the process gets to run its
   destructors (not seen on a unit yet). Otherwise the service notices the missing process itself. */
#ifndef RGCHS_NO_DTOR
__attribute__((destructor)) static void rgc_fini(void) {
  unsigned k;
  if (!rgc_started || rgc_done)
    return;
  rgc_stop = 1;
  for (k = 0; k < 40 && !rgc_done; k++) /* the worker removes the drawings, sends INACTIVE and closes: at most about 600 ms */
    usleep(15000);
}
#endif
