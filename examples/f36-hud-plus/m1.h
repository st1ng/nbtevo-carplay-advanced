/* F36 M-style HUD. Use HUD Plus's glyphs at a single scale directly on
 * the target. No intermediate F15 artwork, scaling or second HUD writer. */
#pragma once
#include "sltypes.h"
#include "mhud_data.h"
enum { M1_W=192, M1_H=96, M1_X=-34, M1_Y=-12 };
enum { LAYOUT_FULL, LAYOUT_COMPACT, LAYOUT_DIGITAL };
#define BLACK 0xff000000u
#define WHITE 0xfff4f4f4u
#define RED   0xffff3734u
#define AMBER 0xffffb323u
/* Use two amber entries from the 6WB HUD night palette. The bitmap path
 * quantizes #FC4400 to #FF4400. This is a target, not a glass measurement.
 * Preserve diagnostic category names and distinct high-RPM lamp colours. */
#define HUD_AMBER(tag) {0xfffc4400u,0xffc43800u,0xfffc4400u,tag}
enum theme_id { BASE, SPORT, SPORT_PLUS, ECO };
struct hud_theme { u32 ink, edge, tick; const char *tag; };
static const struct hud_theme themes[2][4] = {
    {
        {0xfff0f0f0u,0xffb0c0d0u,0xfff0f0f0u,"rev: H2 day base"},
        HUD_AMBER("rev: H2 day sport"),
        HUD_AMBER("rev: H2 day sport+"),
        {0xff50c0f0u,0xff30a0e0u,0xffe0f0f0u,"rev: H2 day eco"}
    },{
        HUD_AMBER("rev: H2 night base"),
        HUD_AMBER("rev: H2 night sport"),
        HUD_AMBER("rev: H2 night sport+"),
        {0xff1090d0u,0xff1070a0u,0xff60b0e0u,"rev: H2 night eco"}
    }
};
#undef HUD_AMBER
static const struct hud_theme *theme_for(const char *mode,int night) {
    int id=BASE;
    if (mode && mode[0]=='S' && mode[1]=='P' && mode[2]=='O' && mode[3]=='R' && mode[4]=='T')
        id=mode[5]=='+' ? SPORT_PLUS : SPORT;
    else if (mode && mode[0]=='E') id=ECO;
    return &themes[night==1][id];
}
#define COUNT_OF(a) ((int)(sizeof(a)/sizeof((a)[0])))
static const struct mhglyph *glyph(const struct mhglyph *table, int count, char c) {
    for (int i=0;i<count;++i) if (table[i].c==c) return &table[i];
    return 0;
}
#define GLYPH(set,c) glyph(set,COUNT_OF(set),c)
static void put(u32 *p, int x, int y, u32 color) {
    if ((unsigned)x<M1_W && (unsigned)y<M1_H) p[y*M1_W+x]=color;
}
static void letter(u32 *p, const struct mhglyph *g, int x, int y, int w, int h, u32 color) {
    if (!g || w<1 || h<1) return;
    unsigned du=sl_udiv((u32)g->w<<12,(u32)w), dv=sl_udiv((u32)g->h<<12,(u32)h);
    for (int j=0;j<h;++j) {
        unsigned row=((dv/2+j*dv)>>12)*g->w;
        for (int i=0;i<w;++i)
            if (g->a[row+((du/2+i*du)>>12)]>=90) put(p,x+i,y+j,color);
    }
}
/* Visual milestones on an 8k scale. These are not engine limits or a
 * computed optimal shift point. No flashing and no drivetrain commands. */
static int m1_stage(int rpm) {
    return (rpm>=4000)+(rpm>=5000)+(rpm>=6000)+(rpm>=6800);
}
static void lamps(u32 *p, int stage) {
    for (int k=0;k<3 && k<stage;++k) {
        for (int y=0;y<7;++y) for (int x=0;x<12;++x) {
            int col=43+k*15+x+(6-y)/2;
            put(p,col,y+4,AMBER);
            put(p,200-col,y+4,AMBER);
        }
    }
    if (stage==4) for (int y=4;y<11;++y)
        for (int x=90;x<=110;++x) put(p,x,y,RED);
}
static int band_tip(int rpm) {
    return rpm<=2000 ? 10+rpm*30/2000 : 40+(rpm-2000)*116/6000;
}
static void band(u32 *p,int rpm,const struct hud_theme *theme) {
    const int start=10, elbow=40, end=156;
    const u32 edge=theme->edge, label=theme->tick;
    int fill=band_tip(rpm);
    for (int x=start;x<=end;++x) {
        int slope=x<elbow ? elbow-x : 0;
        int top=16+slope, bottom=25+slope;
        int hot=x>=145, warn=x>=133;
        u32 lit=hot ? RED : warn ? AMBER : theme->ink;
        for (int y=top;y<=bottom;++y) {
            u32 color=x<=fill ? lit : BLACK;
            if (x>fill && (y==top || y==bottom || x==end))
                color=warn ? lit : edge;
            if (warn && y>=bottom-2) color=lit;
            if (x==fill || x+1==fill) color=WHITE;
            put(p,x,y,color);
        }
    }
    for (int k=0;k<5;++k) {
        int x=k==0 ? 14 : 40+(k-1)*38+(k==4 ? 2 : 0);
        if (k) for (int dx=-1;dx<=0;++dx)
            for (int y=14;y<=28;++y) put(p,x+dx,y,k==4 ? RED : label);
        letter(p,GLYPH(mh_lab,'0'+2*k),x-4+(k==1 ? 2 : 0),k ? 31 : 59,9,12,label);
    }
}
/* Open counters at projection size. Each bit is a 2 by 2 pixel block. */
static void mode_text(u32 *p,const char *mode,u32 color) {
    static const char letters[]="SPORT+CMFE";
    static const unsigned char rows[][7]={
        {15,16,16,14,1,1,30}, {30,17,17,30,16,16,16},
        {14,17,17,17,17,17,14}, {30,17,17,30,20,18,17},
        {31,4,4,4,4,4,4}, {0,4,4,31,4,4,0},
        {15,16,16,16,16,16,15}, {17,27,21,21,17,17,17},
        {31,16,16,30,16,16,16}, {31,16,16,30,16,16,31}
    };
    int x=69;
    for (;*mode;++mode) {
        if (*mode==' ') {x+=6;continue;}
        int i=0;
        while (letters[i] && letters[i]!=*mode) ++i;
        if (!letters[i]) continue;
        for (int dy=0;dy<14;++dy)
            for (int dx=0;dx<10;++dx)
                if (rows[i][dy/2] & (16>>(dx/2))) put(p,x+dx,62+dy,color);
        x+=12;
    }
}
static int digital_rpm(int rpm) {
    return (rpm+50)/100*100;
}
static int forward_gear(char gear) {
    return gear=='D' || (gear>='1' && gear<='9');
}
/* A horizontal band up to the first milestone and four discrete lights.
 * Only the readout and band are rounded. Lights use the original sample. */
static void digital(u32 *p,int rpm,char gear,const struct hud_theme *theme) {
    const int shown=digital_rpm(rpm);
    const int fill=shown>=4000 ? 62 : shown*62/4000;
    const int stage=forward_gear(gear) ? m1_stage(rpm) : 0;
    int width=gear=='1' ? 23 : 39;
    if (gear && gear!='-')
        letter(p,GLYPH(mh_big,gear),28-width/2,9,width,61,theme->ink);
    for (int y=11;y<30;y++) {
        for (int x=0;x<62;x++) {
            if (x<fill) put(p,55+x,y,theme->ink);
            else if (y>=28) put(p,55+x,y,theme->edge);
        }
        for (int k=0;k<4;k++) {
            if (k>=stage && y<28) continue;
            u32 color=k>=stage ? theme->edge : k<2 ? AMBER : RED;
            for (int x=0;x<8;x++) put(p,120+11*k+x,y,color);
        }
    }
    unsigned value=(unsigned)shown;
    for (int x=144;x>=84;x-=20) {
        unsigned tens=sl_udiv(value,10);
        char digit=(char)('0'+value-tens*10);
        int w=digit=='1' ? 10 : 17;
        letter(p,GLYPH(mh_big,digit),x+(17-w)/2,43,w,27,theme->ink);
        if (!tens) break;
        value=tens;
    }
}
static void m1_draw(u32 *p,int rpm,char gear,const char *mode,int layout,int night) {
    /* Same footprint on both hidden surfaces, even on a change of mode.
     * Explicit black overwrites prior ink. Keep the speed corner clear.
     * Do not issue a separate clear, hide, or any OEM drawing command. */
    for (int y=0;y<M1_H;++y) for (int x=0;x<M1_W;++x)
        p[y*M1_W+x]=(y>=78 && x<16) ? 0 : BLACK;
    const struct hud_theme *theme=theme_for(mode,night);
    if (layout!=LAYOUT_COMPACT) {
        if (rpm<0) rpm=0;
        if (rpm>8000) rpm=8000;
        if (layout==LAYOUT_DIGITAL) {
            digital(p,rpm,gear,theme);
            return;
        }
        band(p,rpm,theme);
        if (forward_gear(gear)) lamps(p,m1_stage(rpm));
    }
    if (gear!='-' && gear) {
        int w=gear=='1' ? 15 : 24;
        letter(p,GLYPH(mh_big,gear),49-w/2,46,w,32,theme->ink);
    }
    if (mode && *mode) {
        mode_text(p,mode,theme->ink);
    }
}
