#pragma once
#include <stdint.h>
#include "keyboard_gii39.h"
#include "../calc/CalcPlotPaper.h"

// Plot coordinates are local to the same full-height physical paper. This is an overlay,
// not a new expression engine. The original samples and the active window
// remain untouched until the user accepts a box or opens the integral form.
namespace plotregion {
enum { W=plot_paper::right-plot_paper::left+1,H=plot_paper::bottom-plot_paper::top+1,Slots=4,Missing=H+1,Above=-1,Below=H };
static_assert(Missing<128,"Signed sample row and sentinel fit int8_t");
enum Mode : uint8_t { Box, Axis, Over, Under, Gap };
enum Result { Changed, Back, Zoom, Integral, Idle };
enum Notice : uint8_t { NoNotice, NeedSample, BoxTooSmall, UseCalcIntegral, WidenInterval };
enum Stroke : uint8_t { Blank, Hatch, Rail, Strong, Ends, North, South, Wall, Tip };

struct Band {
    int8_t a,b;
    Stroke kind;
    bool operator==(Band other)const{return a==other.a && b==other.b && kind==other.kind;}
    template<class Ink> void flip(Ink &ink,int x)const {
        if(kind==Blank)return;
        if(kind==Hatch) {
            // Preserve graph strokes and axes. Only swap white with the
            // unassigned light gray, never replace a stored sample.
            for(int y=a+1+((x+H*4-a-1)&3);y<b;y+=4)ink.tone(x,y);
        } else if(kind==Rail || kind==Strong) {
            for(int y=0;y<H;++y)
                if(kind==Strong || (y&3)!=3)ink.invert(x,y);
        } else if(kind==Wall || kind==Tip) {
            for(int y=a;y<=b;++y) if(kind==Tip || y==b || ((y-a)&3)!=3)ink.invert(x,y);
        } else {
            ink.invert(x,a);ink.invert(x,b);
            if(kind==North) for(int y=1;y<=2;++y)ink.invert(x,a+y);
            if(kind==South) for(int y=1;y<=2;++y)ink.invert(x,b-y);
        }
    }
};

struct Window {
    uint8_t l=64,r=191,t=(H-1)/4,b=(H-1)-(H-1)/4;
    uint8_t slot=0,other=0;
    Mode mode=Box;
    bool second=false,move=false,fine=false;
    bool whole() const {return !l && r==W-1;}
    bool left()const{return move || !second;}
    bool right()const{return move || second;}
    void span(uint8_t &lo,uint8_t &hi,int high,int amount) {
        const int lowLimit=left()?-int(lo):int(lo)+4-hi;
        const int highLimit=right()?high-int(hi):int(hi)-4-lo;
        if(amount<lowLimit)amount=lowLimit;
        if(amount>highLimit)amount=highLimit;
        if(left())lo=uint8_t(lo+amount);
        if(right())hi=uint8_t(hi+amount);
    }
};

struct Tool {
    Window now,previous;
    uint8_t available=0;
    int8_t zero=Missing;
    bool painted=false;
    Notice message=NoNotice;
    int8_t level[Slots][W];
    bool has(int i)const{return unsigned(i)<Slots && (available&(1U<<i));}
    unsigned next(unsigned from,int direction)const {
        for(unsigned j=0;j<Slots;++j){
            from=(from+Slots+direction)%Slots;
            if(has(int(from)))return from;
        }
        return 0;
    }
    bool choose(int i) {
        if(!has(i))return false;
        now.slot=uint8_t(i);
        now.other=uint8_t(next(now.slot,1));
        return true;
    }
    Band at(const Window &w,int x)const {
        if(x<w.l || x>w.r)return {0,0,Blank};
        const bool edge=x==w.l || x==w.r;
        const bool active=(x==w.l && w.left()) || (x==w.r && w.right());
        if(w.mode==Box) {
            const Stroke kind=edge?(active?Tip:Wall):
                x-w.l<=2 && w.left()?North:w.r-x<=2 && w.right()?South:Ends;
            return {int8_t(w.t),int8_t(w.b),kind};
        }
        if(edge)return {0,0,active?Strong:Rail};
        const int8_t u=level[w.slot][x];
        const int8_t v=w.mode==Axis?zero:w.mode==Over?int8_t(Above):
                       w.mode==Under?int8_t(Below):level[w.other][x];
        if(u==Missing || v==Missing || u==v)return {0,0,Blank};
        return u<v?Band{u,v,Hatch}:Band{v,u,Hatch};
    }
    template<class Ink> void refresh(Ink &ink,bool full) {
        for(int x=0;x<W;++x) {
            const Band n=at(now,x);
            if(painted && !full){
                const Band o=at(previous,x);
                if(o==n)continue;
                o.flip(ink,x);
            }
            n.flip(ink,x);
        }
        previous=now;painted=true;
    }
    Result press(unsigned key,bool repeat,bool shift) {
        Window &w=now;
        const bool box=w.mode==Box;
        const int dx=key==KEY_LEFT?-1:key==KEY_RIGHT?1:0;
        const int dy=key==KEY_UP?-1:key==KEY_DOWN?1:0;
        if(repeat && !dx && !dy)return Idle;
        message=NoNotice;
        if(key==KEY_F6 || key==KEY_ON)return Back;
        if(key==KEY_F5 || key==KEY_ENTER) {
            if(box)return Zoom;
            if(w.mode==Axis)return Integral;
            w.mode=Axis;
        } else if(key==KEY_F1){w.second=!w.second;w.move=false;}
        else if(key==KEY_F2)w.move=!w.move;
        else if(key==KEY_F3) {
            if(box)w.fine=!w.fine;
            else if(w.mode==Axis)w.mode=Over;
            else if(w.mode==Over)w.mode=Under;
            else if(w.mode==Under && w.slot!=w.other)w.mode=Gap;
            else w.mode=Axis;
        } else if(key==KEY_F4 || key==KEY_BACKSPACE) {
            if(box)w=Window{};
            else if(w.whole()){w.l=64;w.r=191;}
            else {w.l=0;w.r=W-1;}
        } else if(dx)w.span(w.l,w.r,W-1,dx*(w.fine||shift?1:4));
        else if(dy) {
            if(box)w.span(w.t,w.b,H-1,dy*(w.fine||shift?1:4));
            else choose(int(next(w.slot,dy)));
        } else if(!box && (key==KEY_1 || key==KEY_2 || key==KEY_3 || key==KEY_4)) {
            if(!choose(key==KEY_1?0:key==KEY_2?1:key==KEY_3?2:3))message=NeedSample;
        } else return Idle;
        return Changed;
    }
};
}
