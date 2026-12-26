// Physical picker owner: query/result damage, visible page, stable palette tokens.
// No implicit decode buffer, global alphabet latch, CAS call or filesystem access.
#include "CalcInternal.h"
#include "CalcPickerUi.h"
namespace calc_internal {
static constexpr int kPolarAngleCell=12;
struct CalcCharItem {
    const char *label;
    const char *token;
};

static const CalcCharItem kCharsItems[CHARS_COUNT] = {
    { "_",   "_" },      { ":=",  ":=" },     { "->",  "->" },     { "!=",  "!=" },     { "<=",  "<=" },     { ">=",  ">=" },
    { "<",   "<" },      { ">",   ">" },      { "==",  "==" },     { "|",   "|" },      { "'",   "'" },      { "oo",  "oo" },
    { nullptr, kPolarAngle }, { "+-", "+-" },     { nullptr,  "theta" },  { nullptr,  "alpha" },  { nullptr,  "beta" },   { nullptr,  "gamma" },
    { nullptr,  "delta" },  { nullptr,  "Delta" },  { nullptr,  "lambda" }, { nullptr,  "mu" },     { nullptr,  "sigma" },  { nullptr,  "omega" },
    { nullptr, "pi" }, { "i", "i" }, { nullptr, "rho" }, { nullptr, "phi" }, { nullptr, "psi" }, { nullptr, "eta" },
    { "[", "[" }, { "]", "]" }, { "{", "{" }, { "}", "}" }, { "..", ".." }, { "!", "!" }
};

/* Page 2 of SHIFT + VARS: 30 high-frequency Giac units (all verified via mksa()) */
static const CalcCharItem kUnitItems[UNIT_COUNT] = {
    { "m",   "_m" },     { "cm",  "_cm" },    { "mm",  "_mm" },    { "km",  "_km" },    { "kg",  "_kg" },    { "g",   "_g" },
    { "s",   "_s" },     { "min", "_min" },   { "h",   "_h" },     { "m/s", "_(m/s)" }, { "N",   "_N" },     { "Pa",  "_Pa" },
    { "kPa", "_kPa" },   { "MPa", "_MPa" },   { "atm", "_atm" },   { "J",   "_J" },     { "W",   "_W" },     { "K",   "_K" },
    { "V",   "_V" },     { "A",   "_A" },     { "Ohm", "_Ohm" },   { "Hz",  "_Hz" },    { "deg", "_deg" },   { "mol", "_mol" },
    { "L", "_L" }, { "mL", "_mL" }, { "in", "_inch" }, { "ft", "_ft" }, { "lb", "_lb" }, { "kWh", "_kWh" }
};


const char *paletteToken(bool unit,unsigned index) {
    return unit?kUnitItems[index%UNIT_COUNT].token:kCharsItems[index%CHARS_COUNT].token;
}
static void refreshCatalogFilter(CalcState *st) {
    if (st == NULL) return;
    st->cat_match_count = calcCatalogFilter(st->cat_id, st->cat_query, &st->cat_matches, CALC_CATALOG_MAX);
    st->popup_sel = 0;
    st->cat_scroll = 0;
}

// Preserve the painted sheet and untouched result rows. Pending
// refinements union their damage; an interleaved navigation, toast or
// full redraw invalidates that reuse.
enum { CAT_DAMAGE_ROWS=(1u<<CATALOG_ROWS)-1, CAT_DAMAGE_RAIL=1u<<CATALOG_ROWS,
       CAT_DAMAGE_DETAIL=1u<<(CATALOG_ROWS+1), CAT_DAMAGE_SOFT=1u<<(CATALOG_ROWS+2) };
static_assert((CAT_DAMAGE_ROWS|CAT_DAMAGE_RAIL|CAT_DAMAGE_DETAIL|CAT_DAMAGE_SOFT)<=UINT8_MAX);
static void changeCatalogFilter(CalcState *st) {
    const bool clean=(!st->dirty_mask || st->dirty_mask==CALC_DIRTY_QUERY) &&
                     !st->popup_sel && !st->cat_scroll && !st->toast_until_ms;
    const int count=st->cat_match_count;
    uint16_t ids[CATALOG_ROWS];
    if (clean) {
        for (int i=0;i<CATALOG_ROWS;++i)
            ids[i]=i<count ? st->cat_matches[i] : UINT16_MAX;
    }
    refreshCatalogFilter(st);
    const int n=st->cat_match_count;
    if (!clean) {
        st->dirty_mask|=CALC_DIRTY_HIST;
        // Nonfirst-row navigation and coalesced keystrokes can bypass the
        // query-only painter. Still replace disappearing action captions.
        if ((!count)!=(!n)) st->dirty_mask|=CALC_DIRTY_SOFT;
        return;
    }
    unsigned damage=st->dirty_mask ? st->cat_damage : 0;
    // Info and Insert actions are present only for a nonempty result set.
    if ((!count)!=(!n)) damage|=CAT_DAMAGE_ROWS|CAT_DAMAGE_DETAIL|CAT_DAMAGE_SOFT;
    else for (int i=0;i<CATALOG_ROWS;++i) {
        const unsigned id=i<n ? st->cat_matches[i] : UINT16_MAX;
        if (id!=ids[i]) {
            damage|=1u<<i;
            if (!i) damage|=CAT_DAMAGE_DETAIL;
        }
    }
    if (n!=count && (n>CATALOG_ROWS || count>CATALOG_ROWS)) damage|=CAT_DAMAGE_RAIL;
    st->cat_damage=damage;
    st->dirty_mask=CALC_DIRTY_QUERY;
}

void openCatalogPopup(CalcState *st) {
    if (st == NULL) return;
    st->shift = 0;
    st->popup = POPUP_CATALOG;
    st->help_page=0;
    st->cat_id=CAT_ALL;st->cat_numbered=0;
    st->cat_query[0] = '\0';
    st->cat_query_len = 0;
    refreshCatalogFilter(st);
    st->dirty_mask = CALC_DIRTY_FULL;
}

void movePicker(CalcState *st,int next,int scroll) {
    const bool catalog=st->popup==POPUP_CATALOG;
    if (next==st->popup_sel && (!catalog || scroll==st->cat_scroll)) return;
    if (st->toast_until_ms || (st->dirty_mask & ~(CALC_DIRTY_POPUP|CALC_DIRTY_TOP)))
        st->dirty_mask=CALC_DIRTY_FULL;
    else markPopupMove(st,st->popup_sel,catalog ? st->cat_scroll : 0);
    st->popup_sel=next;
    if (catalog) st->cat_scroll=scroll;
}

// The sheet can return a stable catalogue ID, never an editor or a transient string.
int catalogKey(CalcState *st,uint32_t key) {
    const int vis = CATALOG_ROWS;
    const int digit=keyToDigitIndex(key);
    if((st->shift || st->cat_numbered) && digit>=0){
        if(digit<vis && st->cat_scroll+digit<st->cat_match_count)
            movePicker(st,st->cat_scroll+digit,st->cat_scroll);
        return -1; // a short last page must never select a hidden command
    }
    if (key == KEY_F1) {
        st->cat_id = (uint8_t)((st->cat_id + CAT_COUNT - 1) % CAT_COUNT);
        changeCatalogFilter(st);
        return -1;
    }
    if (key == KEY_F2) {
        st->cat_id = (uint8_t)((st->cat_id + 1) % CAT_COUNT);
        changeCatalogFilter(st);
        return -1;
    }
    if(key==KEY_F3&&!st->shift){
        if(st->cat_match_count){st->help_page=1;st->dirty_mask=CALC_DIRTY_FULL;}
        return -1;
    }
    if((key==KEY_F3||key==KEY_BACKSPACE)&&st->shift){
        if(!st->cat_query_len&&!st->popup_sel&&!st->cat_scroll)return -1;
        st->cat_query[0]='\0';st->cat_query_len=0;changeCatalogFilter(st);return -1;
    }
    if(key==KEY_UP||key==KEY_DOWN||key==KEY_LEFT||key==KEY_RIGHT||key==KEY_F4){
        const unsigned n=st->cat_match_count;if(!n)return -1;
        const int dir=key==KEY_UP?-2:key==KEY_DOWN?2:(key==KEY_LEFT||(key==KEY_F4&&st->shift))?-1:1;
        const unsigned next=st->shift&&(key==KEY_UP||key==KEY_DOWN)?(key==KEY_UP?0:n-1):
            datum::PageCursor::movePaged(st->popup_sel,n,1,vis,dir).index;
        movePicker(st,int(next),int(next/vis*vis));return -1;
    }
    if (key==KEY_ENTER || key==KEY_F5)
        return (st->popup_sel>=0 && st->popup_sel<st->cat_match_count) ? st->cat_matches[st->popup_sel] : -1;
    if (key == KEY_BACKSPACE) {
        if (st->cat_query_len > 0) {
            st->cat_query[--st->cat_query_len] = '\0';
            changeCatalogFilter(st);
        }
        return -1;
    }
    if(st->cat_numbered)return -1;
    /* Direct A-Z input is local to the picker, independent of editor ALPHA. */
    char ch = mapAlphaChar(key, false);
    if (ch >= 'a' && ch <= 'z' && st->cat_query_len + 1 < (int)sizeof(st->cat_query)) {
        st->cat_query[st->cat_query_len++] = ch;
        st->cat_query[st->cat_query_len] = '\0';
        changeCatalogFilter(st);
    }
    return -1;
}

void drawCatalogQuery(UI_Display *disp,CalcState *st) {
    static const char *const cats[]={"全部","微积分","代数","求解","矩阵","三角","数值","统计"};
    static_assert(sizeof(cats)/sizeof(*cats)==CAT_COUNT,"catalog category count");
    const bool zh=ui_language_zh;
    const char *cat=zh?cats[st->cat_id]:calcCatalogCatName(st->cat_id);
    snprintf(st->scratch,sizeof(st->scratch),zh?UI_UTF8_MARK "%s %s_ %d":"%s %s_ %d",cat,st->cat_query,st->cat_match_count);
    // The query and caret must be visible even with SHIFT and long category
    // names; omit only the count if it competes with the actual edit string.
    UI_Chrome::topBar(disp);
    const int maxRight=UI_Chrome::pagePill(disp,unsigned(st->cat_scroll)/CATALOG_ROWS+1,
        (st->cat_match_count+CATALOG_ROWS-1)/CATALOG_ROWS,st->shift?227:251);
    const char *input=st->cat_numbered?"123":"abc";
    UI_Chrome::topBadge(disp,maxRight-23,22,input);
    const int textRight=maxRight-26,room=textRight-36;
    if(disp->measure_text_px(st->scratch,zh?12:8)>room)
        snprintf(st->scratch,sizeof(st->scratch),zh?UI_UTF8_MARK "%s %s_":"%s %s_",cat,st->cat_query);
    if(disp->measure_text_px(st->scratch,zh?12:8)>room)
        snprintf(st->scratch,sizeof(st->scratch),"%s_",st->cat_query);
    UI_Chrome::titleStatus(disp,"MATH",st->scratch,textRight);
    if(st->shift)UI_Chrome::modifier(disp,235,true);
}

static void drawCatalogRow(UI_Display *disp,int entry,int ry,bool sel,bool numbered) {
    using C=CalcDirectoryCard;
    C::resultFocus(disp,ry,sel);
    if(numbered)UI_Chrome::indexStyled(disp,C::left+4,ry+3,char('1'+(ry-C::resultTop)/C::resultPitch),sel);
    C::caption(disp,entry,ry,C::left+(numbered?20:4),C::x+C::w-10);
}

static void drawCatalogEmpty(UI_Display *disp) {
    using C=CalcDirectoryCard;
    disp->draw_text_centered(C::x+6,C::resultTop+20,C::w-12,12,UI_COL_MUTED,-1,
                            UI_TR("No matching commands","没有匹配命令"));
}

static const char *catalogDetail(const CalcState *st,bool zh,CalcCatalogDetailBuffer &buffer) {
    if (!st->cat_match_count)
        return UI_TR("Name or pinyin initials (part or all)","函数名或部分首字母（如 jf）");
    const int id=st->cat_matches[st->popup_sel];
    return zh ? calcCatalogDetailZh(id,buffer) : calcCatalogDetailEn(id,buffer);
}

bool paintCatalogFilter(UI_Display *disp,CalcState *st) {
    using C=CalcDirectoryCard;
    const int n=st->cat_match_count;
    const unsigned damage=st->cat_damage;
    const bool zh=ui_language_zh;
    CalcCatalogDetailBuffer detailBuffer;
    // One LCD submission per refilter: skip untouched raster work without
    // imposing multiple callback/transfer setups on the physical bus.
    drawCatalogQuery(disp,st);
    if (damage&CAT_DAMAGE_ROWS) {
        const auto clear=[](UI_Display *d,int y,int h) {
            d->fillBand(C::left,y,C::right-C::left-4,h,UI_COL_WHITE);
        };
        if (!n) {
            clear(disp,C::resultTop,C::resultHeight);
            drawCatalogEmpty(disp);
        } else {
            for (int r=0;r<CATALOG_ROWS;++r) {
                if (!(damage&(1u<<r))) continue;
                const int y=C::Results::at(r);
                if (r<n) drawCatalogRow(disp,st->cat_matches[r],y,r==0,st->cat_numbered);
                else clear(disp,y,C::resultPitch);
            }
        }
    }
    if (damage&CAT_DAMAGE_RAIL) {
        constexpr int x=C::x+C::w-6, h=C::resultHeight;
        disp->fillBand(x,C::resultTop,3,h,UI_COL_WHITE);
        if (n>CATALOG_ROWS) disp->draw_scrollbar(x,C::resultTop,h,n,CATALOG_ROWS,0);
    }
    if (damage&CAT_DAMAGE_DETAIL) C::summary(disp,catalogDetail(st,zh,detailBuffer));
    return damage&CAT_DAMAGE_SOFT;
}

void drawCardCatalogList(UI_Display *disp,CalcState *st,bool moving) {
    using C=CalcDirectoryCard;
    if(st->help_page&&st->cat_match_count&&st->popup_sel<st->cat_match_count){
        C::showHelp(disp,st->cat_matches[st->popup_sel],unsigned(st->help_page-1));return;
    }

    constexpr int mx=C::x, mw=C::w, body=C::resultTop;
    const int vis = CATALOG_ROWS;
    const bool zh=ui_language_zh;
    CalcCatalogDetailBuffer detailBuffer;
    // Neither the rule nor the detail band is part of the scrollable body.
    constexpr int rows_h=C::resultHeight;

    // Fixed five-row pages keep ordinals on the *current* page. A short
    // last page must clear every old row; no shifting entire viewports.
    const bool scrolled=moving && st->cat_scroll!=st->old_scroll;
    if(!moving || scrolled){
        C::detailFrame(disp);
        drawCatalogQuery(disp,st);
    }
    const bool reuse=moving&&!scrolled;
    if (st->cat_match_count <= 0) {
        drawCatalogEmpty(disp);
        C::summary(disp,catalogDetail(st,zh,detailBuffer));
    } else {
        for (int r = 0; r < vis; r++) {
            int idx = st->cat_scroll + r;
            if (idx >= st->cat_match_count) break;
            int ry = C::Results::at(r);
            bool sel = (idx == st->popup_sel);
            if(reuse){
                if(sel==(idx==st->old_focus))continue;
                if(disp->togglePickerRow(C::left,ry,C::right-C::left-4,C::resultPitch,sel)){
                    if(st->cat_numbered)UI_Chrome::indexStyled(disp,C::left+4,ry+3,char('1'+r),sel);
                    continue;
                }
            }
            drawCatalogRow(disp,st->cat_matches[idx],ry,sel,st->cat_numbered);
        }
        if ((!moving || scrolled) && st->cat_match_count > vis) {
            disp->draw_scrollbar(mx + mw - 6, body, rows_h,
                                 (uint32_t)st->cat_match_count, (uint32_t)vis, (uint32_t)st->cat_scroll);
        }
        // Footer damage stays out of the moving row band.
        if (moving && !scrolled) { disp->endFrame(); disp->beginFrame(); }
        C::summary(disp,catalogDetail(st,zh,detailBuffer));
    }
}

void drawCardChars(UI_Display *disp,CalcState *st,bool moving) {
    constexpr int mx=CalcDirectoryCard::x,mw=CalcDirectoryCard::w;
    constexpr int cols=CHARS_COLS;
    const bool unit_page = (st->help_page != 0);

    if (unit_page) {
        static const char *const kUnitDescEn[UNIT_COUNT] = {
            "Length: meter (SI base)","Length: 1e-2 m","Length: 1e-3 m","Length: 1e3 m","Mass: kilogram (SI base)","Mass: 1e-3 kg",
            "Time: second (SI base)","Time: 60 s","Time: 3600 s","Speed: m/s","Force: newton (kg*m/s^2)","Pressure: pascal (N/m^2)",
            "Pressure: 1e3 Pa","Pressure: 1e6 Pa","Pressure: 101325 Pa","Energy: joule (N*m)","Power: watt (J/s)","Temp: kelvin (SI base)",
            "Voltage: volt (J/C)","Current: ampere (SI base)","Resistance: ohm (V/A)","Freq: hertz (1/s)","Angle: pi/180 rad","Amount: mole (SI base)",
            "Volume: 1e-3 m^3","Volume: 1e-6 m^3","Length: 0.0254 m","Length: 0.3048 m","Mass: 0.4536 kg","Energy: 3.6e6 J"
        };
        static const char *const kUnitDescZh[UNIT_COUNT] = {
            UI_UTF8_MARK "长度单位 _m",UI_UTF8_MARK "长度单位 _cm (1e-2 m)",UI_UTF8_MARK "长度单位 _mm (1e-3 m)",UI_UTF8_MARK "长度单位 _km (1e3 m)",
            UI_UTF8_MARK "质量单位 _kg",UI_UTF8_MARK "质量单位 _g (1e-3 kg)",UI_UTF8_MARK "时间单位 _s",UI_UTF8_MARK "时间单位 _min (60 s)",
            UI_UTF8_MARK "时间单位 _h (3600 s)",UI_UTF8_MARK "速度单位 _(m/s)",UI_UTF8_MARK "力单位 _N (kg*m/s^2)",UI_UTF8_MARK "压强单位 _Pa (N/m^2)",
            UI_UTF8_MARK "压强单位 _kPa (1e3 Pa)",UI_UTF8_MARK "压强单位 _MPa (1e6 Pa)",UI_UTF8_MARK "大气压 _atm (101325 Pa)",UI_UTF8_MARK "能量单位 _J (N*m)",
            UI_UTF8_MARK "功率单位 _W (J/s)",UI_UTF8_MARK "温度单位 _K",UI_UTF8_MARK "电压单位 _V (J/C)",UI_UTF8_MARK "电流单位 _A",
            UI_UTF8_MARK "电阻单位 _Ohm (V/A)",UI_UTF8_MARK "频率单位 _Hz (1/s)",UI_UTF8_MARK "角度单位 _deg (pi/180)",UI_UTF8_MARK "物质的量 _mol",
            UI_UTF8_MARK "体积单位 _L (1e-3 m^3)",UI_UTF8_MARK "体积单位 _mL (1e-6 m^3)",UI_UTF8_MARK "长度单位 _inch (0.0254 m)",UI_UTF8_MARK "长度单位 _ft (0.3048 m)",
            UI_UTF8_MARK "质量单位 _lb (0.4536 kg)",UI_UTF8_MARK "能量单位 _kWh (3.6e6 J)"
        };
        datum::MenuSource src{};
        src.count = UNIT_COUNT;
        src.layout = datum::MenuLayout::TwoCol;
        src.allowTopTabFocus = true;
        src.labelFn = [](void*, unsigned i, char*, size_t)->const char* { return kUnitItems[i].label; };
        src.rightFn = [](void*, unsigned i, char*, size_t)->const char* { return kUnitItems[i].token; };
        src.descFn = [](void*, unsigned i, char*, size_t)->const char* { return (ui_language_zh ? kUnitDescZh : kUnitDescEn)[i]; };
        datum::StandardMenu::draw(disp, src, unsigned(st->popup_sel % UNIT_COUNT),
                                  moving ? int(st->old_focus) : -1, st->calcTabs.focused);
        return;
    }

    if (!moving) {
        disp->fillBand(0,UI_CONTENT_Y,256,UI_CONTENT_H,UI_COL_WHITE);
    }

    using R=UI_Chrome::FullRows;
    constexpr int cw=(mw-16)/cols, ch=R::pitch;
    constexpr int gx0=mx+15;
    for(int i=0;i<CHARS_ROWS;++i) {
        const int y=R::at(i);
        if(!moving || i==st->old_focus/cols || i==st->popup_sel/cols) {
            if(!st->charColumn&&!st->calcTabs.focused)
                UI_Chrome::indexStyled(disp,mx+1,y+(ch-11)/2,char('1'+i),i==st->popup_sel/cols);
        }
        if(!moving) {
            disp->draw_rect(gx0-1,y,cw*cols,ch,-1,UI_COL_CARD);
            for(int c=1;c<cols;++c)disp->draw_vline(gx0+c*cw-1,y+3,y+12,UI_COL_GROUP);
        }
    }
    // Repaint just old and new key cells. Keep the disjoint rows/cells
    // in separate LCD transactions instead of flushing their bounding box.
    bool painted=false;
    for (int i = 0; i < CHARS_COUNT; i++) {
        if (moving && i!=st->old_focus && i!=st->popup_sel) continue;
        if (moving && painted) {
            disp->endFrame();
            disp->beginFrame();
        }
        painted=true;
        int r = i / cols;
        int c = i % cols;
        int cx = gx0 + c * cw;
        int cy = R::at(r);
        bool sel = (i == st->popup_sel)&&!st->calcTabs.focused;
        UI_Chrome::browseFocus(disp, cx, cy, cw - 2, ch, sel,UI_COL_CARD);
        const int left=!st->calcTabs.focused&&st->charColumn && r==st->popup_sel/cols ? 15 : 0;
        if(left)UI_Chrome::indexStyled(disp,cx+3,cy+(ch-11)/2,char('1'+c),sel);
        if (i==kPolarAngleCell) {
            using namespace ui_math_ink;
            const int width=symbolWidth(MATH_SYM_ANGLE);
            disp->draw_math_glyph(cx+left+(cw-2-left-width)/2,R::glyph(r,8),face(MATH_SYM_ANGLE,true),width,8,UI_COL_TEXT);
        } else if((i>=14 && i<=24) || (i>=26 && i<=29)){
            using namespace ui_math_ink;
            // Existing 12-row equation-editor masters anchor the picker too.
            // Four new MSB-first 6x12 cells: rho, phi, psi, eta (48 ROM bytes).
            static constexpr uint8_t extra[4][12]={
                {0,0,0,0x70,0x88,0x88,0x88,0xf0,0x80,0x80,0x80,0},
                {0,0x20,0x20,0x70,0xa8,0xa8,0xa8,0x70,0x20,0x20,0,0},
                {0,0x20,0x20,0xa8,0xa8,0xa8,0x70,0x20,0x20,0x20,0,0},
                {0,0,0,0x98,0xa4,0x84,0x84,0x84,0x04,0x04,0x08,0}};
            const uint8_t *glyph=i>=26?extra[i-26]:cellFace(i==24?MATH_SYM_PI:MATH_SYM_THETA+i-14);
            disp->draw_math_glyph(cx+left+(cw-2-left-Width)/2,R::glyph(r,12),glyph,Width,12,UI_COL_TEXT);
        } else disp->draw_text_centered(cx + left + 1, R::glyph(r,8), cw - left - 4, 8,
                                        UI_COL_TEXT, -1, kCharsItems[i].label);
    }
}


} // namespace calc_internal
