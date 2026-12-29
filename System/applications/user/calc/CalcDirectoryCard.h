#pragma once
#include "../../../graphics/UILang.h"
#include "UICore.h"
#include "CalcCatalog.h"

// Datum shell for Calc command pickers. Half-open geometry, bounded by
// the top bar and softkeys. List rows leave enough space for the Han face.
struct CalcDirectoryCard {
    static constexpr int x=6,y=UI_CONTENT_Y,w=244,h=UI_CONTENT_H,left=4,right=252;
    // Five complete result rows and a context line; no inner window, title or
    // focus geometry is inherited from unrelated modal input forms.
    using Results=UI_Chrome::MenuRows;
    static constexpr int resultRows=Results::count,resultPitch=Results::pitch;
    static constexpr int resultTop=Results::top,resultHeight=Results::end-resultTop;
    static_assert(resultTop==UI_CONTENT_Y && Results::end==UI_Chrome::descriptionRule && resultRows==5);
    static void detailFrame(UI_Display *d,bool paperReady=false) {
        if(!paperReady)d->fillBand(0,UI_CONTENT_Y,256,UI_CONTENT_H,UI_COL_WHITE);
    }
    // Query and page belong to the system's single title band, not an
    // extra 14px header inside the five-result content area.
    static void resultTitle(UI_Display *d,const char *label,const char *end="") {
        UI_Chrome::topBar(d);
        UI_Chrome::titleStatus(d,label,end);
    }
    // Never crop the end of a command explanation: the separate Info page
    // remains lossless. The separator and its paper belong to the same frame.
    static constexpr int summaryX=6,summaryWidth=244;
    static const char *summaryLabel(const char *text,const char *more=nullptr) {
        if(text && UI_Display::measure_text_px(text,UIFontIsLabel(text)?12:8)>summaryWidth)
            return more?more:UI_TR("F3: full explanation","F3 查看完整说明");
        return text;
    }
    static void summary(UI_Display *d,const char *text,const char *more=nullptr) {
        UI_Chrome::descriptionBand(d,summaryLabel(text,more));
    }
    // The primary command always has priority over any secondary caption.
    // Never render a substring or an ellipsis of a semantic explanation.
    static void caption(UI_Display *d,int id,int y,int begin,int end,const char *overrideRecipe=nullptr){
        const auto *e=calcCatalogGet(id);if(!e)return;
        CalcCatalogRecipeBuffer recipeStorage;CalcCatalogDetailBuffer shortStorage;
        const char *recipe=overrideRecipe?overrideRecipe:((e->flags&CAT_FLAG_FORMULA)?e->name:calcCatalogRecipe(id,recipeStorage));
        int rw=d->measure_text_px(recipe,8);
        if(rw>end-begin){recipe=e->name;rw=d->measure_text_px(recipe,8);}
        if(rw>end-begin)return; // all shipped complete names are narrower
        d->draw_text_raw(begin,textAt(y,8),8,UI_COL_INK,-1,recipe);
        const char *hint=calcCatalogShort(id,ui_language_zh,shortStorage);
        const int face=ui_language_zh?12:8,hw=d->measure_text_px(hint,face);
        if(*hint&&hw<=end-begin-rw-5)
            d->draw_text_raw(end-hw,textAt(y,face),face,UI_COL_HELP,-1,hint);
    }

    // Full detail is a small page model, independent of the search state.
    // UTF-8 glyph boundaries, never byte slices in the middle of Han text.
    static void helpWrap(UI_Display *d,const char *text,int face,int ink,unsigned &row,unsigned page){
        UI_Chrome::flowText(d,text,face,ink,8,resultTop,240,resultPitch,row,
                            page*resultRows,resultRows);
    }
    // Visual placeholders only. The actual insert action still uses the
    // original catalogue bytes and its original cursor-back distance.
    static bool markInputs(CalcCatalogRecipeBuffer &s, int back) {
        if (!back) return false;
        unsigned n=strlen(s), extra=0;
        auto empty=[](char a,char b){
            return (a=='(' || a==',' || a=='[' || a=='=') && (b==',' || b==')' || b==']');
        };
        for(unsigned i=1;i<n;++i)extra+=empty(s[i-1],s[i]);
        if (!extra || n+extra>=sizeof s) return false;
        unsigned dst=n+extra;
        s[dst]=0;
        while(n) {
            char ch=s[--n];
            s[--dst]=ch;
            if(n && empty(s[n-1],ch)) s[--dst]='?';
        }
        return true;
    }
    static unsigned helpRows(UI_Display *d,int id,unsigned page,const char *recipe=nullptr) {
        const auto *e=calcCatalogGet(id);if(!e)return 0;
        CalcCatalogDetailBuffer buffer;unsigned row=0;
        const bool zh=ui_language_zh;
        const char *hint=calcCatalogShort(id,zh,buffer);CalcCatalogRecipeBuffer storage;
        helpWrap(d,hint,12,UI_COL_TEXT,row,page);
        if(!recipe) recipe=calcCatalogRecipe(id,storage);
        const bool slots=recipe==storage && markInputs(storage,e->cursor_back);
        const unsigned first=page*resultRows;
        if(d) {
            unsigned finish=row;
            helpWrap(nullptr,recipe,12,UI_COL_INK,finish,page);
            const unsigned lo=row>first?row:first;
            const unsigned hi=finish<first+resultRows?finish:first+resultRows;
            if(hi>lo)d->fillBand(4,Results::at(lo-first),248,(hi-lo)*resultPitch,UI_COL_ALT_ROW);
        }
        helpWrap(d,recipe,12,UI_COL_INK,row,page);
        const char *desc=zh?calcCatalogDetailZh(id,buffer):calcCatalogDetailEn(id,buffer);
        helpWrap(d,desc,12,UI_COL_TEXT,row,page);
        if(d && slots) UI_Chrome::descriptionBand(d,UI_TR("? = input slot","? 表示待填参数"));
        return row;
    }
    static unsigned helpPages(int id,const char *recipe=nullptr) {
        const unsigned n=helpRows(nullptr,id,0,recipe);
        return n?(n+resultRows-1)/resultRows:1;
    }
    static void helpTitle(UI_Display *d,int id,unsigned page,unsigned pages=0,bool shift=false) {
        const auto *e=calcCatalogGet(id);if(!e)return;
        if(!pages)pages=helpPages(id);
        UI_Chrome::topBar(d);
        const int maxRight=UI_Chrome::pagePill(d,page+1,pages,shift?227:251);
        if(shift)UI_Chrome::modifier(d,235,true);
        char context[64];snprintf(context,sizeof(context),UI_TR("Info %s","说明 %s"),e->name);
        const int room=maxRight-UI_Chrome::margin-31;
        UI_Chrome::titleStatus(d,"MATH",d->measure_text_px(context,UIFontIsLabel(context)?12:8)<=room?context:e->name,maxRight);
    }
    static unsigned showHelp(UI_Display *d,int id,unsigned page,const char *recipe=nullptr,bool shift=false) {
        d->fillBand(0,UI_CONTENT_Y,256,UI_CONTENT_H,UI_COL_WHITE);
        const unsigned rows=helpRows(d,id,page,recipe);
        const unsigned pages=rows?(rows+resultRows-1)/resultRows:1;
        helpTitle(d,id,page,pages,shift);return pages;
    }
    static constexpr int textAt(int at,int face) { return at+(resultPitch-face)/2; }
    static void resultFocus(UI_Display *d,int at,bool selected) {
        UI_Chrome::rowFocus(d,left,at,right-left-4,resultPitch,selected);
    }

};
