/* Exercise actual addon sleep requests against an independently clocked
 * producer. No bus or display latency is modeled in these measurements. */
#define REV_HOST
#include "rev.c"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum scenario { FREE, ROUTE_ON, GUIDANCE_HELD, VIDEO_HELD, FACTORY_HELD, NO_OWNER, FREEZE };
static enum scenario trial;
static unsigned offset, period, clock_ms, published, old_schedule;
static unsigned handle, owner_event, owns, signaled, claims, releases, frames;
static unsigned age_total, age_count, adjustments, before, after;
static uint64_t base;
static uint64_t now(void) { return base+clock_ms; }
static int running(void) { return clock_ms<11000; }
static int interval(void) { return clock_ms>=5000 && clock_ms<6500; }
static unsigned latest(void) {
    unsigned t=trial==FREEZE && clock_ms>=5000 && clock_ms<6500 ? 5000 : clock_ms;
    return t-(t+offset)%period;
}
static int fetch(const char *p,void *buf,unsigned n) {
    if (!same(p,REV_DATA)) return -1;
    assert(n==sizeof(struct RevData));
    published=latest();
    unsigned sample=(unsigned)(base+published);
    struct RevData data={REV_MAGIC,sample,1800,5+(int)((published/period)%4),3,0,sample^REV_MAGIC};
    memcpy(buf,&data,n);
    return n;
}
static int signalIdle(uint64_t ms,int on) { signaled=on;return 1; }
static int route(struct cpa_route *r) {
    memset(r,0,sizeof *r);
    r->valid=1;
    r->route_state=trial==ROUTE_ON && interval();
    return 1;
}
static int32_t setting(uint32_t k,int32_t fallback) { return k==3; }
static void logger(const char *msg) {
    unsigned at,reads,total,fast;
    int end=0;
    if (sscanf(msg,"rev: H5 polling at %u fresh %u ageSum %u adjusted %u%n",
               &at,&reads,&total,&fast,&end)==4) {
        assert(end && !msg[end] && at==(unsigned)now());
        age_total+=total;
        age_count+=reads;
        adjustments+=fast;
    }
}
static void advance(uint32_t ms) {
    assert(ms>=40 && ms<=100);
    if (!owns || trial==NO_OWNER || (trial==FREEZE && clock_ms-published>120)) assert(ms==100);
    if (interval() && trial>=ROUTE_ON && trial<=FACTORY_HELD) assert(!owns);
    if (trial==FREEZE && clock_ms>5500 && clock_ms<6500) assert(!owns);
    clock_ms+=old_schedule?100:ms;
}
static chs_t *start(const char *app,uint32_t abi) { return (chs_t *)&handle; }
static void done(chs_t *c) { assert(!owns && !signaled); }
static int poller(chs_t *c,struct chs_event *e) {
    if (!owner_event || trial==NO_OWNER) return 0;
    owner_event=0;
    memset(e,0,sizeof *e);
    e->type=CHS_EV_OWNED;e->display=HUD;e->area=MAP;
    return 1;
}
static int caps(chs_t *c,struct chs_caps *v) {
    memset(v,0,sizeof *v);
    strcpy(v->family,"bmw-6wb");
    struct chs_display_caps *d=&v->display[HUD];
    d->installed=d->available=d->allowed=1;
    d->source=CHS_SRC_PROFILE;
    d->area[MAP].available=d->area[MAP].allowed=d->area[MAP].installed=CHS_KIND_BITMAP;
    if (owns) strcpy(d->area[MAP].owner,APP);
    if (interval()) {
        if (trial==GUIDANCE_HELD) strcpy(d->area[CHS_AREA_GUIDANCE].owner,"carplay");
        if (trial==VIDEO_HELD) strcpy(d->area[MAP].owner,"carplay-video");
        if (trial==FACTORY_HELD) d->factory=1;
    }
    return CHS_OK;
}
static int probe(chs_t *c,uint8_t d,uint8_t a,struct chs_bitmap_info *b) {
    memset(b,0,sizeof *b);
    b->supported=1;b->source=CHS_SRC_MEASURED;
    b->extended.x=-66;b->extended.y=-27;
    b->extended.w=250;b->extended.h=116;
    return CHS_OK;
}
static int claim(chs_t *c,uint8_t d,uint8_t a,uint8_t k,uint32_t flags) {
    assert(!owns && signaled && d==HUD && a==MAP && k==CHS_KIND_BITMAP && flags==CHS_CLAIM_EXTENDED);
    assert(!interval() || trial==FREE || trial==NO_OWNER);
    if (claims && (trial==ROUTE_ON || trial==GUIDANCE_HELD || trial==FACTORY_HELD)) assert(clock_ms>=8900);
    claims++;
    owns=owner_event=1;
    return CHS_OK;
}
static int release(chs_t *c,uint8_t d,uint8_t a) {
    assert(owns && d==HUD && a==MAP);
    releases++;
    owns=owner_event=0;
    return CHS_OK;
}
static int bitmap(chs_t *c,uint8_t d,uint8_t a,const struct chs_bitmap *b) {
    assert(owns && signaled && d==HUD && a==MAP && clock_ms>=2500);
    // The last valid sample immediately preceding a freeze can still be
    // displayed once. A real takeover must always suppress submission.
    assert(!interval() || trial==FREE || trial==NO_OWNER ||
           (trial==FREEZE && published<=5000 && clock_ms<5100));
    assert(published==latest() && clock_ms-published<=500);
    static u32 expected[M1_W*M1_H];
    m1_draw(expected,1800,gear(5+(int)((published/period)%4)),"COMFORT",LAYOUT_FULL,0);
    assert(!memcmp(b->pixels,expected,sizeof expected));
    frames++;
    if (clock_ms<5000) ++before;
    if (clock_ms>=9000) ++after;
    return CHS_OK;
}
static void simulate(int coarse) {
    struct cpa_chs chs={CHS_ABI,start,done,poller,caps,claim,release,NULL,probe,bitmap,NULL};
    struct cpa_host host={.abi=CPA_ADDON_ABI,.log=logger,.now_ms=now,.sleep_ms=advance,
        .running=running,.setting=setting,.route=route,.chs=&chs};
    old_schedule=coarse;
    clock_ms=claims=releases=frames=before=after=age_count=age_total=adjustments=0;
    assert(!cpa_addon_entry()->main(&host));
    assert(before && after && claims==releases);
    if (trial==NO_OWNER) assert(!age_count && !adjustments);
    else assert(age_count>20);
    if (trial==FREE || trial==NO_OWNER) assert(claims==1);
    else assert(claims==2);
}
int main(void) {
    for (unsigned i=0;i<1000;i++) {
        assert(active_delay(5000+i,5000)==active_delay(0xfffffff0u+i,0xfffffff0u));
        unsigned d=active_delay(5000+i,5000);
        assert(d>=40 && d<=100);
        if (i>120 || i<=12) assert(d==100);
    }
    assert(active_delay(10,11)==100);
    trial=FREE;
    for (period=100;period<=103;period+=3) {
        unsigned counts[2]={0},totals[2]={0},pictures[2]={0};
        for (offset=0;offset<100;offset++) {
            base=offset%2 ? 10000u:0xfffff000u;
            for (unsigned old=0;old<2;old++) {
                simulate(old);
                counts[old]+=age_count;
                totals[old]+=age_total;
                pictures[old]+=frames;
            }
        }
        assert(totals[0]*1.0/counts[0]<totals[1]*1.0/counts[1]);
        assert(pictures[0]*100>=pictures[1]*99);
        printf("PASS %u ms writer over 100 offsets: mean observed sample age %.2f -> %.2f ms, frame submissions %u -> %u\n",
               period,totals[1]*1.0/counts[1],totals[0]*1.0/counts[0],pictures[1],pictures[0]);
    }
    period=100;
    for (trial=ROUTE_ON;trial<=FREEZE;trial++) for (offset=0;offset<100;offset+=7) simulate(0);
    puts("PASS timer wrap, route / guidance / video / factory handoff, loss of fresh samples and no ownership");
    return 0;
}
