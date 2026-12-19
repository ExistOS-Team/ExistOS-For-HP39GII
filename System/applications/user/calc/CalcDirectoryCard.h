#pragma once
#include "UICore.h"

// Datum shell for Calc command pickers. Half-open geometry, bounded by
// the top bar and softkeys. List rows leave enough space for the Han face.
struct CalcDirectoryCard {
    static constexpr int x=6, y=14, w=244, h=98;
    static constexpr int left=x+4, right=x+w-4, body=y+14, footer=99;
    static constexpr int row=18, listH=16, gridRow=16, gridH=15;
    // MATH uses the full 70-pixel body for five dense rows. One pixel
    // above and below the 12px labels, plus an independent footer rule.
    static constexpr int mathRows=5, mathRow=14;
    static_assert(body+mathRows*mathRow==footer-1);
    static_assert(y==UI_CONTENT_Y && y+h==UI_SOFTKEY_Y);
    static_assert(body+3*row+listH==footer-1);
    static_assert(body+4*gridRow+gridH<y+h-1);
    static void frame(UI_Display *d) { UI_Chrome::sheet(d,x,y,w,h); }
    static void title(UI_Display *d,const char *label,const char *end="") {
        const int endW=d->measure_text_px(end,12);
        d->draw_text_clipped(x+6,y+1,w-12-(endW ? endW+6 : 0),12,UI_COL_INK,-1,label);
        if (endW) d->draw_text_clipped(x+w-6-endW,y+1,endW,12,UI_COL_HELP,-1,end);
    }
    static void listFocus(UI_Display *d,int at,bool selected) {
        UI_Chrome::rowFocus(d,left,at,right-left-4,listH,selected);
    }
    static void detailRule(UI_Display *d) {
        d->draw_hline(left,x+w-5,footer-1,UI_COL_BORDER);
    }
    static void detail(UI_Display *d,const char *text,bool zh,bool clear=false) {
        constexpr int width=w-12;
        if (clear) d->fillBand(x+6,footer,width,12,UI_COL_WHITE);
        if (text && *text)
            d->draw_text_clipped(x+6,footer+(zh ? 0 : 2),width,zh ? 12 : 8,UI_COL_HELP,-1,text);
    }
    static void mathFocus(UI_Display *d,int at,bool selected) {
        UI_Chrome::rowFocus(d,left,at,right-left-4,mathRow,selected);
    }
    static void gridFocus(UI_Display *d,int tx,int ty,int tw,bool selected) {
        UI_Chrome::browseFocus(d,tx,ty,tw,gridH,selected);
    }
};
