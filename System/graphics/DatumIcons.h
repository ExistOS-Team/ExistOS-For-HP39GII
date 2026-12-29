#pragma once
#include "UICore.h"

// Datum Ten: keep exact authored 2-bit roles as source. Pack the normal
// palette at compile time, then reuse those same native rows for focus
// and busy colors. Desktop boot copies nine normal sprites directly.
namespace datum_icons {
static constexpr int width=24,height=20;
struct Stamp {uint8_t x,y,w,h;uint16_t offset;};
static_assert(sizeof(Stamp)==6,"bounded constant sprite metadata");
#include "DatumIconData.inc"
static_assert(sizeof(stamps)/sizeof(stamps[0])==10 && sizeof(artwork)==960,"ten exact native masks");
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
struct NativeSprites {
    uint8_t rows[2*sizeof artwork]{};
    constexpr NativeSprites() {
        for(unsigned i=0;i<sizeof artwork;++i) {
            rows[2*i]=normal.pairs[artwork[i]>>4];
            rows[2*i+1]=normal.pairs[artwork[i]&15];
        }
    }
};
struct BytePalette {
    uint8_t slots[256]{};
    constexpr explicit BytePalette(const Palette &to) {
        for(unsigned i=0;i<16;++i)slots[normal.pairs[i]]=to.pairs[i];
    }
};
alignas(4) static constexpr NativeSprites native;
static constexpr BytePalette focused(focus),inactive(disabled);
inline void draw(UI_Display *d,unsigned i,int x,int y,bool enabled,uint8_t paper) {
    if(i>=10)return;
    const auto &box=stamps[i];
    const auto *palette=!enabled?inactive.slots:paper==UI_COL_FOCUS_BG?focused.slots:nullptr;
    d->stamp4(x+box.x,y+box.y,box.w,box.h,native.rows+2*box.offset,palette);
}
}
