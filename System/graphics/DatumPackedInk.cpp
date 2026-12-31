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

bool UI_Display::panLabel8(int x,int y,const char *before,const char *after,int shift) {
    if (!disp_buf || !before || !after || (shift!=1 && shift!=-1) ||
        (x&1) || x<clip_x0 || x>clip_x1 || y<clip_y0 || y>clip_y1-7) return false;
    const int n=strlen(before);
    char shifted[43]; // 256 / 6 visible cells plus NUL
    if(n<4 || n>=int(sizeof(shifted)) || n>(clip_x1-x+1)/6 ||
       strlen(after)!=size_t(n))return false;
    // Keep the original dirty bounds: this path only wins when the
    // ordinary glyph delta would already submit the entire label.
    if(before[0]==after[0] || before[n-1]==after[n-1])return false;
    const int first=shift>0?0:1,last=shift>0?n-1:n;
    int shared=0,changed=0;
    for(int i=0;i<n;++i){
        shifted[i]=i>=first&&i<last?before[i+shift]:1;
        if(shifted[i]==after[i])++shared;
        if(before[i]!=after[i])++changed;
    }
    // Repeated text is cheaper on the ordinary character-delta path.
    // The unaligned rightward memmove is more costly on ARM926.
    if(shared<n-4 || changed<(shift>0?24:34))return false;
    shifted[n]=0;
    beginFrame();
    uint8_t *row=disp_buf+y*disp_stride+x/2;
    for(int i=0;i<8;++i){
        memmove(row+3*first,row+3*(first+shift),3*(last-first));
        if(i!=7)row+=disp_stride;
    }
    // The copied span and gap glyphs are one opaque label. The normal
    // painter repairs the old caret's moved cell and any edited digits.
    updateLabel8(x,y,shifted,after);
    clippedDamage(x,y,x+6*n-1,y+7);
    endFrame();
    return true;
}
