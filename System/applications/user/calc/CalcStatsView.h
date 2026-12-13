#pragma once

#include "CalcStats.h"
#include "CalcDecimal.h"
#include "UICore.h"
#include "keyboard_gii39.h"
#include <cstdio>
#include <initializer_list>
#include <cstring>

enum StatsPage : uint8_t { STAT_OFF, STAT_X, STAT_Y, STAT_FIT, STAT_GRAPH,
                           STAT_BOX_X, STAT_BOX_Y };

// Read-only, independent of the CAS worker and of the source of the values.
// A move restores exactly the 24 pixels beneath the previous 7x7 outline,
// even when points coincide or the regression line passes under the marker.
namespace stats_view {
struct Trace {
    uint8_t x, y, rim[24];
    bool valid;
};

// Shared key semantics and soft-key labels for the List and Python views.
// The caller owns F5 (another dataset / run again) and F6 (return).
inline StatsPage select(unsigned key,StatsPage p,bool paired) {
    if (key==KEY_F1)
        return paired && (p==STAT_X || p==STAT_BOX_Y) ? STAT_BOX_X : STAT_X;
    if (key==KEY_F2)
        return !paired ? STAT_BOX_X : p==STAT_Y || p==STAT_BOX_X ? STAT_BOX_Y : STAT_Y;
    if (key==KEY_NUM)
        return p==STAT_BOX_X ? STAT_X : p==STAT_BOX_Y ? STAT_Y :
               p==STAT_Y ? STAT_BOX_Y : STAT_BOX_X;
    if (key==KEY_F3 && paired) return STAT_FIT;
    if (key==KEY_F4 && paired) return STAT_GRAPH;
    return p;
}

inline const char *axisKey(int i,StatsPage p,bool paired) {
    if (!paired) return i ? "Box" : "Stats";
    return select(i ? KEY_F2 : KEY_F1,p,true)==(i ? STAT_BOX_Y : STAT_BOX_X)
        ? (i ? "Box Y" : "Box X") : (i ? "Y" : "X");
}

inline int px(unsigned t) { return 15 + (t*225+127)/255; }
inline int py(unsigned t) { return 85 - (t*48+127)/255; }

inline void rim(UI_Display *d,Trace &t,bool save) {
    int j=0;
    auto pixel=[&](int x,int y) {
        if (save) t.rim[j]=d->pixelAt(x,y);
        else d->draw_point(x,y,t.rim[j]);
        ++j;
    };
    for (int i=0; i<6; ++i) {
        pixel(t.x+i,t.y);
        pixel(t.x+6,t.y+i);
        pixel(t.x+6-i,t.y+6);
        pixel(t.x,t.y+6-i);
    }
}

inline bool move(unsigned key,unsigned n,uint8_t &point) {
    if (key==KEY_LEFT) point=point ? point-1 : n-1;
    else if (key==KEY_RIGHT) point=point+1u==n ? 0 : point+1;
    else if (key==KEY_UP) point=0;
    else if (key==KEY_DOWN) point=n-1;
    else return false;
    return true;
}

inline void cursor(UI_Display *d,const CalcStats &s,unsigned k,Trace &t,bool moving) {
    const int x=px(s.point[k][0])-3, y=py(s.point[k][1])-3;
    if (!moving || t.x!=x || t.y!=y) {
        if (moving) rim(d,t,false);
        t.x=x; t.y=y; t.valid=true;
        rim(d,t,true);
        d->draw_rect(x,y,7,7,UI_COL_INK,-1);
        if (moving) {
            // Don't include the entire empty strip down to the text.
            d->endFrame();
            d->beginFrame();
        }
    }
    if (moving) d->draw_rect(9,99,238,8,-1,UI_COL_WHITE);
    char buf[56];
    const double a=s.pair[k][0], b=s.pair[k][1];
    const bool whole=std::fabs(a)<=9007199254740992.0 && std::fabs(b)<=9007199254740992.0 &&
                     std::floor(a)==a && std::floor(b)==b;
    if (whole && (std::fabs(a)>=1e9 || std::fabs(b)>=1e9)) {
        // Preserve adjacent integers up to 2^53; two signed words fit 39 cells.
        char xText[32],yText[32];
        calc_decimal::format(xText,a,17);
        calc_decimal::format(yText,b,17);
        snprintf(buf,sizeof(buf),"#%u %.18s,%.18s",k+1,xText,yText);
    } else if (whole && (a || !std::signbit(a)) && (b || !std::signbit(b))) {
        snprintf(buf,sizeof(buf),"#%u  X=%d  Y=%d",k+1,int(a),int(b));
    } else {
        char xText[32],yText[32];
        for (int digits : {9,7}) {
            calc_decimal::format(xText,a,digits);
            calc_decimal::format(yText,b,digits);
            if (snprintf(buf,sizeof(buf),"#%u  X=%.18s  Y=%.18s",k+1,xText,yText)<=39) break;
        }
    }
    d->draw_text_centered(9,99,238,8,UI_COL_MUTED,-1,buf);
}

inline void number(char (&buf)[32],double v) {
    if (std::isnan(v)) strcpy(buf,"n/a");
    else if (!std::isfinite(v)) strcpy(buf,"out of range");
    else if (std::fabs(v)>=1e12 && std::fabs(v)<=9007199254740992.0 && std::floor(v)==v)
        calc_decimal::format(buf,v,17);
    else calc_decimal::format(buf,v==0.0 ? 0.0 : v,13);
}

inline void distribution(UI_Display *d,const CalcStats &s,bool second) {
    calc_stats::Box box;
    if (!calc_stats::box(s,second,box)) return;
    const auto &c=second ? s.y : s.x;
    const int l=px(box.mark[0]), mid=px(box.mark[1]), r=px(box.mark[2]);
    if (c.low!=c.high) {
        d->draw_hline(15,240,39,UI_COL_INK);
        d->draw_vline(15,35,43,UI_COL_INK);
        d->draw_vline(240,35,43,UI_COL_INK);
    }
    if (r>l) d->draw_rect(l,32,r-l+1,14,UI_COL_INK,UI_COL_PILL_BG);
    d->draw_vline(mid,31,46,UI_COL_INK);
    char a[32],b[32];
    number(a,c.low); number(b,c.high);
    if (strlen(a)+strlen(b)>37) {
        calc_decimal::format(a,c.low,11);
        calc_decimal::format(b,c.high,11);
    }
    d->draw_text_raw(13,48,8,UI_COL_MUTED,-1,a);
    d->draw_text_raw(242-6*int(strlen(b)),48,8,UI_COL_MUTED,-1,b);
    for (int i=0; i<3; ++i) {
        const int y=58+i*13;
        if (i==1) d->draw_rect(8,y-1,240,13,-1,UI_COL_ALT_ROW);
        d->draw_text_raw(13,y,12,UI_COL_TEXT,-1,i==0 ? "Q1" : i==1 ? "Median" : "Q3");
        number(a,box.value[i]);
        if (i==1 && box.belowRange) strcpy(a,"below range");
        d->draw_text_raw(242-6*int(strlen(a)),y,12,UI_COL_INK,-1,a);
    }
    d->draw_text_centered(9,99,238,8,UI_COL_MUTED,-1,"Q1/3 ceil(np)  Med avg  ends min/max");
}

inline void draw(UI_Display *d,const CalcStats &s,StatsPage page,unsigned point,int slot,Trace &t) {
    const bool pair=page==STAT_FIT || page==STAT_GRAPH;
    const bool flatX=s.x.low==s.x.high, flatY=s.y.low==s.y.high;
    const bool box=page==STAT_BOX_X || page==STAT_BOX_Y;
    const bool second=page==STAT_Y || page==STAT_BOX_Y;
    t.valid=false;
    d->draw_round_rect(6,15,244,96,UI_COL_INK,UI_COL_WHITE);
    d->draw_rect(7,16,242,13,-1,UI_COL_INK);
    char title[48];
    if (!slot && pair)
        snprintf(title,sizeof(title),"%s   X, Y   n=%d",
                 page==STAT_GRAPH ? "Plot < >" : "Y = aX + b (dec)",s.n);
    else if (!slot)
        snprintf(title,sizeof(title),"%s   %c   n=%d",box ? "Box (dec)" : "Stats (dec)",
                 second ? 'Y' : 'X',s.n);
    else if (pair)
        snprintf(title,sizeof(title),"%s   X:L%d   Y:L%d   n=%d",
                 page==STAT_GRAPH ? "Plot < >" : "Y = aX + b (dec)",slot,s.ySlot,s.n);
    else
        snprintf(title,sizeof(title),"%s   %c:L%d   n=%d",box ? "Box (dec)" : "Stats (dec)",
                 second ? 'Y' : 'X',second ? s.ySlot : slot,s.n);
    d->draw_text_raw(14,19,8,UI_COL_WHITE,-1,title);
    if (box) { distribution(d,s,second); return; }
    if (page==STAT_GRAPH) {
        d->draw_box(10,32,245,90,UI_COL_BORDER,UI_COL_WHITE);
        if (!flatX)
            d->draw_line(px(s.line[0]),py(s.line[1]),px(s.line[2]),py(s.line[3]),UI_COL_BORDER);
        for (int i=0; i<s.n; ++i)
            d->draw_rect(px(s.point[i][0])-1,py(s.point[i][1])-1,3,3,-1,UI_COL_INK);
        cursor(d,s,point,t,false);
        return;
    }
    static const char *const one[]={"Mean","Population SD","Sample SD","Minimum","Maximum"};
    static const char *const fit[]={"Slope a","Intercept b","Pearson r","Mean X","Mean Y"};
    const auto &c=second ? s.y : s.x;
    const double values[]={pair ? s.slope : c.mean, pair ? s.intercept : c.population,
                           pair ? s.r : c.sample, pair ? s.x.mean : c.low,
                           pair ? s.y.mean : c.high};
    for (int i=0; i<5; ++i) {
        const int y=32+i*13;
        if (i&1) d->draw_rect(8,y-1,240,13,-1,UI_COL_ALT_ROW);
        d->draw_text_raw(13,y,12,UI_COL_TEXT,-1,pair ? fit[i] : one[i]);
        char buf[32];
        number(buf,values[i]);
        d->draw_text_raw(242-6*int(strlen(buf)),y,12,UI_COL_INK,-1,buf);
    }
    const char *hint=pair && flatX ? "Constant X: no unique fit" :
                     pair && flatY ? "Constant Y: r is undefined" :
                     !pair && s.n==1 ? "Sample SD needs at least 2 points" :
                     slot ? "1-9: choose Y list    F6: catalog" :
                            "NUM: box plot     F6: output";
    d->draw_text_centered(9,99,238,8,UI_COL_MUTED,-1,hint);
}
} // namespace stats_view
