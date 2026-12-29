#define REV_HOST
#include "rev.c"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned tick, submitted, claims, releases, holding, owned, stops, wait, masks;
enum scenario { DISPLAY, RECOVER, TRANSIENT, UNAVAILABLE, OPEN_FAIL, CANCEL };
static enum scenario scenario;
static unsigned start_tick, deadline=220, starts, retries, limits, failures, unavailable;
static unsigned elapsed(void) {return tick-start_tick;}
static uint64_t now(void) {return tick*100ull+10000ull;}
static int fetch(const char *p,void *buf,unsigned size) {
    if (same(p,MODE)) { if (tick==123) {memcpy(buf,"off",3);return 3;} memcpy(buf,"map",3); return 3;}
    if (same(p,TEST)) { if(tick==92){memcpy(buf,"99",2);return 2;} return -1; }
    assert(same(p,REV_DATA) && size==sizeof(struct RevData));
    unsigned t=now();
    if (tick==119) t-=600;
    struct RevData v={REV_MAGIC,t,3100+(int)tick*5,8,4,tick==64,t^REV_MAGIC};
    if (tick==120) v.end=0;
    if (tick==121 || tick>=151) v.rpm=-1;
    if (tick==122) v.magic=0;
    memcpy(buf,&v,sizeof v);return sizeof v;
}
static int signalIdle(uint64_t ms,int on){assert(ms==now()); holding=on;return 1;}
static int running(void){return tick<deadline;}
static void sleepMs(uint32_t n){
    assert(n==100);
    if (scenario!=DISPLAY) {
        unsigned t=elapsed();
        int visible=0;
        if (scenario==RECOVER) visible=(t>=25 && t<30) || t>=165;
        if (scenario==TRANSIENT) visible=t>=260;
        if (scenario==UNAVAILABLE) visible=t>=949;
        if (scenario==CANCEL) visible=t>=25 && t<30;
        if (owned!=(unsigned)visible || holding!=(unsigned)visible)
            fprintf(stderr,"case %d tick %u: expected %d, owned %u, holding %u\n",scenario,t,visible,owned,holding);
        assert(owned==(unsigned)visible && holding==(unsigned)visible);
        ++tick;
        return;
    }
    if(tick<25 || (tick>=34 && tick<62) || (tick>=64 && tick<89) || (tick>=92 && tick<117) ||
       (tick>=119 && tick<=125) || (tick>=159 && tick<184) || (tick>=188 && tick<213)) assert(!owned && !holding);
    if(tick==25 || tick==26) assert(holding && !owned);
    if(tick==31 || tick==62 || tick==89 || tick==117 || tick==151 || tick==184 || tick==215) assert(holding && owned);
    tick++;
}
static int32_t setting(uint32_t a,int32_t b){assert(a==4 || a==5);return a==4 && tick>=151;}
static int route(struct cpa_route *r){
    r->valid=1;
    r->route_state=tick>=34 && tick<=37 ? (int[]){1,3,5,6}[tick-34] : 0;
    if (scenario==RECOVER && elapsed()>=90 && elapsed()<=110) r->route_state=1;
    return 1;
}
static unsigned handles[4], opened[4];
static chs_t *start(const char *app,uint32_t abi){
    assert(same(app,APP) && abi==CHS_ABI && !owned && !holding);
    assert(starts==stops && starts<4);
    opened[starts]=elapsed();
    ++starts;
    if (scenario==OPEN_FAIL && starts==2) return NULL;
    return (chs_t*)&handles[starts-1];
}
static void end(chs_t *c){
    assert(!owned && !holding && starts==stops+1 && c==(chs_t*)&handles[stops]);
    stops++;
}
static int poller(chs_t *c,struct chs_event *e){
    static unsigned last;
    assert(starts==stops+1 && c==(chs_t*)&handles[stops]);
    unsigned t=elapsed();
    if ((scenario==RECOVER || scenario==CANCEL) && t>=30 && starts==1) return CHS_E_NOSVC;
    if (scenario==OPEN_FAIL) return CHS_E_NOSVC;
    if (scenario==UNAVAILABLE && t<900) {
        // A new client may return OK while waiting for WELCOME. This must not reset its retry budget.
        if (starts>1 && t-opened[starts-1]<=3) return CHS_OK;
        return CHS_E_NOSVC;
    }
    if (scenario==TRANSIENT) {
        if (t<81) return t==40 ? CHS_OK : CHS_E_NOSVC;
        if (t<151) return CHS_E_ABI;
        if (t<=210 && tick!=last) {
            last=tick; e->display=HUD; e->type=CHS_EV_REFUSED; return 1;
        }
    }
    if (tick!=last && (tick==159 || tick==188)) {
        last=tick; e->display=HUD;e->type=tick==159 ? CHS_EV_FACTORY : CHS_EV_RESTARTED;e->detail=1;return 1;
    }
    return 0;
}
static int caps(chs_t *c,struct chs_caps *v) {
    memset(v,0,sizeof *v);strcpy(v->family,tick==124?"other":"bmw-6wb");
    struct chs_display_caps *d=&v->display[HUD];
    if (scenario==RECOVER && elapsed()>=111 && elapsed()<=140) d->factory=1;
    d->available=1; d->source=CHS_SRC_PROFILE; d->area[MAP].available=CHS_KIND_BITMAP;
    if (tick==25 || tick==26) strcpy(d->area[MAP].owner,"carplay-video");
    else if (owned) strcpy(d->area[MAP].owner,APP);
    if(tick>=151) v->night=1;
    return CHS_OK;
}
static int probe(chs_t *c,uint8_t d,uint8_t a,struct chs_bitmap_info *b){
    assert(d==HUD && a==MAP);
    memset(b,0,sizeof *b); b->supported=1;b->extended.x=-66;b->extended.y=-27;
    b->extended.w=tick==125 ? 180:250;b->extended.h=116;return 0;
}
static int claim(chs_t *c,uint8_t d,uint8_t a,uint8_t kinds,uint32_t flags){
    assert(holding && !owned && d==HUD && a==MAP && kinds==CHS_KIND_BITMAP && flags==CHS_CLAIM_EXTENDED);
    claims++;owned=1;return CHS_OK;
}
static int release(chs_t *c,uint8_t d,uint8_t a){assert(owned && d==HUD && a==MAP);owned=0;releases++;return 0;}
static int bitmap(chs_t *c,uint8_t d,uint8_t a,const struct chs_bitmap *b) {
    assert(owned && d==HUD && a==MAP && b->w==192 && b->h==96 && b->x==-34 && b->y==-12 &&
        b->flags==CHS_BMP_EXTENDED && b->format==CHS_PIX_ARGB8888);
    if (tick==27){wait++;return CHS_E_BUSY;}
    unsigned ink=0;
    for(unsigned i=0;i<192*96;i++)ink+=!!(pixels[i]&0xffffff);
    assert(ink>100 && ink<192*96);
    unsigned bit=tick>=151 ? 2:1;
    if (!(masks&bit)){
        FILE*f=fopen(bit==1 ? "out/rev-full.raw":"out/rev-mini.raw","wb");
        assert(f && fwrite(pixels,1,sizeof pixels,f)==sizeof pixels);fclose(f);masks|=bit;
        printf("frame %u: %u pixels\n",bit,ink);
    }
    submitted++;
    return 0;
}
static void say(const char *line){
    if (same(line,"rev: service unavailable")) ++unavailable;
    if (same(line,"rev: reopening service client")) ++retries;
    if (same(line,"rev: service reopen limit reached")) ++limits;
    if (same(line,"rev: service reopen failed")) ++failures;
    printf("%u %s\n",tick,line);
}
static void exercise(const struct cpa_host *host,enum scenario which,unsigned duration){
    scenario=which;
    start_tick=tick=300; // The display fixture above tick 219 has valid mini telemetry, no test mode or route.
    deadline=tick+duration;
    starts=stops=claims=releases=submitted=retries=limits=failures=unavailable=0;
    assert(cpa_addon_entry()->main(host)==(which==OPEN_FAIL ? 1 : 0));
    assert(!holding && !owned && claims==releases);
    assert(starts==stops+failures && starts==1+retries && unavailable>0);
    assert(failures==(which==OPEN_FAIL) && limits==(which==UNAVAILABLE));
    assert(which==OPEN_FAIL || tick==deadline);
}
int main(void) {
    struct cpa_chs chs={CHS_ABI,start,end,poller,caps,claim,release,NULL,probe,bitmap,NULL};
    struct cpa_host host={.abi=CPA_ADDON_ABI,.log=say,.now_ms=now,.sleep_ms=sleepMs,.running=running,.setting=setting,.route=route,.chs=&chs};
    assert(gear(1)=='N' && gear(2)=='R' && gear(3)=='P' && gear(4)=='D' && gear(5)=='1' && gear(12)=='8' && gear(14)=='-');
    assert(revNumber("{\"RPMSpeed\":850.0}","RPMSpeed")==850 && revNumber("{\"gear\":-1}","gear")==-1);
    assert(revNumber("{\"gear\":1e3}","gear")==-1 && revNumber("{\"other\":3}","gear")==-1);
    assert(revFresh(10,0xfffffff0,50) && !revFresh(2000,10,500));
    const struct cpa_addon *a=cpa_addon_entry();
    assert(same(a->name,APP) && a->main(&host)==0);
    assert(submitted && claims==releases && stops && masks==3 && wait);
    printf("PASS %u ticks, %u submissions, %u claims, %u releases\n",tick,submitted,claims,releases);
    exercise(&host,RECOVER,180);
    assert(starts==2 && opened[1]==80 && claims==2 && submitted>=2);
    exercise(&host,TRANSIENT,270);
    assert(starts==1 && unavailable==2 && claims==1 && submitted);
    exercise(&host,UNAVAILABLE,960);
    assert(starts==4 && opened[1]==50 && opened[2]==154 && opened[3]==358 && claims==1 && submitted);
    exercise(&host,OPEN_FAIL,70);
    assert(starts==2 && opened[1]==50 && !claims);
    exercise(&host,CANCEL,60);
    assert(starts==1 && claims==1);
    puts("PASS bounded NOSVC retries, cleanup, interruption, route and factory priority, late recovery and open failure");
}
