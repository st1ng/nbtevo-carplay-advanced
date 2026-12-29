#include <assert.h>
#include <string.h>
#include <stdio.h>
#include "m1.h"
#include "render.h"
#include "profile_internal.h"
#define N (M1_W*M1_H)
static u32 pix[N],last[2][N],scratch[N],fresh[N];
static unsigned char encoded[135540];
static int calls, largest;
static const char *const modes[]={"","SPORT","SPORT+","COMFORT","COMFORT+","ECO PRO","ECO PRO+"};
static unsigned q(unsigned byte) {
    byte=(byte+8)/16; return byte>15 ? 255 : byte*17;
}
static u32 displayed(u32 v) {
    return (q((v>>16)&255)<<16) | (q((v>>8)&255)<<8) | q(v&255);
}
static void check_themes(void) {
    /* Test the visible colours, not just a name or a pre-encoding ARGB value. */
    const int day[]={3,1,2,5,3,1,2,5};
    const u32 gear_color[]={0xffffff,0xff4400,0xff4400,0x55ccff,0xff4400,0xff4400,0xff4400,0x1199dd};
    for (int compact=0;compact<=1;compact++) for (int i=0;i<8;i++) {
        m1_draw(pix,3200,'4',modes[day[i]],compact,i>=4);
        int gear_pixels=0,mode_pixels=0;
        for (int y=46;y<78;y++) for (int x=37;x<164;x++) {
            u32 rgb=displayed(pix[y*M1_W+x]);
            if (!rgb) continue;
            assert(rgb==gear_color[i]);
            if (x<61) ++gear_pixels; else ++mode_pixels;
        }
        assert(gear_pixels>100 && mode_pixels>100);
        if (!compact) assert(displayed(pix[18*M1_W+52])==gear_color[i]);
        m1_draw(fresh,6900,'4',modes[day[i]],0,i>=4);
        assert(fresh[6*M1_W+100]==RED && fresh[6*M1_W+50]==AMBER);
        assert(fresh[25*M1_W+153]==RED && fresh[25*M1_W+137]==AMBER);
        for (int j=i+1;j<8;j++) {
            m1_draw(fresh,3200,'4',modes[day[j]],compact,j>=4);
            int changed=0,bars=0;
            for (int y=0;y<78;y++) for (int x=0;x<160;x++) {
                int k=y*M1_W+x;
                if (displayed(pix[k])==displayed(fresh[k])) continue;
                if (x>=37 && x<61 && y>=46) ++changed;
                if (x>=42 && x<59 && y>=16 && y<26) ++bars;
            }
            if (gear_color[i]==gear_color[j]) {
                assert(!changed && !bars);
            } else {
                assert(changed>100);
                assert(compact ? bars==0 : bars>120);
            }
        }
    }
    for (int layout=0;layout<3;layout++) {
        m1_draw(pix,3200,'4',"COMFORT",layout,1);
        for (int night=0;night<2;night++) for (int m=1;m<=2;m++) {
            m1_draw(fresh,3200,'4',modes[m],layout,night);
            for (int y=0;y<M1_H;y++) for (int x=0;x<M1_W;x++) {
                if (layout!=LAYOUT_DIGITAL && x>=69 && y>=62 && y<76) continue;
                assert(fresh[y*M1_W+x]==pix[y*M1_W+x]);
            }
        }
    }
    puts("PASS 6WB deep amber for night and SPORT/SPORT+, preserved day and ECO, separate shift lamps");
}
static void check_digital(void) {
    assert(digital_rpm(300)==300 && digital_rpm(749)==700 && digital_rpm(750)==800);
    assert(digital_rpm(949)==900 && digital_rpm(950)==1000 && digital_rpm(999)==1000);
    assert(digital_rpm(1000)==1000 && digital_rpm(7999)==8000 && digital_rpm(8000)==8000);
    for (int night=0;night<2;++night) for (int m=0;m<COUNT_OF(modes);++m) {
        u32 ink=displayed(theme_for(modes[m],night)->ink);
        m1_draw(pix,749,'4',modes[m],2,night);
        int gear=0,digits=0;
        for (int y=0;y<78;++y) for (int x=0;x<163;++x) {
            u32 rgb=displayed(pix[y*M1_W+x]);
            if (rgb && x<50) { assert(rgb==ink); ++gear; }
            if (rgb && y>=40 && x>=50) { assert(x>=100 && rgb==ink); ++digits; }
        }
        assert(gear>300 && digits>150);
        m1_draw(fresh,700,'4',modes[m],2,night);
        assert(!memcmp(pix,fresh,sizeof pix));
        m1_draw(fresh,750,'4',modes[m],2,night);
        assert(memcmp(pix+40*M1_W,fresh+40*M1_W,38*M1_W*sizeof(u32)));
        m1_draw(pix,950,'-',modes[m],2,night);
        int thousands=0;
        for (int y=0;y<78;++y) for (int x=0;x<100;++x) {
            if (x<50) assert(pix[y*M1_W+x]==BLACK);
            if (x>=80 && y>=40 && pix[y*M1_W+x]!=BLACK) ++thousands;
        }
        assert(thousands>50);
    }
    puts("PASS digital rounding, no leading zero, gear suppression and day/night palettes");
}
static void check(void) {
    const struct chs_profile_bitmap *b=&chs_profile_bmw_6wb.display[CHS_DISPLAY_HUD].area[CHS_AREA_MAP].bmp;
    struct chs_picture p={M1_X,M1_Y,M1_W,M1_H,M1_W*4,pix,CHS_BMP_EXTENDED,0,0};
    assert(b->supported && b->c05_format==0x81 && b->rgb_bits==0x444 && !b->colours && !b->smooth);
    assert(M1_X>=b->extended.x && M1_Y>=b->extended.y && M1_X+M1_W<=b->extended.x+b->extended.w &&
           M1_Y+M1_H<=b->extended.y+b->extended.h);
    int bytes=chs_c05_rle32s(&p,b->colours,b->rgb_bits,b->smooth,encoded,sizeof encoded,(uint8_t*)scratch);
    assert(bytes>0 && bytes%8==0 && (unsigned)bytes<b->max_segment_high_bytes);
    if (bytes>largest) largest=bytes;
    assert(encoded[0]==0 && encoded[1]==M1_W && encoded[2]==0 && encoded[3]==M1_H);
    int pos=4;
    /* A deliberately adverse compositor. A transparent source pixel does
     * not erase the preceding content on that alternating hidden plane. */
    u32 *surface=last[calls++%2];
    for (int y=0;y<M1_H;++y) for (int x=0;x<M1_W;) {
        assert(pos<bytes);
        int ctl=encoded[pos++], run=ctl&127;
        assert(run>0 && x+run<=M1_W);
        for (int j=0;j<run;++j) {
            int i=y*M1_W+x++;
            u32 v=pix[i];
            assert(pos+4<=bytes && encoded[pos]==(v>>24) &&
                   encoded[pos+1]==q(v&255) && encoded[pos+2]==q((v>>8)&255) && encoded[pos+3]==q((v>>16)&255));
            if (encoded[pos]) surface[i]=v;
            if (!(ctl&128) || j==run-1) pos+=4;
            assert(surface[i]==v);
            if (y>=78 || x>163) assert(!(v&0xffffff));
            if (y>=78 && x<=16) assert(!v);
        }
    }
    assert(bytes>=pos && bytes-pos<8);
}
static void sample(const char *file,int rpm,char g,int mode,int mini,int night) {
    m1_draw(pix,rpm,g,modes[mode],mini,night);
    check();
    FILE *f=fopen(file,"wb");
    assert(f && fwrite(pix,sizeof pix,1,f)==1);
    fclose(f);
}
int main(void) {
    check_themes();
    check_digital();
    assert(m1_stage(3999)==0 && m1_stage(4000)==1 && m1_stage(4999)==1 && m1_stage(5000)==2 &&
           m1_stage(5999)==2 && m1_stage(6000)==3 && m1_stage(6799)==3 && m1_stage(6800)==4);
    sample("out/mini.raw",0,'P',3,1,0);
    sample("out/mini.raw",0,'P',3,1,0);
    sample("out/idle.raw",780,'N',0,0,0);
    for (int y=45;y<M1_H;++y) for (int x=64;x<M1_W;++x) assert(!(pix[y*M1_W+x]&0xffffff));
    sample("out/full.raw",5250,'4',1,0,0);
    sample("out/night.raw",6250,'3',2,0,1);
    sample("out/park.raw",830,'P',3,0,0);
    sample("out/eco.raw",1600,'D',5,0,0);
    sample("out/shift.raw",6900,'4',1,0,0);
    for (int m=0;m<COUNT_OF(modes);++m) for (int dark=0;dark<2;++dark)
        for (int layout=0;layout<3;++layout) {
            char path[64];
            snprintf(path,sizeof path,"out/palette-%d-%d-%d.raw",m,dark,layout);
            sample(path,3200,'4',m,layout,dark);
        }
    for (int dark=0;dark<2;++dark) {
        char path[64];
        snprintf(path,sizeof path,"out/parking-%d.raw",dark);
        sample(path,800,'P',3,2,dark);
        snprintf(path,sizeof path,"out/shift-%d.raw",dark);
        sample(path,6600,'2',1,2,dark);
    }
    for (const char *g="PNRD123456789-";*g;++g) for (int night=0;night<2;night++) {
        for (int m=0;m<COUNT_OF(modes);m++) {
            m1_draw(fresh,0,*g,modes[m],1,night);
            memcpy(pix,fresh,sizeof pix);check();
            for (int rpm=300;rpm<=8000;rpm+=700) {
                m1_draw(pix,rpm,*g,modes[m],0,night);
                check();
                for (int y=44;y<96;++y) for(int x=32;x<M1_W;++x)
                    assert(pix[y*M1_W+x]==fresh[y*M1_W+x]);
                if (*g=='P'||*g=='N'||*g=='R'||*g=='-')
                    for(int i=0;i<12*M1_W;++i) assert(pix[i]==BLACK);
                m1_draw(pix,rpm,*g,modes[m],2,night);
                check();
                int stage=(*g=='D'||(*g>='1' && *g<='9')) ? m1_stage(rpm):0;
                for (int k=0;k<4;++k)
                    assert(pix[18*M1_W+123+11*k]==(k>=stage ? BLACK : k<2 ? AMBER : RED));
            }
        }
    }
    for (int rpm=0;rpm<=8000;rpm+=50) {
        m1_draw(pix,rpm,'4',"SPORT",0,0);check();
    }
    printf("PASS %d 6WB C05 0x81 frames, alternating planes, maximum %d bytes, no extra glyphs\n",calls,largest);
    return 0;
}
