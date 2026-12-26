#include "PlotRegion.h"
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace plotregion;
struct Buffer {
    uint8_t c[W][H];
    long hits;
    void invert(int x,int y) {
        assert(x>=0 && x<W && y>=0 && y<H);
        c[x][y]=uint8_t(255-c[x][y]);++hits;
    }
    void tone(int x,int y){
        assert(x>=0 && x<W && y>=0 && y<H);
        auto &q=c[x][y];
        if(q==255||q==187)q=q==255?187:255;
        ++hits;
    }
};
static uint32_t s=0x53ae312;
static uint32_t rng(){s^=s<<13;s^=s>>17;s^=s<<5;return s;}
static Buffer original,full,delta;
int main(){
    for(int i=0;i<W;++i)for(int j=0;j<H;++j)original.c[i][j]=uint8_t((rng()%16)*17);
    const unsigned keys[]={KEY_LEFT,KEY_RIGHT,KEY_UP,KEY_DOWN,KEY_F1,KEY_F2,KEY_F3,KEY_F4,
        KEY_1,KEY_2,KEY_3,KEY_4,KEY_ENTER,KEY_F5,KEY_ON,KEY_F6,KEY_BACKSPACE,KEY_VIEWS};
    unsigned n=0,m=0,actions=0;
    long before=0,after=0;
    for(int mask=1;mask<16;++mask)for(int mode=0;mode<=1;++mode) {
        Tool t{};
        t.available=uint8_t(mask);t.zero=mask==1?Above:mask==2?Below:45;
        t.now.mode=mode?Axis:Box;
        assert(!t.choose(-1) && !t.choose(4));
        assert(t.choose(int(t.next(3,1))));
        for(int j=0;j<4;++j)for(int i=0;i<W;++i)t.level[j][i]=int8_t(int(rng()%(H+3))-1);
        delta=original;
        for(int j=0;j<500;++j) {
            const unsigned key=keys[rng()%(sizeof(keys)/sizeof(keys[0]))];
            const bool rep=rng()%3==0;
            auto a=t.press(key,rep,(rng()&1)!=0);
            if(a==Back)assert(key==KEY_ON||key==KEY_F6||key==KEY_VIEWS);
            if(a==Integral || a==Zoom)assert((key==KEY_ENTER||key==KEY_F5)&&!rep);
            ++actions;
            const auto &w=t.now;
            assert(int(w.r)-w.l>=4 && int(w.b)-w.t>=4 && w.b<H);
            if(w.mode!=Box)assert(t.has(w.slot) && t.has(w.other)); // Box needs no explicit plot, and resets both selectors
            if(w.mode==Box)assert(w.slot<Slots && w.other<Slots);
            if(w.mode==Gap)assert(w.slot!=w.other);
            for(int i=0;i<W;++i) {
                const auto q=t.at(w,i);
                if(i<w.l||i>w.r)assert(q.kind==Blank);
                if(q.kind==Hatch){
                    assert(i>w.l&&i<w.r&&w.mode!=Box);
                    assert(q.a>=Above && q.b<=Below && q.a<q.b);
                    assert(t.level[w.slot][i]!=Missing && (w.mode!=Gap || t.level[w.other][i]!=Missing));
                    ++m;
                }
            }
            if(j%13>2)continue;  // include multiple key presses between repaint events
            delta.hits=0;t.refresh(delta,false);
            full=original;
            t.refresh(full,true);
            assert(!memcmp(delta.c,full.c,sizeof(full.c)));
            before+=full.hits;after+=delta.hits;
            t.refresh(delta,false);
            assert(!memcmp(delta.c,full.c,sizeof(full.c)));
            ++n;
        }
    }
    assert(m>0 && n>3000);
    printf("Region: %u key events, %u identical overlays, %u finite bands, writes %ld -> %ld, object %zu B\n",
           actions,n,m,before,after,sizeof(Tool));
}
