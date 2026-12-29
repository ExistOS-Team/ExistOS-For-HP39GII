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

// Input and presentation use the same controls. In abc, a bare digit key
// may type its alphabet legend. SHIFT exposes the matching numbered rows
// for one action; ALPHA keeps the same numbered scope latched.
struct CatalogControls {
    enum : uint8_t { Numbered=1, Shifted=2, Insert=1, Page=2, Reset=4, Backwards=8, Info=16 };
    uint8_t mode,soft;
    int count,first,visible;
    explicit CatalogControls(const CalcState *st):
        mode(uint8_t((st->cat_numbered||st->shift ? Numbered : 0)|(st->shift ? Shifted : 0))),
        soft(uint8_t((st->cat_match_count ? Insert : 0)|
             (st->cat_match_count>CATALOG_ROWS ? Page : 0)|
             (st->shift && (st->cat_query_len||st->popup_sel||st->cat_scroll) ? Reset : 0)|
             (st->shift && st->cat_match_count>CATALOG_ROWS ? Backwards : 0)|
             (!st->shift && st->cat_match_count ? Info : 0))),
        count(st->cat_match_count),first(st->cat_scroll),
        visible(count-first<CATALOG_ROWS ? count-first : CATALOG_ROWS) {}
    bool numbered() const { return mode&Numbered; }
    int slot(unsigned i) const {
        return int(i)<visible ? first+int(i) : -1;
    }
};

static void changeCatalogFilter(CalcState *st) {
    refreshCatalogFilter(st);
    // Paint consumes the final visible model, even if a category or query
    // change and navigation arrived in the same FIFO burst.
    st->dirty_mask|=CALC_DIRTY_QUERY;
}

void openCatalogPopup(CalcState *st) {
    if (st == NULL) return;
    st->shift = 0;
    st->toast_until_ms = 0; // the previous view must not cover the new description
    st->popup = POPUP_CATALOG;
    st->help_page=0;
    st->cat_id=CAT_ALL;st->cat_numbered=0;st->cat_ink.valid=false;
    st->cat_query[0] = '\0';
    st->cat_query_len = 0;
    refreshCatalogFilter(st);
    st->dirty_mask = CALC_DIRTY_FULL;
}

void movePicker(CalcState *st,int next,int scroll) {
    const bool catalog=st->popup==POPUP_CATALOG;
    if (next==st->popup_sel && (!catalog || scroll==st->cat_scroll)) return;
    if (catalog) {
        st->popup_sel=next;
        st->cat_scroll=scroll;
        st->dirty_mask|=CALC_DIRTY_POPUP;
        return;
    }
    if (st->toast_until_ms || (st->dirty_mask & ~(CALC_DIRTY_POPUP|CALC_DIRTY_TOP)))
        st->dirty_mask=CALC_DIRTY_FULL;
    else markPopupMove(st,st->popup_sel);
    st->popup_sel=next;
}

// The sheet can return a stable catalogue ID, never an editor or a transient string.
int catalogKey(CalcState *st,uint32_t key) {
    const CatalogControls controls(st);
    const int digit=keyToDigitIndex(key);
    if(controls.numbered() && digit>=0){
        const int next=controls.slot(unsigned(digit));
        if (next>=0)movePicker(st,next,controls.first);
        return -1; // digits outside the visible slots never change the focus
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
    if(key==KEY_F3||(key==KEY_BACKSPACE&&st->shift)){
        if(controls.soft&CatalogControls::Info){st->help_page=1;st->dirty_mask=CALC_DIRTY_FULL;}
        else if(controls.soft&CatalogControls::Reset){
            st->cat_query[0]='\0';st->cat_query_len=0;changeCatalogFilter(st);
        }
        return -1;
    }
    if(key==KEY_UP||key==KEY_DOWN||key==KEY_LEFT||key==KEY_RIGHT||key==KEY_F4){
        const bool sh=st->shift!=0;
        const unsigned n=controls.count;
        if (!n || (key==KEY_F4 && !(controls.soft&CatalogControls::Page)))return -1;
        const int dir=key==KEY_UP?-2:key==KEY_DOWN?2:(key==KEY_LEFT||(key==KEY_F4&&sh))?-1:1;
        const unsigned next=sh&&(key==KEY_UP||key==KEY_DOWN)?(key==KEY_UP?0:n-1):
            datum::PageCursor::movePaged(st->popup_sel,n,1,CATALOG_ROWS,dir).index;
        movePicker(st,int(next),int(next/CATALOG_ROWS*CATALOG_ROWS));return -1;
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
    if(controls.numbered())return -1;
    /* Direct A-Z input is local to the picker, independent of editor ALPHA. */
    char ch = mapAlphaChar(key, false);
    if (ch >= 'a' && ch <= 'z' && st->cat_query_len + 1 < (int)sizeof(st->cat_query)) {
        st->cat_query[st->cat_query_len++] = ch;
        st->cat_query[st->cat_query_len] = '\0';
        changeCatalogFilter(st);
    }
    return -1;
}

static void drawCatalogQuery(UI_Display *disp,CalcState *st,const CatalogControls &controls) {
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
    const char *input=controls.numbered()?"123":"abc";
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
    C::caption(disp,entry,ry,C::left+(numbered?20:4),C::right-8);
}

static void drawCatalogEmpty(UI_Display *disp) {
    using C=CalcDirectoryCard;
    disp->draw_text_centered(C::x+6,C::resultTop+20,C::w-12,12,UI_COL_MUTED,-1,
                            UI_TR("No matching commands","没有匹配命令"));
}

using CatalogCard=CalcDirectoryCard;
static constexpr int rowWidth=CatalogCard::right-CatalogCard::left-4;

static const char *catalogDetail(int id,CalcCatalogDetailBuffer &buffer) {
    if(id<0)return UI_TR("Name or pinyin initials (part or all)","函数名或部分首字母（如 jf）");
    return ui_language_zh ? calcCatalogDetailZh(id,buffer) : calcCatalogDetailEn(id,buffer);
}

static void paintCatalogSoft(UI_Display *d,uint8_t soft,bool help) {
    using C=CatalogControls;
    const char *labels[6]={
        help?"":UI_TR("<Cat","前类"),help?"":UI_TR("Cat>","后类"),
        (soft&C::Reset)?UI_TR("Clr","清空"):(soft&C::Info)?UI_TR("Info","说明"):"",
        (soft&C::Backwards)?UI_TR("<Page","前页"):(soft&C::Page)?UI_TR("Page","翻页"):"",
        (soft&C::Insert)?UI_TR("Insert","插入"):"",UI_TR("Back","返回")
    };
    UI_SoftBar::paint(d,labels);
}

static void paintCatalogRows(UI_Display *d,const CalcState::CatalogInk &now,
                             const CalcState::CatalogInk *past) {
    using C=CatalogCard;
    if (!now.count) {
        if(!past || past->count) {
            d->beginFrame();
            if (past)d->fillBand(C::left,C::resultTop,rowWidth,C::resultHeight,UI_COL_WHITE);
            drawCatalogEmpty(d);
            d->endFrame();
        }
        return;
    }
    if (past && !past->count) {
        // The no-results caption is not a row and may outlive a short result page.
        d->fillBand(C::left,C::resultTop,rowWidth,C::resultHeight,UI_COL_WHITE);
    }
    const bool numbered=now.mode&CatalogControls::Numbered;
    const bool sameMode=past && (past->mode&CatalogControls::Numbered)==numbered;
    bool group=false;
    for(int r=0;r<CATALOG_ROWS;++r) {
        const int id=now.ids[r],y=C::Results::at(r);
        const bool sel=r==now.focus;
        const bool same=sameMode && id==past->ids[r];
        if ((id<0 && (!past || past->ids[r]<0)) ||
            (same && sel==(r==past->focus))) {
            // Keep adjacent changed rows together, but don't submit the
            // intervening unchanged rows during jumps or partial refilters.
            if(group){d->endFrame();group=false;}
            continue;
        }
        if(!group){d->beginFrame();group=true;}
        if(id<0)d->fillBand(C::left,y,rowWidth,C::resultPitch,UI_COL_WHITE);
        else if(!same || !d->togglePickerRow(C::left,y,rowWidth,C::resultPitch,sel))
            drawCatalogRow(d,id,y,sel,numbered);
    }
    if(group)d->endFrame();
}

static void paintCatalogRail(UI_Display *d,const CalcState::CatalogInk &now,
                             const CalcState::CatalogInk *past) {
    using C=CatalogCard;
    if (past && past->count==now.count && past->first==now.first)return;
    const bool hasRail=now.count>CATALOG_ROWS;
    const bool hadRail=past && past->count>CATALOG_ROWS;
    if(!hasRail && !hadRail)return;
    d->beginFrame();
    if(hadRail)d->fillBand(UI_Display::scrollX,C::resultTop,3,C::resultHeight,UI_COL_WHITE);
    if(hasRail)d->drawListScroll(C::resultTop,C::resultHeight,now.count,CATALOG_ROWS,now.first);
    d->endFrame();
}

static void paintCatalogDetail(UI_Display *d,CalcState::CatalogInk &now,const CalcState::CatalogInk *past) {
    using C=CatalogCard;
    const int id=now.ids[now.focus],prev=past?past->ids[past->focus]:-2;
    if(id==prev){
        now.summaryWidth=past->summaryWidth;
        now.summaryWide=past->summaryWide;
        now.summaryFallback=past->summaryFallback;
        return;
    }
    CalcCatalogDetailBuffer buffer;
    const char *desc=catalogDetail(id,buffer);
    const char *text=C::summaryLabel(desc);
    const bool wide=UIFontIsLabel(text);
    const int face=wide?12:8;
    const int w=d->measure_text_px(text,face);
    now.summaryWidth=w;
    now.summaryWide=wide;
    now.summaryFallback=text!=desc;
    if(!past){UI_Chrome::descriptionBand(d,text);return;}
    // No write when different commands share the same F3 affordance.
    // Decode the old label only when equal shapes might contain equal text.
    const int oldW=past->summaryWidth;
    const bool oldWide=past->summaryWide;
    if(now.summaryFallback&&past->summaryFallback)return;
    if(w==oldW && wide==oldWide && !past->summaryFallback) {
        CalcCatalogDetailBuffer before;
        if(!strcmp(catalogDetail(prev,before),text))return;
    }
    const int y=wide?97:100,oldY=oldWide?97:100,oldFace=oldWide?12:8;
    const int top=y<oldY?y:oldY,bottom=y+face>oldY+oldFace?y+face:oldY+oldFace;
    d->beginFrame();
    d->fillBand(C::summaryX,top,w>oldW?w:oldW,bottom-top,UI_COL_ALT_ROW);
    d->draw_text_clipped(C::summaryX,y,C::summaryWidth,face,UI_COL_SECONDARY,-1,text);
    d->endFrame();
}

void paintCatalogScreen(UI_Display *d,CalcState *st,uint8_t damage) {
    using C=CatalogCard;
    using A=CatalogControls;
    auto &old=st->cat_ink;
    if(st->help_page && st->cat_match_count && st->popup_sel<st->cat_match_count){
        old.valid=false;
        d->beginFrame();
        const auto pages=C::showHelp(d,st->cat_matches[st->popup_sel],unsigned(st->help_page-1),nullptr,st->shift);
        paintCatalogSoft(d,A::Insert|(pages>1?A::Page:0),true);
        d->endFrame();
        return;
    }
    const A controls(st);
    CalcState::CatalogInk now{};
    now.count=controls.count;now.first=controls.first;now.mode=controls.mode;now.soft=controls.soft;
    const int focus=st->popup_sel-controls.first;
    now.focus=focus>=0 && focus<controls.visible?focus:0;
    for(unsigned r=0;r<CATALOG_ROWS;++r) {
        const int item=controls.slot(r);
        now.ids[r]=item>=0?st->cat_matches[item]:-1;
    }
    const bool full=!old.valid || st->toast_until_ms ||
        (damage&~(CALC_DIRTY_SOFT|CALC_DIRTY_TOP|CALC_DIRTY_QUERY|CALC_DIRTY_POPUP));
    const auto *past=full?nullptr:&old;
    const bool title=full || (damage&(CALC_DIRTY_TOP|CALC_DIRTY_QUERY)) ||
        old.mode!=now.mode || old.first!=now.first || old.count!=now.count;
    // The existing Loader has a whole-word wide-packer, but a narrow
    // window on odd three-pixel groups falls back to the scalar path.
    // A dense title+list edit thus travels as one wide update. Sparse
    // results and navigation still submit their disjoint changed bands.
    bool paired=full;
    if (!full && title) {
        const bool numbered=(old.mode^now.mode)&A::Numbered;
        int changed=0;
        for(unsigned r=0;r<CATALOG_ROWS;++r)
            changed+=old.ids[r]!=now.ids[r] || (numbered&&now.ids[r]>=0);
        paired=changed>=4 || bool(old.count)!=bool(now.count);
    }
    if(paired)d->beginFrame();
    if(title) {
        d->beginFrame();
        drawCatalogQuery(d,st,controls);
        d->endFrame();
    }
    if(full)C::detailFrame(d);
    // Zero <-> nonzero uses the paired path above: never submit a
    // deliberately blank row while clearing the old center caption.
    paintCatalogRows(d,now,past);
    paintCatalogRail(d,now,past);
    paintCatalogDetail(d,now,past);
    if(full || old.soft!=now.soft)paintCatalogSoft(d,now.soft,false);
    if(paired)d->endFrame();
    now.valid=!st->toast_until_ms;
    old=now;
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
