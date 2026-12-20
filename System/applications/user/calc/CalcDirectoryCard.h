#pragma once
#include "UICore.h"

// Datum shell for Calc command pickers. Half-open geometry, bounded by
// the top bar and softkeys. List rows leave enough space for the Han face.
struct CalcDirectoryCard : UI_WorkCard {
    static constexpr int row=18, listH=16, gridRow=16, gridH=15;
    // MATH and numbered completion are the same five-result card:
    // 14px bands for 12px text, followed by a separate detail strip.
    using Results=RowsWithDetail;
    static constexpr int resultRows=Results::count,resultPitch=Results::pitch;
    static constexpr int resultTop=Results::top,resultHeight=Results::end-resultTop;
    static_assert(resultTop==body && Results::end==footer-1 && resultRows==5);
    static_assert(body+3*row+listH==footer-1);
    static_assert(body+4*gridRow+gridH<y+h-1);
    static void listFocus(UI_Display *d,int at,bool selected) {
        UI_Chrome::rowFocus(d,left,at,right-left-4,listH,selected);
    }
    static void detailFrame(UI_Display *d,bool paperReady=false) {
        frame(d,paperReady);
        d->draw_hline(left,x+w-5,Results::end,UI_COL_BORDER);
    }
    static void detail(UI_Display *d,const char *text,bool zh,bool clear=false) {
        constexpr int width=w-12;
        if (clear) d->fillBand(x+6,footer,width,12,UI_COL_WHITE);
        if (text && *text)
            d->draw_text_clipped(x+6,footer+(zh ? 0 : 2),width,zh ? 12 : 8,UI_COL_HELP,-1,text);
    }
    static constexpr int textAt(int at,int face) { return at+(resultPitch-face)/2; }
    static void resultFocus(UI_Display *d,int at,bool selected) {
        UI_Chrome::rowFocus(d,left,at,right-left-4,resultPitch,selected);
    }
    static void gridFocus(UI_Display *d,int tx,int ty,int tw,bool selected) {
        UI_Chrome::browseFocus(d,tx,ty,tw,gridH,selected);
    }
};
