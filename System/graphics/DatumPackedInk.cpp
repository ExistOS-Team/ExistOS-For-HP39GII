#include "FreeRTOS.h"
#include "SystemUI.h"
#include "UICore.h"

#ifdef __arm__
__attribute__((target("arm"),optimize("O2")))
#endif
void UI_Display::stamp4(int x,int y,int w,int h,const uint8_t *rows,const uint8_t *palette) {
    if(!disp_buf || !rows || w<=0 || h<=0 || (w&1) ||
       x<clip_x0 || y<clip_y0 || x>clip_x1-w+1 || y>clip_y1-h+1)return;
    const int bytes=w/2;
    auto *d=disp_buf+y*disp_stride+x/2;
    if (!(x&1) && !palette && !(reinterpret_cast<uintptr_t>(d)&3U) &&
        !(reinterpret_cast<uintptr_t>(rows)&3U) && !(disp_stride&3) && (bytes==8||bytes==12)) {
        for (int r=0;r<h;++r) {
            auto *to=reinterpret_cast<PixelWord *>(d);
            const auto *from=reinterpret_cast<const PixelWord *>(rows);
            to[0]=from[0];to[1]=from[1];
            if(bytes==12)to[2]=from[2];
            if(r+1<h){d+=disp_stride;rows+=bytes;}
        }
    } else if(!(x&1)) {
        for(int r=0;r<h;++r) {
            if(!palette)memcpy(d,rows,bytes);
            else for(int i=0;i<bytes;++i)d[i]=palette[rows[i]];
            if(r+1<h){d+=disp_stride;rows+=bytes;}
        }
    } else {
        for(int r=0;r<h;++r) {
            unsigned lead=*d&0xf0;
            for(int i=0;i<bytes;++i) {
                const unsigned v=palette?palette[rows[i]]:rows[i];
                d[i]=uint8_t(lead|(v>>4));
                lead=v<<4;
            }
            d[bytes]=uint8_t(lead|(d[bytes]&15));
            if(r+1<h){d+=disp_stride;rows+=bytes;}
        }
    }
    clippedDamage(x,y,x+w-1,y+h-1);
}
