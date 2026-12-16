// 4bpp primitive oracle. Compare every byte (including clipped nibbles,
// padding and both guards), the exact dirty rectangle and transfer count.
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <climits>
#include <initializer_list>

#define LCD_PIX_W 256
static inline void vPortFree(void *) { std::abort(); }
#include "UICore.h"

namespace {
alignas(8) unsigned char actual[32+128*127+32], expected[sizeof(actual)];
unsigned char *start;
unsigned calls, wire[4], lastSize;
bool prepared;
uint32_t rng=0x713162adU;
unsigned pick(unsigned n) {
    rng ^= rng<<13; rng ^= rng>>17; rng ^= rng<<5;
    return rng % n;
}
void transfer(const uint8_t *buf,uint32_t x,uint32_t y,uint32_t r,uint32_t b) {
    ++calls;
    assert(buf==start && r<256 && b<127 && x<=r && y<=b && x%3==0);
    wire[0]=x; wire[1]=y; wire[2]=r; wire[3]=b;
    if (prepared) assert(!std::memcmp(buf,expected+(start-actual),lastSize));
}
void witness(bool wantOld) {
    start=actual+8;
    UI_Display d(256,127,transfer);
    std::memset(start,0x55,128*127);
    calls=0; d.setClip(5,0,4,126);
    d.draw_hline(0,251,4,0xff);
    unsigned nib=start[4*128+2];
    assert(calls==0 && nib==(wantOld?0x5fU:0x55U));
    std::printf("Empty horizontal clip: expected 55, observed %02x, transfers %u\n",nib,calls);
}
void caseOne(UI_Display &d,int kind,int x,int y,int w,int h,int border,int fill,
             int cx,int cy,int cr,int cb,bool batch,bool reverse) {
    using std::min; using std::max;
    const int stride=(d.width()+1)/2;
    lastSize=stride*d.height();
    std::memset(actual,pick(256),sizeof(actual));
    for (int j=0;j<12;++j) start[pick(lastSize)]=pick(256);
    std::memcpy(expected,actual,sizeof(actual));
    uint8_t *ref=expected+(start-actual);
    if (kind==3) h=1;
    if (kind==4) w=1;
    if (kind==2 || kind==3 || kind==4) {border=-1;fill=(fill==-1?13:fill);}
    const int64_t endX=int64_t(x)+w-1, endY=int64_t(y)+h-1;
    d.setClip(cx,cy,cr,cb);
    const int left=max(max(x,cx),0),top=max(max(y,cy),0);
    const int right=int(min<int64_t>(endX,min(cr,d.width()-1)));
    const int bottom=int(min<int64_t>(endY,min(cb,d.height()-1)));
    const bool round=kind==1 && w>=3 && h>=3;
    const bool active=left<=right && top<=bottom && w>0 && h>0;
    if(active)for (int j=top;j<=bottom;++j)for(int i=left;i<=right;++i){
        const bool a=i==x || i==endX, b=j==y || j==endY;
        if (round && a && b) continue;
        const int c=border!=-1 && (a || b) ? border : fill;
        if (c==-1) continue;
        uint8_t &pixel=ref[j*stride+(i>>1)];
        pixel=(i&1) ? (pixel&240)|(c>>4) : (pixel&15)|(c&240);
    }
    calls=0;
    if(batch){d.beginFrame();d.beginFrame();}
    switch(kind) {
        case 0:d.draw_rect(x,y,w,h,border,fill);break;
        case 1:d.draw_round_rect(x,y,w,h,border,fill);break;
        case 2:d.fillBand(x,y,w,h,fill);break;
        case 3:d.draw_hline(reverse?int(endX):x,reverse?x:int(endX),y,fill);break;
        case 4:d.draw_vline(x,reverse?int(endY):y,reverse?y:int(endY),fill);break;
        case 5:d.draw_box(reverse?uint32_t(endX):uint32_t(x),reverse?uint32_t(endY):uint32_t(y),
                          reverse?uint32_t(x):uint32_t(endX),reverse?uint32_t(y):uint32_t(endY),
                          border,fill);break;
        default:std::abort();
    }
    if(batch){assert(!calls); d.endFrame();assert(!calls);d.endFrame();}
    const bool dirty=!active || (wire[0]==unsigned(left/3*3) && wire[1]==unsigned(top) &&
                                 wire[2]==unsigned(right) && wire[3]==unsigned(bottom));
    if(calls!=unsigned(active) || !dirty || std::memcmp(actual,expected,sizeof(actual))) {
        std::fprintf(stderr,"shape=%d x=%d y=%d w=%d h=%d border=%d fill=%d clip=%d %d %d %d calls=%u\n",
            kind,x,y,w,h,border,fill,cx,cy,cr,cb,calls);
        std::abort();
    }
}
}
extern "C" uint8_t *SystemGetSharedUiBuffer() { return start; }

int main(int argc,char **argv) {
    const bool old=argc>1 && !std::strcmp(argv[1],"--previous");
    witness(old);
    if(old)return 0;
    unsigned cases=0;
    prepared=true;
    for (int width:{256,251,248,9,8,1})
    for (int offset=0;offset<4;++offset) {
        start=actual+8+offset;
        UI_Display d(width,127,transfer);
        for(int i=0;i<1200;++i) {
            int kind=i%6;
            int x=int(pick(width+48))-24,y=int(pick(162))-24;
            int w=1+pick(width+19),h=1+pick(136);
            int l=0,t=0,r=width-1,b=126;
            if(i%5!=0) {
                l=int(pick(26))-3;t=int(pick(18))-5;
                r=width-1-int(pick(26))+3;b=126-int(pick(20))+7;
            }
            if(i%7==0)r=l-1;
            if(i%11==0)b=t-1;
            if(i%13==0)w=1+i%3;
            if(i%17==0)h=1+i%3;
            if(i%19==0){x=y=0;w=width;h=127;}
            if(i%23==0 && kind<=2){ w=i%3-1;h=2; }
            if(i%29==0 && kind<=2){x=1;y=3;w=INT_MAX;h=INT_MAX;}
            if(i%31==0 && kind<=2){x=INT_MIN;y=INT_MIN;w=INT_MAX;h=INT_MAX;}
            if(i%37==0 && kind<=2){x=INT_MAX;y=INT_MAX;w=2;h=3;}
            const int border=pick(5)?int(pick(256)):-1;
            const int fill=pick(5)?(pick(2)?int(pick(256)):border):-1;
            caseOne(d,kind,x,y,w,h,border,fill,l,t,r,b,pick(2),pick(2));++cases;
        }
        for (int w:{1,2,3,7,8,15,16,17,23,24,25,31,32,33,63,64,65,121,126,127,128,255,256})
        for (int x=-2;x<9;++x)for (int shape:{0,1,2}) {
            caseOne(d,shape,x,81,w,19,33,151,0,0,width-1,126,false,false);
            ++cases;
        }
    }
    std::printf("PASS %u packed rectangles/lines; independent oracle, guards, clips and LCD callbacks\n",cases);
}
