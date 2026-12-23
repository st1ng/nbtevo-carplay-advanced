// within.h — "Show directions" (switch file hud_show_within, the menu's radio buttons Always / 100 / 200 / 500 / 1000 m): the
// directions are drawn only when the next maneuver is that close, else the cluster and HUD show nothing. Shared by both senders:
// hud.h (MOST HUDTerminal, in the HMI or in mm-ipod) and rgkombi.cpp (the Ethernet KOMBI). No dependencies, no static constructors.
//
// The iPhone's distance is in metres whatever units it shows. A maneuver is shown from the moment it is within the threshold, and
// hidden again only when it is more than a quarter of the threshold farther (a U-turn, a reroute), so a distance that wobbles at the
// threshold (198, 203, 199 m) does not blink. Each new maneuver starts hidden: after a turn the next one is usually far away, and
// the HUD goes dark until it comes near. A distance of 0 (the iPhone sent none) shows.
#ifndef CPM_WITHIN_H
#define CPM_WITHIN_H

namespace within {

const unsigned kMin = 50, kMax = 5000;  // a hand-written value outside this range counts as Always

struct Gate {
  unsigned metres;  // 0 = always
  unsigned index;   // the maneuver the state below is for
  bool on, any;
  // true: draw this maneuver now
  bool show(unsigned idx, unsigned dist) {
    if (!metres)
      return true;
    if (!any || idx != index) {
      any = true;
      index = idx;
      on = false;
    }
    on = dist <= (on ? metres + (metres >> 2) : metres);
    return on;
  }
  // a new threshold (from the switch file); true if it changed
  bool set(unsigned m) {
    if (m < kMin || m > kMax)
      m = 0;
    if (m == metres)
      return false;
    metres = m;
    any = false;
    return true;
  }
};

// the switch file's first number; no file, no number or "0" = 0 (Always)
inline unsigned parse(const char *t, long n) {
  unsigned v = 0;
  long i = 0;
  while (i < n && (t[i] < '0' || t[i] > '9'))
    i++;
  for (int k = 0; i < n && k < 6 && t[i] >= '0' && t[i] <= '9'; i++, k++)
    v = v * 10 + (unsigned)(t[i] - '0');
  return v;
}

}  // namespace within

#endif
