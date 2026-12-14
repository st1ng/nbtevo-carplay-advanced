/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* rgchsdraw.h — the C interface between the clusterhud client (src/rgchs.c, C) and its picture maker (src/rgchsdraw.cpp, C++: the
   app's own maneuver pictures from src/hudshapes.h, laid out as a struct chs_drawing for one area of the clusterhud service). Both are
   part of librghook-chs.so. */
#ifndef RGCHSDRAW_H
#define RGCHSDRAW_H

#include "clusterhud.h"
#include "rgview.h"

#ifdef __cplusplus
extern "C" {
#endif

/* One picture, as hud.h's drawPicture makes it: the maneuver (shapeOf), its effect (applyFill or the blink's bright phase), the lanes. */
struct rgd_pic {
  unsigned type, side, jtype, nang, nl; /* iAP2 maneuver type, driving side (1 = left-hand traffic), JunctionType, roads, lanes */
  int angle, ang[8];                    /* exit angle (positive = right), the junction's roads */
  struct rg_lane lanes[8];              /* the lanes the iPhone shows now, left to right */
  unsigned level;                       /* "Fill toward the turn": 0..8 eighths of the maneuver in the effect colour */
  unsigned high;                        /* "Blink near the turn": the bright phase, the whole maneuver in the effect colour */
};

struct rgd_look {
  unsigned char mono;      /* switch hud_mono: the context tone drawn in the route colour */
  unsigned char pieces;    /* switch hud_convex: the convex pieces instead of whole polygons */
  unsigned char fx_colour; /* the effect tone's colour: 0 = the unit's own effect colour (Automatic), else 1 + its palette index */
  unsigned char fx_context; /* the effect drawn in the unit's context tone (menu Effect colour Grey, 2026-12-11) */
  unsigned char no_lanes;  /* leave the lane strip out */
  unsigned char outline;   /* hud_outline, only where the area offers CHS_POLY_OUTLINE: every polygon also as an outline */
};

/* rgd_picture's result: bits */
#define RGD_DRAWN 0x01u         /* polygons were added */
#define RGD_LANES_DROPPED 0x02u /* with the lanes the picture was over the area's polygon or point limits: drawn without them */
#define RGD_TOO_BIG 0x04u       /* over the limits even without lanes: nothing added */
#define RGD_NO_FILL 0x08u       /* the area takes no filled polygons (chs_area_info.poly_flags): nothing added */
#define RGD_NO_ROOM 0x10u       /* the area has no picture (width or height 0): nothing added */
#define RGD_CLAMPED 0x20u       /* a point lay outside the area and was moved onto its edge */
#define RGD_CONVEX 0x40u        /* the unit takes convex polygons only: whole polygons joined only while they stay convex */

/* Adds the picture's polygons to out (which the caller has emptied: n_poly = n_pt = 0), laid out for the area ai describes: the
   6WA box (70,20)-(170,120) of hudshapes.h mapped onto ai->arrow as hud.h mapped it (the MINI box by halving, the 6WB plane by
   toWide, any other box linearly), every polygon within ai->poly_points points and the picture within ai->poly_count polygons.
   Returns RGD_* bits. Not re-entrant (static work memory): one thread. */
unsigned rgd_picture(const struct rgd_pic *p, const struct rgd_look *l, const struct chs_area_info *ai, struct chs_drawing *out);

#ifdef __cplusplus
}
#endif
#endif
