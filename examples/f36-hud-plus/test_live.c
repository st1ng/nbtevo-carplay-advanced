/* Exercise the actual HUD Plus loop with a changing snapshot and a simulated
 * service. Assertions target the display/ownership contract at its API. */
#define REV_HOST
#include "rev.c"
#include <stdio.h>
#include <string.h>
#include <assert.h>

enum trial { NIGHT, DAY, STALE, REAL_FACTORY, PREEMPT, RESIZE, LOST, ROUTING,
             RESTART, UNKNOWN, NO_FLIP, STUCK, WRONG_GENERATION, TELEMETRY, SWITCH, BAD_RPM,
             FULL_PROFILE, MINI_PROFILE, DIGITAL_PROFILE };
static enum trial test;
static unsigned tick, emitted, held, owned, handle, acquired, released, count, split_read;
static unsigned submitted[16], timing, changes, rpms, sent, busy, pending, maxwait, maxage;
static u32 output[16][M1_W*M1_H], expected[M1_W*M1_H];
static uint64_t now(void) { return 10000u+100u*tick; }
static int running(void) { return tick < (test==TELEMETRY ? 64u:42u); }
static int fetch(const char *path, void *dst, unsigned len) {
    if (!same(path,REV_DATA)) return -1;
    assert(len==sizeof(struct RevData));
    unsigned t=(unsigned)now()-80;
    struct RevData d={REV_MAGIC,t,1800,5,4,0,t^REV_MAGIC};
    if (test==TELEMETRY) {
        if (tick>=26) d.gear=6;
        if (tick>=27) d.rpm=2300;
        if (tick>=28) d.gear=7;
        if (tick>=29) d.rpm=2500;
        if (tick>=30) { d.gear=8; d.rpm=2900; }
        if (tick>=31) d.rpm=2910;
    }
    if (test==STALE && tick>=30) d.gear=9;
    if (test==SWITCH && tick>=32) {
        // Same displayed hundreds at 3999/4000, but the first lamp must light.
        d.rpm=tick==32 ? 3949 : tick==33 ? 3950 : tick==34 ? 3999 : 4000;
    }
    if (test==BAD_RPM && tick>=26 && tick<29)
        d.rpm=tick==26 ? 0 : tick==27 ? 299 : 8001;
    if (test>=FULL_PROFILE)
        d.mode=tick<26 ? 3 : tick<28 ? 4 : tick<33 ? 5 : tick<35 ? 7 : tick<37 ? 3 : 63;
    memcpy(dst,&d,len);
    return len;
}
static int signalIdle(uint64_t stamp,int on) { held=on; return 1; }
static void advance(uint32_t delta) {
    assert(delta==100);
    if (test==BAD_RPM && tick>=26 && tick<29)
        assert(!owned && !held);
    else if (tick>=25 && (test==NIGHT || test==DAY || test==STALE || test>=TELEMETRY))
        assert(owned && held);
    if (tick>=30 && (test==REAL_FACTORY || test==RESTART || test==ROUTING || test==PREEMPT))
        assert(!owned && !held);
    ++tick;
}
static int32_t setting(uint32_t key,int32_t fallback) {
    assert((key==4 || key==5) && fallback==0);
    if (test==SWITCH) {
        if (key==4) return tick==28;
        // The UI can complete a compact -> digital switch between reads.
        if (tick==29 && !split_read++) return 0;
        return tick==26 || tick==27 || (tick>=29 && tick<37);
    }
    return key==4 ? (test==MINI_PROFILE || test==DIGITAL_PROFILE) :
                    (test==DIGITAL_PROFILE || test==BAD_RPM);
}
static int route(struct cpa_route *r) {
    memset(r,0,sizeof *r);
    r->valid=1;
    if (test==ROUTING && tick==30) r->route_state=1;
    return 1;
}
static void logger(const char *line) {
    unsigned at,g,r,s,b,p,w,a;
    int n=0;
    if (sscanf(line,"rev: F36.7 timing at %u gear %u rpm %u sent %u busy %u pending %u wait %u age %u%n",
               &at,&g,&r,&s,&b,&p,&w,&a,&n)!=8) return;
    assert(line[n]==0 && at==now());
    ++timing;
    changes+=g; rpms+=r; sent+=s; busy+=b; pending+=p;
    if (w>maxwait) maxwait=w;
    if (a>maxage) maxage=a;
}
static chs_t *start(const char *app,uint32_t abi) { return (chs_t *)&handle; }
static void done(chs_t *c) { assert(!owned && !held); }
static int poller(chs_t *c,struct chs_event *e) {
    if (tick!=30 || test==TELEMETRY || test==SWITCH || test==BAD_RPM) return 0;
    memset(e,0,sizeof *e);
    if (!emitted++) {
        e->type=CHS_EV_CAPS_CHANGED;
        e->detail=test==DAY ? 0:16;
        return 1;
    }
    if (emitted==2 && (test==PREEMPT || test==RESTART || test==REAL_FACTORY)) {
        e->display=HUD;
        e->area=MAP;
        e->type=test==PREEMPT ? CHS_EV_PREEMPTED : test==RESTART ? CHS_EV_RESTARTED : CHS_EV_FACTORY;
        e->detail=1;
        return 1;
    }
    return 0;
}
static int caps(chs_t *c,struct chs_caps *v) {
    memset(v,0,sizeof *v);
    strcpy(v->family,"bmw-6wb");
    v->generation=test==DAY ? 255:15;
    v->night=test==DAY;
    struct chs_display_caps *d=&v->display[HUD];
    d->installed=d->allowed=d->available=1;
    d->source=CHS_SRC_PROFILE;
    d->area[MAP].available=d->area[MAP].allowed=d->area[MAP].installed=CHS_KIND_BITMAP;
    if (owned) strcpy(d->area[MAP].owner,APP);
    if (tick>=30 && test!=TELEMETRY && test!=SWITCH && test!=BAD_RPM && test!=STUCK && !(test==STALE && tick<32)) {
        v->generation+=test==WRONG_GENERATION ? 2:1;
        v->night=test==UNKNOWN ? 255:test!=DAY && test!=NO_FLIP;
        if (test==LOST) strcpy(d->area[MAP].owner,"other");
    }
    return CHS_OK;
}
static int probe(chs_t *c,uint8_t d,uint8_t a,struct chs_bitmap_info *b) {
    memset(b,0,sizeof *b);
    b->supported=1; b->source=CHS_SRC_MEASURED;
    b->extended.x=-66; b->extended.y=-27;
    b->extended.w=(test==RESIZE && tick>=31) ? 248:250; b->extended.h=116;
    return CHS_OK;
}
static int claim(chs_t *c,uint8_t d,uint8_t a,uint8_t k,uint32_t flags) {
    assert(d==HUD && a==MAP && !owned);
    owned=1; ++acquired;
    return CHS_OK;
}
static int release(chs_t *c,uint8_t d,uint8_t a) {
    assert(owned);
    owned=0;
    if (running()) ++released;
    return CHS_OK;
}
static int bitmap(chs_t *c,uint8_t d,uint8_t a,const struct chs_bitmap *b) {
    assert(owned && count<16 && b->w==M1_W && b->h==M1_H);
    if (test==TELEMETRY && tick==28) return CHS_E_BUSY;
    if (test==TELEMETRY && tick==29) return CHS_E_PENDING;
    if (test==SWITCH && tick==26) return CHS_E_BUSY;
    memcpy(output[count],b->pixels,sizeof output[0]);
    submitted[count++]=tick;
    return CHS_OK;
}
static void frame(unsigned index,int rpm,char gear,int night) {
    m1_draw(expected,rpm,gear,"SPORT",0,night);
    assert(index<count && !memcmp(output[index],expected,sizeof expected));
}
// Check the scheduler against the actual pixels at every integer boundary.
// A 50 RPM threshold can miss crossings or send an identical picture.
static void check_pixels(void) {
    for (int layout=LAYOUT_FULL;layout<=LAYOUT_DIGITAL;layout++) {
        for (const char *g="4P";*g;g++) {
            m1_draw(output[0],300,*g,"SPORT",layout,0);
            for (int r=301;r<=8000;r++) {
                m1_draw(output[r&1],r,*g,"SPORT",layout,0);
                int different=memcmp(output[0],output[1],sizeof output[0])!=0;
                assert(rpm_changed(layout,*g,r,r-1)==different);
                assert(rpm_changed(layout,*g,r-1,r)==different);
            }
        }
    }
    assert(!rpm_changed(LAYOUT_FULL,'4',1850,1800));
    assert(rpm_changed(LAYOUT_FULL,'4',1867,1866));
    puts("PASS 46,200 adjacent RPM steps: redraw matches pixel changes in both directions");
}
int main(void) {
    check_pixels();
    struct cpa_chs chs={CHS_ABI,start,done,poller,caps,claim,release,NULL,probe,bitmap,NULL};
    struct cpa_host host={.abi=CPA_ADDON_ABI,.log=logger,.now_ms=now,.sleep_ms=advance,
        .running=running,.setting=setting,.route=route,.chs=&chs};
    for (test=NIGHT;test<=DIGITAL_PROFILE;++test) {
        count=tick=emitted=acquired=released=timing=changes=rpms=sent=busy=pending=maxwait=maxage=0;
        assert(cpa_addon_entry()->main(&host)==0);
        assert(acquired==(test==BAD_RPM ? 2u : 1u) && count && submitted[0]==25);
        if (test==NIGHT || test==DAY || test==STALE) {
            assert(!released && count==2 && submitted[1]>=31 && submitted[1]<=34);
            if (test==STALE) assert(submitted[1]>=32);
            frame(0,1800,'1',test==DAY);
            frame(1,1800,test==STALE ? '5':'1',test!=DAY);
        } else if (test>=FULL_PROFILE) {
            static const unsigned updates[]={25,26,28,31,33,35,37};
            static const char *const labels[]={"COMFORT","SPORT","SPORT+","SPORT+","ECO PRO","COMFORT",""};
            assert(!released && count==7);
            for (unsigned i=0;i<count;i++) {
                assert(submitted[i]==updates[i]);
                m1_draw(expected,1800,'1',labels[i],test-FULL_PROFILE,i>=3);
                assert(!memcmp(expected,output[i],sizeof expected));
                // Reassert on a light transition even when the resulting
                // amber is identical. Digital also omits mode labels.
                if (i) assert((memcmp(output[i-1],output[i],sizeof expected)==0)==
                              (i==3 || (test==DIGITAL_PROFILE && (i==2 || i==6))));
            }
        } else if (test==SWITCH) {
            static const unsigned ticks[]={25,27,28,29,32,33,35,37};
            static const int layouts[]={0,2,1,2,2,2,2,0};
            static const int values[]={1800,1800,1800,1800,3949,3950,4000,4000};
            assert(count==8 && !released && busy==1);
            for (unsigned i=0;i<count;i++) {
                assert(submitted[i]==ticks[i]);
                m1_draw(expected,values[i],'1',"SPORT",layouts[i],0);
                assert(!memcmp(expected,output[i],sizeof expected));
                assert(!i || memcmp(output[i-1],output[i],sizeof expected));
            }
        } else if (test==BAD_RPM) {
            assert(released==1 && count==2 && submitted[1]==29);
        } else if (test==TELEMETRY) {
            assert(!released && count==5);
            assert(submitted[1]==26 && submitted[2]==27 && submitted[3]==30 && submitted[4]==60);
            frame(1,1800,'2',0); frame(2,2300,'2',0); frame(3,2900,'4',0);
            assert(timing && timing<=3 && changes==3 && rpms==4 && sent==5);
            assert(busy==1 && pending==1 && maxwait==200 && maxage==80);
        } else assert(released==1 && count==1);
    }
    puts("PASS live colour, stale probes, generation wrap, priority, telemetry changes, busy latest frame and diagnostics");
    puts("PASS three layouts, in-place selection, busy retry, RPM validity, profile and night transitions");
}
