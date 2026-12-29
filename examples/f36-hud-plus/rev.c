// F36 HUD-only adapter. Rendering by HUD Plus, arbitration and output by clusterhud.
#include "cpa_addon.h"
#include "f36rev.h"
#include "m1.h"
#define APP "f36-rev"
#define HUD CHS_DISPLAY_HUD
#define MAP CHS_AREA_MAP
#define MODE "/var/opt/hmi/data/rw/carplaymenu/hud_mode_hud"
#define TEST "/dev/shmem/carplay-test.run"
static int same(const char *p, const char *s) {
    while (*s && *p == *s) ++p, ++s;
    return !*p && !*s;
}
#ifndef REV_HOST
// Clang lowers the renderer's unsigned division to this EABI helper.
unsigned __aeabi_uidiv(unsigned n, unsigned d) { return sl_udiv(n,d); }
// Local EABI helpers for the small capability snapshot and initial state.
// Keep M1's exact import table and support unaligned source buffers.
void __aeabi_memcpy(void *d, const void *s, __SIZE_TYPE__ n) {
    volatile unsigned char *dst=d;
    const unsigned char *src=s;
    while (n--) *dst++=*src++;
}
void __aeabi_memclr8(void *d, __SIZE_TYPE__ n) {
    volatile unsigned char *dst=d;
    while (n--) *dst++=0;
}
extern int open(const char *, int, ...);
extern long read(int, void *, unsigned long);
extern long write(int, const void *, unsigned long);
extern int close(int);
static int fetch(const char *path, void *buf, unsigned size) {
    int fd = open(path, 0);
    if (fd < 0) return -1;
    int n = read(fd, buf, size);
    close(fd);
    return n;
}
static int signalIdle(uint64_t ms, int on) {
    unsigned t = (unsigned)((ms * 1000) >> 10);
    unsigned pair[2] = {t, on ? t ^ REV_MAGIC : t};
    int fd = open(REV_HOLD, 0x101, 0644);
    if (fd < 0) return 0;
    int ok = write(fd, pair, sizeof pair) == sizeof pair;
    close(fd);
    return ok;
}
#else
static int fetch(const char *, void *, unsigned);
static int signalIdle(uint64_t, int);
#endif
static int testing(uint64_t ms) {
    char buf[24];
    int n = fetch(TEST, buf, sizeof buf);
    unsigned end = 0;
    for (int i=0; i<n && buf[i]>='0' && buf[i]<='9'; ++i) end = 10*end + buf[i]-'0';
    return end > (unsigned)((ms*1000) >> 20);
}
static int disabled(void) {
    char buf[16];
    int n = fetch(MODE, buf, sizeof buf-1);
    if (n < 0) return 0; // older installs infer the mode from switches
    while (n && (buf[n-1]=='\n' || buf[n-1]=='\r')) --n;
    buf[n] = 0;
    return !(same(buf,"map") || same(buf,"arrows") || same(buf,"guidance"));
}
static char gear(int g) {
    if (g >= 1 && g <= 4) return "-NRPD"[g];
    return g >= 5 && g <= 13 ? '1'+g-5 : '-';
}
static const char *mode(int m) {
    switch (m) {
    case 2: case 9: return "COMFORT+";
    case 3: return "COMFORT";
    case 4: return "SPORT";
    case 5: return "SPORT+";
    case 7: return "ECO PRO";
    case 8: return "ECO PRO+";
    default: return "";
    }
}
static u32 pixels[M1_W*M1_H];
static int picture(const struct cpa_chs *api, chs_t *c, const struct RevData *v, int layout, int night) {
    m1_draw(pixels, layout==LAYOUT_COMPACT ? 0 : v->rpm, gear(v->gear), mode(v->mode), layout, night);
    struct chs_bitmap b = {0};
    b.x = M1_X; b.y = M1_Y; b.w = M1_W; b.h = M1_H;
    b.flags = CHS_BMP_EXTENDED; b.format = CHS_PIX_ARGB8888; b.pixels = pixels;
    return api->bitmap(c, HUD, MAP, &b);
}
enum { WAIT, ROUTE, TESTER, OFF, OEM, OTHER, BOX, QUIET, HANDOFF, READY, FAIL, NO_RPM, NO_SERVICE, HOLDING };
enum { NO_HOLD, ENTERING, HELD, LEAVING, CONFIRM_FREE };
static const char *const messages[] = {
    "rev: waiting for telemetry", "rev: CarPlay navigation", "rev: tester",
    "rev: HUD off", "rev: factory priority", "rev: other owner",
    "rev: waiting for 6WB extended HUD", "rev: quiet interval", "rev: waiting for map release",
    "rev: idle display", "rev: service refusal", "rev: waiting for fresh RPM", "rev: service unavailable"
};
struct state {
    uint64_t until, last, beat;
    int claimed, signal, log, sent, rpm, gear, mode, layout, night;
    // CAPS_CHANGED may arrive before the refreshed caps and probe replies.
    uint64_t checked_at;
    unsigned generation;
    int raw_night, checking, expected;
    int owned, phase;
    uint64_t hold_start, edge;
    struct chs_display_caps display;
    struct chs_bitmap_info box;
};
static int equal_bytes(const void *left, const void *right, unsigned n) {
    const u8 *a=left, *b=right;
    for (unsigned i=0; i<n; ++i) if (a[i]!=b[i]) return 0;
    return 1;
}
static void delay_until(struct state *s, uint64_t deadline) {
    if (deadline>s->until) s->until=deadline;
}
static void fallback(const struct cpa_host *h, struct state *s, uint64_t now) {
    if (!s->phase) return;
    h->log("rev: H4 factory fallback");
    s->phase=NO_HOLD;
    delay_until(s,now+2500);
}
/* FACTORY end is only delivered to current claimants. We drop the claim
 * on begin, so require the next two broadcast generations AND an observed
 * factory=1 -> 0 transition. Never shorten a wait on a caps event alone. */
static int factory_caps(struct state *s, uint64_t now, const struct chs_caps *caps) {
    const struct chs_display_caps *d=&caps->display[HUD];
    if (caps->night!=s->raw_night || now-s->hold_start>=60000) return QUIET;
    if ((s->phase==ENTERING || s->phase==LEAVING) && now-s->edge>=500) return QUIET;
    if (s->phase==ENTERING && caps->generation==s->generation && !d->factory) return HOLDING;
    if (d->factory) {
        if (s->phase==CONFIRM_FREE || caps->generation!=s->generation+1u) return QUIET;
        if (s->phase==ENTERING) s->phase=HELD;
        return HOLDING;
    }
    if ((s->phase!=LEAVING && s->phase!=CONFIRM_FREE) || caps->generation!=s->generation+2u)
        return QUIET;
    for (int i=0;i<CHS_AREAS;i++)
        if (d->area[i].owner[0] || d->area[i].owner_level!=255 || d->area[i].overlays)
            return OTHER;
    return READY;
}
// The transmit time estimate changes with each completed image. The owner
// also changes after a successful initial claim. Compare all other HUD fields.
static int check_display(struct state *s, uint64_t now, struct chs_caps *caps, struct chs_bitmap_info *box) {
    struct chs_display_caps *d=&caps->display[HUD];
    struct chs_area_caps *map=&d->area[MAP];
    int mine=same(map->owner,APP);
    for (unsigned i=0; i<sizeof map->owner; i++) map->owner[i]=0;
    map->owner_level=0;
    box->calls_per_picture=box->ms_per_picture=0;
    if (s->phase) {
        if (!equal_bytes(&s->display,d,sizeof *d) || !equal_bytes(&s->box,box,sizeof *box))
            return QUIET;
        if (s->phase==LEAVING) {
            s->phase=CONFIRM_FREE;
            s->edge=now;
        }
        // A probe reply has no generation. Check both copies for three
        // further 100 ms ticks before allowing a fresh frame.
        if (now-s->edge<300) return HOLDING;
        if (now-s->edge>=500) return QUIET;
    }
    if (s->checking) {
        // Never send against the old cached generation. One more poll also
        // lets the parallel bitmap probe refresh (its ABI has no generation).
        if (now-s->checked_at>=500) return QUIET;
        if (caps->generation==s->generation || now==s->checked_at) return READY;
        if (!mine || caps->generation!=s->generation+1u || (caps->generation & 255u)!=(unsigned)s->expected ||
            caps->night>1 || s->raw_night>1 || caps->night==s->raw_night ||
            !equal_bytes(&s->display,d,sizeof *d) || !equal_bytes(&s->box,box,sizeof *box)) return QUIET;
        s->checking=0;
    }
    s->generation=caps->generation;
    s->raw_night=caps->night;
    s->display=*d;
    s->box=*box;
    return READY;
}
static int evaluate(const struct cpa_host *h, chs_t *c, struct state *s, uint64_t now, struct RevData *v, int layout, int *night) {
    struct cpa_route route;
    if (!h->route(&route) || (route.valid && route.route_state != 0 && route.route_state != 2)) return ROUTE;
    if (testing(now)) return TESTER;
    if (disabled()) return OFF;
    if (fetch(REV_DATA, v, sizeof *v) != sizeof *v || v->magic != REV_MAGIC ||
        (v->at ^ v->end) != REV_MAGIC || !revFresh((unsigned)now,v->at,500)) return WAIT;
    if (v->nav > 0) return OEM;
    if (layout!=LAYOUT_COMPACT && (v->rpm < 300 || v->rpm > 8000)) return NO_RPM;
    if (layout==LAYOUT_COMPACT && gear(v->gear)=='-' && !*mode(v->mode)) return WAIT;
    struct chs_caps caps;
    struct chs_bitmap_info box;
    const struct cpa_chs *a = h->chs;
    if (a->caps(c,&caps) != CHS_OK || !same(caps.family,"bmw-6wb")) return BOX;
    struct chs_display_caps *d = &caps.display[HUD];
    if (s->phase) {
        int status=factory_caps(s,now,&caps);
        if (status!=READY) return status;
        if (layout!=s->layout || h->setting(3,0)!=1 || !revFresh((unsigned)now,v->at,200)) return QUIET;
    }
    if (d->factory) return OEM;
    if (!d->available || !(d->area[MAP].available & CHS_KIND_BITMAP) ||
        a->bitmap_probe(c,HUD,MAP,&box) != CHS_OK || !box.supported ||
        (box.source != CHS_SRC_MEASURED && d->source != CHS_SRC_PROFILE && d->source != CHS_SRC_MEASURED) ||
        box.extended.x != -66 || box.extended.y != -27 || box.extended.w < 248 || box.extended.w > 250 ||
        box.extended.h != 116) return BOX;
    *night = caps.night == 1;
    const char *owner = d->area[MAP].owner;
    if (d->area[CHS_AREA_GUIDANCE].owner[0] || d->area[CHS_AREA_SIDE].owner[0]) return OTHER;
    if (*owner && !same(owner,APP) && !same(owner,"carplay-video")) return OTHER;
    if (now < s->until && !s->phase) return QUIET;
    return same(owner,"carplay-video") ? HANDOFF : check_display(s,now,&caps,&box);
}
static void drop(const struct cpa_chs *a, chs_t *c, struct state *s, uint64_t now, int keep) {
    if (s->claimed) a->release(c,HUD,MAP);
    s->owned = s->claimed = s->sent = s->checking = 0;
    if (!keep && s->signal) {
        signalIdle(now,0);
        s->signal = 0;
    }
}
// Aggregate counts and worst local delay only. Never log actual vehicle
// values, route fields or client names. Age is the file age, not signal age.
struct timing {
    uint64_t report, since;
    int valid, gear, rpm, waiting;
    unsigned changes, rpms, sent, busy, pending, wait, age;
    unsigned fresh, age_sum, adjusted, sample_at;
    int sampled;
};
/* The HMI publishes every 100 ms on CLOCK_MONOTONIC. Sleeping a fixed
 * 100 ms from the end of each render can leave us reading the previous
 * sample just before the next publication. Aim 12 ms after the next
 * nominal publication, including time spent submitting this frame.
 * Never wait for a file or predict a vehicle value. The normal 100 ms
 * loop remains the upper bound, even if the source stalls or restarts. */
static unsigned active_delay(unsigned now, unsigned at) {
    unsigned age=now-at;
    if (age<=12 || age>120) return 100;
    return age>=72 ? 40 : 112-age;
}
static unsigned sample_delay(struct timing *t, unsigned read_at, unsigned done_at, unsigned stamp) {
    unsigned age=read_at-stamp;
    if ((!t->sampled || stamp!=t->sample_at) && age<=500) {
        t->sampled=1;
        t->sample_at=stamp;
        ++t->fresh;
        t->age_sum+=age;
    }
    unsigned delay=active_delay(done_at,stamp);
    if (delay<100) ++t->adjusted;
    return delay;
}
static char *field(char *p, const char *tag, unsigned value) {
    while (*tag) *p++=*tag++;
    char digits[10];
    unsigned n=0;
    do {
        unsigned q=sl_udiv(value,10);
        digits[n++]=(char)('0'+value-q*10);
        value=q;
    } while (value);
    while (n) *p++=digits[--n];
    return p;
}
static void report(const struct cpa_host *h, struct timing *t, uint64_t now) {
    if (!(t->changes || t->rpms || t->sent || t->busy || t->pending || t->fresh || t->adjusted)) return;
    // Nine constant labels and at most ten digits each.
    char line[192];
    char *p=field(line,"rev: F36.7 timing at ",(unsigned)now);
    p=field(p," gear ",t->changes);
    p=field(p," rpm ",t->rpms);
    p=field(p," sent ",t->sent);
    p=field(p," busy ",t->busy);
    p=field(p," pending ",t->pending);
    p=field(p," wait ",t->wait);
    *field(p," age ",t->age)=0;
    h->log(line);
    if (t->fresh || t->adjusted) {
        p=field(line,"rev: H5 polling at ",(unsigned)now);
        p=field(p," fresh ",t->fresh);
        p=field(p," ageSum ",t->age_sum);
        *field(p," adjusted ",t->adjusted)=0;
        h->log(line);
        t->fresh=t->age_sum=t->adjusted=0;
    }
    t->changes=t->rpms=t->sent=t->busy=t->pending=t->wait=t->age=0;
    t->report=now;
}
static void observe(struct timing *t, const struct RevData *v, uint64_t now, int changed) {
    if (t->valid) {
        t->changes+=t->gear!=v->gear;
        t->rpms+=t->rpm!=v->rpm;
    }
    t->gear=v->gear;
    t->rpm=v->rpm;
    t->valid=1;
    unsigned age=(unsigned)now-v->at;
    if (age<=500 && age>t->age) t->age=age;
    if (!changed) t->waiting=0;
    else if (!t->waiting) {
        t->waiting=1;
        t->since=now;
    }
    if (t->waiting && now-t->since>t->wait) t->wait=(unsigned)(now-t->since);
}
static int rpm_changed(int layout,char g,int rpm,int prev) {
    if (layout==LAYOUT_COMPACT) return 0;
    if (layout==LAYOUT_DIGITAL)
        return digital_rpm(rpm)!=digital_rpm(prev) ||
            (forward_gear(g) && m1_stage(rpm)!=m1_stage(prev));
    return band_tip(rpm)!=band_tip(prev) ||
           (forward_gear(g) && m1_stage(rpm)!=m1_stage(prev));
}
static int selected_layout(const struct cpa_host *h,int previous) {
    // H2 had only a4. The H3 menu writes the new selection before removing
    // the old flag. Recheck a5 if the reads straddled compact -> digital.
    if (h->setting(5,0)==1) return LAYOUT_DIGITAL;
    if (h->setting(4,0)==1) return LAYOUT_COMPACT;
    if (previous==LAYOUT_COMPACT && h->setting(5,0)==1) return LAYOUT_DIGITAL;
    return LAYOUT_FULL;
}
static int run(const struct cpa_host *h) {
    if (!h || h->abi != CPA_ADDON_ABI || !h->chs || h->chs->abi != CHS_ABI) return 1;
    const struct cpa_chs *a = h->chs;
    chs_t *c = a->open(APP,CHS_ABI);
    if (!c) return 1;
    h->log("rev: F36.7-H5 live HUD");
    struct state s = {0};
    struct timing stats={0};
    stats.report=h->now_ms();
    uint64_t reopenAt = 0;
    unsigned reopens = 0;
    int limitLogged = 0;
    s.log = -1;
    s.until = h->now_ms()+2500;
    while (h->running()) {
        uint64_t now = h->now_ms();
        struct chs_event ev;
        struct RevData v;
        int layout = selected_layout(h,s.layout);
        int night = 0, rejected = 0, unavailable = 0;
        for (int i=0; i<64; ++i) {
            int r = a->poll(c,&ev);
            if (r != 1) {
                if (r==CHS_E_NOSVC) unavailable=1;
                else if (r<0 && r!=CHS_E_PENDING) rejected=1;
                break;
            }
            if (ev.type == CHS_EV_REFUSED) rejected=1;
            if (s.phase==HELD && ev.type==CHS_EV_CAPS_CHANGED && !ev.display && !ev.area &&
                ev.detail==((s.generation+2u)&255u) && now-s.hold_start>=8000 && now-s.hold_start<60000) {
                // Bound the shortcut to a sustained hold, outside the
                // opening burst and before the paired-warning timeout.
                s.phase=LEAVING;
                s.edge=now;
                continue;
            }
            if (ev.type==CHS_EV_RESTARTED || ev.type==CHS_EV_CAPS_CHANGED ||
                (ev.display==HUD && ev.type!=CHS_EV_BITMAP_FREE)) fallback(h,&s,now);
            if (ev.type==CHS_EV_CAPS_CHANGED && s.sent && s.claimed &&
                !s.checking && ev.display==0 && ev.area==0 && now>=s.until) {
                s.checking=1;
                s.expected=ev.detail;
                s.checked_at=now;
            } else if (ev.type==CHS_EV_RESTARTED || ev.type==CHS_EV_CAPS_CHANGED) {
                drop(a,c,&s,now,0);
                delay_until(&s,now+2500);
            }
            if (ev.display != HUD) continue;
            if (ev.type == CHS_EV_FACTORY || ev.type == CHS_EV_PREEMPTED) {
                if (ev.type==CHS_EV_FACTORY && ev.detail==1 && s.checking && s.owned &&
                    s.sent && s.claimed && s.raw_night<=1 && now>=s.until &&
                    now-s.checked_at<500 && (unsigned)s.expected==((s.generation+1u)&255u)) {
                    s.phase=ENTERING;
                    s.edge=s.hold_start=now;
                }
                drop(a,c,&s,now,0);
                delay_until(&s,now+2500);
            }
            if (ev.type == CHS_EV_OWNED && ev.area == MAP && s.claimed) {
                s.owned=1;
                h->log("rev: HUD owned");
            }
        }
        int checking=s.checking;
        int why = unavailable ? NO_SERVICE : rejected ? FAIL : evaluate(h,c,&s,now,&v,layout,&night);
        if (why==HOLDING) why=OEM;
        else if (s.phase && why==READY) {
            h->log("rev: H4 factory resume");
            s.phase=NO_HOLD;
            s.until=now;
        } else fallback(h,&s,now);
        if (checking && why!=READY) {
            h->log("rev: F36.7 caps fallback");
            delay_until(&s,now+2500);
            if (why==HANDOFF) why=QUIET;
        } else if (checking && !s.checking) h->log("rev: F36.7 recolour");
        if (why==ROUTE || why==OEM || why==TESTER || why==OTHER) delay_until(&s,now+2500);
        if (why==HANDOFF || why==READY) {
            if (!s.signal || now-s.beat>=250) {
                if (!signalIdle(now,1)) why = FAIL;
                else { s.signal=1; s.beat=now; }
            }
        }
        if (why==READY && !s.claimed) {
            int r = a->claim(c,HUD,MAP,CHS_KIND_BITMAP,CHS_CLAIM_EXTENDED);
            if (r==CHS_OK || r==CHS_E_PENDING) s.claimed=1;
            else why=FAIL;
        }
        int changed=0;
        if (why==READY) {
            changed=s.sent && (layout!=s.layout || night!=s.night || v.gear!=s.gear || v.mode!=s.mode ||
                rpm_changed(layout,gear(v.gear),v.rpm,s.rpm));
            observe(&stats,&v,now,changed);
        } else stats.valid=stats.waiting=0;
        // At most once per poll. A busy service gets the newest reading on
        // the next poll, never an old picture queued for retry by this addon.
        if (why==READY && !s.checking && (!s.sent || changed || now-s.last>=3000)) {
            int r=picture(a,c,&v,layout,night);
            if (r==CHS_OK) {
                stats.sent++;
                stats.waiting=0;
                if (!s.sent) h->log("rev: bitmap accepted");
                if (!s.sent || s.layout!=layout)
                    h->log(layout==LAYOUT_DIGITAL ? "rev: H3 digital submitted" :
                           layout==LAYOUT_COMPACT ? "rev: M1 compact submitted" : "rev: M1 full submitted");
                if (!s.sent || !!*mode(s.mode)!=!!*mode(v.mode))
                    h->log(*mode(v.mode) ? "rev: M1 mode valid" : "rev: M1 mode missing");
                if (!s.sent || s.night!=night || s.mode!=v.mode)
                    h->log(theme_for(mode(v.mode),night)->tag);
                s.sent=1; s.last=now; s.layout=layout; s.night=night;
                s.gear=v.gear; s.mode=v.mode; s.rpm=v.rpm;
            } else if (r==CHS_E_BUSY) stats.busy++;
            else if (r==CHS_E_PENDING) stats.pending++;
            else why=FAIL;
        }
        unsigned delay=100;
        if (why==READY && s.owned && s.sent && !s.phase && !s.checking && !checking && !stats.waiting)
            delay=sample_delay(&stats,(unsigned)now,(unsigned)h->now_ms(),v.at);
        else stats.sampled=0;
        if (now-stats.report>=5000) report(h,&stats,now);
        if (why==FAIL || why==NO_SERVICE) s.until=now+5000;
        if (why!=READY) drop(a,c,&s,now,why==HANDOFF);
        if (why!=s.log) { h->log(messages[why]); s.log=why; }
        // A failed socket open leaves a live client that can only poll NOSVC. Give normal HELLO
        // retries 5/10/20 s first. Count reopens per worker: OK can also mean waiting for WELCOME.
        if (!unavailable) reopenAt=0;
        else if (reopens<3) {
            if (!reopenAt) reopenAt=now+(5000u<<reopens);
            else if (now>=reopenAt) {
                h->log("rev: reopening service client");
                a->close(c);
                c=a->open(APP,CHS_ABI);
                if (!c) {
                    h->log("rev: service reopen failed");
                    return 1;
                }
                ++reopens;
                reopenAt=0;
            }
        } else if (!limitLogged) {
            h->log("rev: service reopen limit reached");
            limitLogged=1; // Keep polling the final client in case the service returns later.
        }
        h->sleep_ms(delay);
    }
    drop(a,c,&s,h->now_ms(),0);
    report(h,&stats,h->now_ms());
    a->close(c);
    return 0;
}
__attribute__((visibility("default"))) const struct cpa_addon *cpa_addon_entry(void) {
    static const struct cpa_addon addon = {CPA_ADDON_ABI, APP, "1.0.9-f36.7-h5", run, 0};
    return &addon;
}
