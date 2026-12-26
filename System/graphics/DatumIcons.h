#pragma once
#include "UICore.h"

// Approved R9 desktop Option A ("Precision Instrument"): nine native 24x16
// four-role duotone pixel artworks. Packed 2-bit masks use 864 ROM bytes and
// zero framebuffer/heap storage. Role 0 tracks the local card paper; Role 3
// deepens from PILL_BG (204) to GROUP (187) on the 221 focus wash so washes
// remain crisp on a reflective 4bpp monochrome LCD.
namespace datum_icons {
static constexpr int width=24,height=16;
#include "DatumIconData.inc"
static_assert(sizeof(artwork)==9*width*height/4,"nine native icon stamps");
static_assert((width&3)==0,"stamp2 consumes complete four-pixel role groups");
struct Palette {
    uint8_t pairs[16]{};
    constexpr Palette(uint8_t paper,uint8_t ink,uint8_t detail,uint8_t wash) {
        const uint8_t c[]={uint8_t(paper>>4),uint8_t(ink>>4),uint8_t(detail>>4),uint8_t(wash>>4)};
        for(unsigned v=0;v<16;++v)pairs[v]=(c[v>>2]<<4)|c[v&3];
    }
};
static constexpr Palette normal{UI_COL_WHITE,UI_COL_INK,UI_COL_MUTED,UI_COL_PILL_BG},
    focus{UI_COL_FOCUS_BG,UI_COL_INK,UI_COL_MUTED,UI_COL_GROUP},
    disabled{UI_COL_WHITE,UI_COL_MUTED,UI_COL_BORDER,UI_COL_ALT_ROW};
inline void draw(UI_Display *d,unsigned i,int x,int y,bool enabled,uint8_t paper) {
    if(i>=9)return;
    const auto &palette=!enabled?disabled:paper==UI_COL_FOCUS_BG?focus:normal;
    d->stamp2Palette(x,y,width,height,artwork[i],palette.pairs);
}
}
