#include "FreeRTOS.h"
#include "SystemUI.h"
#include "UICore.h"

// Exactly the original packed 4bpp Bresenham body. Retain ARM/O2 target;
// all clipping, monotone endpoint checks, nibble masks and batching semantics
// are unchanged. Out-of-line prevents duplicate per-TU raster code.
#ifdef __arm__
__attribute__((target("arm"),optimize("O2")))
#endif
void UI_Display::RasterBatch::edge(int x0,int y0,int x1,int y1,uint8_t c) {
            if (!d.disp_buf) return;
            if (x0<d.clip_x0 || x0>d.clip_x1 || x1<d.clip_x0 || x1>d.clip_x1 ||
                y0<d.clip_y0 || y0>d.clip_y1 || y1<d.clip_y0 || y1>d.clip_y1) {
                d.line_raw(x0,y0,x1,y1,c);
                return;
            }
            const int dx=x0<x1 ? x1-x0 : x0-x1, dy=y0<y1 ? y1-y0 : y0-y1;
            const int sy=y0<y1 ? d.disp_stride : -d.disp_stride;
            const uint8_t pair=pack_pair(c);
            const uint8_t lo=pair&0x0fu, hi=pair&0xf0u;
            uint8_t *p=d.disp_buf+y0*d.disp_stride+(x0>>1);
            int odd=x0&1;
            if (dx>=dy) {
                int err=dx>>1;
                if (x0<=x1) {
                    for (int left=dx; ; --left) {
                        *p=odd ? uint8_t((*p&0xf0u)|lo) : uint8_t((*p&0x0fu)|hi);
                        if (!left) break;
                        p+=odd; odd^=1;
                        err-=dy;
                        if (err<0) { err+=dx; p+=sy; }
                    }
                } else {
                    for (int left=dx; ; --left) {
                        *p=odd ? uint8_t((*p&0xf0u)|lo) : uint8_t((*p&0x0fu)|hi);
                        if (!left) break;
                        odd^=1; p-=odd;
                        err-=dy;
                        if (err<0) { err+=dx; p+=sy; }
                    }
                }
            } else {
                int err=dy>>1;
                if (x0<=x1) {
                    for (int left=dy; ; --left) {
                        *p=odd ? uint8_t((*p&0xf0u)|lo) : uint8_t((*p&0x0fu)|hi);
                        if (!left) break;
                        p+=sy;
                        err-=dx;
                        if (err<0) { err+=dy; p+=odd; odd^=1; }
                    }
                } else {
                    for (int left=dy; ; --left) {
                        *p=odd ? uint8_t((*p&0xf0u)|lo) : uint8_t((*p&0x0fu)|hi);
                        if (!left) break;
                        p+=sy;
                        err-=dx;
                        if (err<0) { err+=dy; odd^=1; p-=odd; }
                    }
                }
            }
        }


#ifdef __arm__
__attribute__((target("arm"),optimize("O2","no-tree-loop-distribute-patterns")))
#endif
void UI_Display::RasterBatch::FullRows::paint(int first,int n,uint8_t c,const uint16_t *spans) {
    uint8_t *row=base+first*128;
    const unsigned pair=pack_pair(c);
    for(int i=0;i<n;++i,row+=128){
        const unsigned run=spans[i],lo=run&255,hi=run>>8;
        uint8_t *a=row+(lo>>1),*z=row+(hi>>1);
        if(a==z){
            const unsigned keep=(lo&1?0xf0:0)|(hi&1?0:0x0f);
            *a=uint8_t((*a&keep)|(pair&~keep));continue;
        }
        *a=lo&1?uint8_t((*a&0xf0)|(pair&0x0f)):pair;
        while(++a<z)*a=pair;
        *z=hi&1?pair:uint8_t((*z&0x0f)|(pair&0xf0));
    }
}

#ifdef __arm__
__attribute__((target("arm"),optimize("O2")))
#endif
void UI_Display::RasterBatch::FullRows::wireEdge(int x0,int y0,int x1,int y1) {
    // Same inbounds Bresenham major-axis recurrence as edge(), using the
    // already-proved 256-wide paper and the surface's fixed wire ink.
    const int dx=abs(x1-x0),dy=abs(y1-y0);
    const int sx=x1>=x0?1:-1,sy=y1>=y0?256:-256;
    const int major=dx>=dy?dx:dy,minor=dx>=dy?dy:dx;
    const int ms=dx>=dy?sx:sy,ns=dx>=dy?sy:sx;
    int at=y0*256+x0,err=major>>1;
    uint8_t *const buf=base;
    constexpr unsigned nib=UI_COL_INK>>4;
    // Count inclusive pixels; the last harmless integer-only advance
    // removes a separate loop-exit test without accessing another pixel.
    int left=major+1;
    do {
        uint8_t &b=buf[at>>1];
        b=at&1?uint8_t((b&0xf0)|nib):uint8_t((b&0x0f)|(nib<<4));
        at+=ms;err-=minor;
        if(err<0){err+=major;at+=ns;}
    } while(--left);
}

// No display state needed for measuring; keep one implementation without
// passing a redundant this pointer at every title/caption call.
int UI_Display::measure_text_px(const char *s,uint8_t fontSize) {
#ifdef EXISTOS_UI_ZH
        if (UIFontIsLabel(s)) return UIFontMeasure(UIFontLabelStart(s), fontSize);
#endif
        const int adv = (fontSize == 16U) ? 8 : 6;
        return (s == NULL) ? 0 : (int)strlen(s) * adv;
    }
