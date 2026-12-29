#include "FreeRTOS.h"
#include "SystemUI.h"
#include "UICore.h"
#include <cstdio>

// Shared Datum R9 raster chrome: one native implementation across calculator,
// workspaces, desktop, Python and 3D. Layout constants remain in UICore.h.

// Narrow lists dominate. Keep exact integer positioning for very large
// text files too, without paying two software 64-bit divisions per list.
static unsigned scrollRatio(unsigned scale, unsigned value, unsigned total) {
    if (value <= UINT32_MAX / 128U && scale <= 128U) return scale*value/total;
    return unsigned(uint64_t(scale)*value/total);
}
void UI_Display::draw_scrollbar(int x,int y,int h,uint32_t total,uint32_t visible,uint32_t first) {
    if (!disp_buf || h<6 || !visible || total<=visible) return;
    const unsigned last = total-visible;
    if (first>last) first=last;
    int thumb = int(scrollRatio(h,visible,total));
    if (thumb<6) thumb=6;
    int start=y+int(scrollRatio(h-thumb,first,last));
    beginFrame();
    vline_raw(x+1,y,y+h-1,UI_COL_PILL_BG);
    draw_rect(x,start,3,thumb,-1,UI_COL_MUTED);
    mark_dirty(x,y,x+2,y+h-1);
    endFrame();
}
void UI_Display::drawListScroll(int y,int height,uint32_t total,uint32_t visible,uint32_t first) {
    draw_scrollbar(scrollX,y+1,height-2,total,visible,first);
}

void UI_Chrome::browseFocus(UI_Display *d,int x,int y,int w,int h,bool selected,int base) {
    d->draw_rect(x,y,w,h,-1,selected ? UI_COL_FOCUS_BG : base);
    if (selected) d->draw_rect(x,y+2,2,h-4,-1,UI_COL_FOCUS_FG);
}

void UI_Chrome::listRow(UI_Display *d,int x,int y,int w,int h,bool selected,
                        char shortcut,const char *label,int face) {
    if(h<11||w<8)return;
    rowFocus(d,x,y,w,h,selected);
    const bool numbered=shortcut>='0'&&shortcut<='9';
    if(numbered)indexStyled(d,x+4,baseline(y,h,11),shortcut,selected);
    const int pad=numbered?20:6;
    if(label&&w>pad+3)
        d->draw_text_clipped(x+pad,baseline(y,h,face),w-pad-3,face,UI_COL_INK,-1,label);
}

void UI_Chrome::index(UI_Display *d,int x,int y,char digit) {
    d->draw_round_rect(x,y,11,11,-1,UI_COL_INDEX);
    d->draw_char_ascii(x+3,y+2,digit,8,UI_COL_INK,-1);
}

void UI_Chrome::indexStyled(UI_Display *d,int x,int y,char digit,bool active,bool quiet) {
    // The badge means an available direct action, not selection. A single
    // gray chip works on both white and focused rows; focus has its own rail.
    (void)active; (void)quiet;
    index(d,x,y,digit);
}

void UI_Chrome::gridDivider(UI_Display *d,int x,int y,int h) {
    if(h>=6)d->draw_vline(x,y+2,y+h-3,UI_COL_GROUP);
}

void UI_Chrome::topBar(UI_Display *d) {
    d->draw_rect(0,UI_TOPBAR_Y,256,UI_TOPBAR_H-1,-1,UI_COL_WHITE);
    d->draw_hline(0,255,UI_TOPBAR_Y+UI_TOPBAR_H-1,UI_COL_TOP_RULE);
}

void UI_Chrome::titleStatus(UI_Display *d,const char *identity,const char *context,int maxRight) {
    const int x=titleBegin(d,identity,maxRight);
    if(!context||!*context||maxRight-x<6)return;
    identitySplit(d,x-4);
    const int face=UIFontIsLabel(context)?12:8;
    d->draw_text_clipped(x,face==12?0:3,maxRight-x,face,UI_COL_SECONDARY,-1,context);
}

void UI_Chrome::topBadge(UI_Display *d,int x,int w,const char *s) {
    d->draw_round_rect(x,2,w,10,UI_COL_INK,UI_COL_WHITE);
    d->draw_text_raw(x+2,3,8,UI_COL_INK,-1,s);
}

void UI_Chrome::modifier(UI_Display *d,int x,bool shift) {
    d->draw_rect(x,2,16,10,-1,UI_COL_WHITE);
    if (shift) topBadge(d,x,16,"SH");
}

// One allocation-free line breaker for message cards and catalogue Info.
// Decode through the same font API that paints. Preserve each original byte
// within its glyph, including ASCII delimiters, and honor explicit newlines.
void UI_Chrome::flowText(UI_Display *d,const char *text,int face,int ink,int x,int y,int width,
                         int pitch,unsigned &row,unsigned first,unsigned count,bool centered) {
    if(!text||!*text||width<12)return;
    const bool tagged=UIFontIsLabel(text);
    const char *p=tagged?UIFontLabelStart(text):text;
    while(*p){
        char line[96];unsigned n=0;
        if(tagged)line[n++]=0x1f;
        const unsigned begin=n;
        const char *q=p,*breakAt=p;unsigned lastBreak=n;
        int used=0;
        while(*q&&*q!='\n'){
            const char *next=q;
            uint32_t cp;
#ifdef EXISTOS_UI_ZH
            if(tagged)cp=UIFontNext(next);else
#endif
            cp=uint8_t(*next++);
            const int advance=cp<128?6:12;
            if(used+advance>width||n+unsigned(next-q)>=sizeof(line))break;
            while(q<next)line[n++]=*q++;
            used+=advance;
            if(cp==' '||cp==','||cp==';'||cp==0x3001||cp==0x3002||
               cp==0xff0c||cp==0xff1b||cp==0xff1a||cp==0xff01||cp==0xff1f){lastBreak=n;breakAt=q;}
        }
        // A line break cannot eat a delimiter or half of a UTF-8 atom.
        if(*q&&*q!='\n'&&lastBreak>begin+(n-begin)/2){n=lastBreak;q=breakAt;}
        line[n]=0;
        if(d&&row>=first&&row-first<count&&n>begin){
            const int yy=y+pitch*int(row-first)+(pitch-face)/2;
            if(centered)d->draw_text_centered(x,yy,width,face,ink,-1,line);
            else d->draw_text_raw(x,yy,face,ink,-1,line);
        }
        ++row;
        if(*q=='\n')++q;
        if(q==p)break;
        p=q;
    }
}

static unsigned flowRows(const char *text,int face,int width) {
    unsigned rows=0;UI_Chrome::flowText(nullptr,text,face,0,0,0,width,face,rows,0,0);return rows;
}

// Alerts used to touch the page edges and draw only a left rail and one
// horizontal line. On the native LCD that reads as a clipped box, especially
// above the history canvas. Keep all four edges inside the band, with a modest
// outline and the familiar dark short rail reserved for the actual notice.
static void alertPaper(UI_Display *d,int y,int h) {
    d->fillBand(0,y,256,h,UI_COL_WHITE);
    d->draw_round_rect(2,y+1,252,h-2,UI_COL_MUTED,UI_COL_ALT_ROW);
    d->draw_rect(3,y+4,2,h-8,-1,UI_COL_INK);
}

void UI_Chrome::alertBand(UI_Display *d,const char *text,bool atTop) {
    if(!d||!d->hasBuffer()||!text||!*text)return;
    constexpr int width=244,pitch=13;
    const int face=atTop||UIFontIsLabel(text)?12:8;
    const unsigned rows=flowRows(text,face,width);
    const unsigned visible=rows>4?4:rows;
    if(!visible)return;
    // Keep ink away from both separators, including the first and last
    // rows of a Han glyph. Match the ordinary 18 px description tray.
    const int height=visible==1?18:int(visible)*pitch+5;
    const int y=atTop?UI_CONTENT_Y:bottom-height;
    // A transient alert owns this complete page band, not a previous
    // history, graph, formula or editor clipping rectangle.
    d->resetClip();
    d->beginFrame();
    alertPaper(d,y,height);
    unsigned row=0;
    flowText(d,text,face,UI_COL_INK,6,y+(height-int(visible)*pitch+1)/2,width,pitch,row,0,visible,atTop);
    d->endFrame();
}

void UI_Modal::drawCard(UI_Display *d,const char *title,const char *body,const char *hint) {
    if(!d||!d->hasBuffer())return;
    const int bodyFace=12,hintFace=UIFontIsLabel(hint)?12:8;
    int mx=x,my=y,mw=w,mh=h;
    unsigned bn=flowRows(body,bodyFace,mw-12),hn=flowRows(hint,hintFace,mw-12);
    if(bn>2||hn>1){
        mx=6;my=UI_CONTENT_Y;mw=244;mh=UI_CONTENT_H;
        bn=flowRows(body,bodyFace,mw-12);hn=flowRows(hint,hintFace,mw-12);
    }
    const int hintPitch=hintFace==12?13:10;
    const unsigned maxHints=unsigned((mh-17-(bn?13:0)-6)/hintPitch);
    if(hn>maxHints) hn=maxHints;
    const int hintH=hn?int(hn)*hintPitch+6:0;
    const int bodyTop=my+15,bodyBottom=my+mh-2-hintH;
    const unsigned bodyFit=bodyBottom>bodyTop?unsigned((bodyBottom-bodyTop)/13):0;
    const unsigned visible=bn<bodyFit?bn:bodyFit;
    // Modal cards own their content region; inherited direct-row clips
    // must not cut a border or the final line of the confirmation.
    d->resetClip();
    d->beginFrame();
    UI_Chrome::sheet(d,mx,my,mw,mh);
    UI_Chrome::sheetTitle(d,mx,my,mw,title);
    unsigned row=0;
    UI_Chrome::flowText(d,body,bodyFace,UI_COL_TEXT,mx+6,bodyTop+(bodyBottom-bodyTop-int(visible)*13)/2,
             mw-12,13,row,0,visible,true);
    if(hn){
        d->draw_hline(mx+6,mx+mw-7,bodyBottom,UI_COL_RULE);
        row=0;UI_Chrome::flowText(d,hint,hintFace,UI_COL_SECONDARY,mx+6,bodyBottom+3,mw-12,hintPitch,row,0,hn,true);
    }
    d->endFrame();
}

// Unified Datum R9 18px bottom dynamic description band (y=94..111):
// 1px crisp separator at y=94 + 17px recessed tray (y=95..111), Han12 at y=97
// (3px top & 3px bottom breathing room, zero clipping), Ascii8 at y=100.
void UI_Chrome::descriptionBand(UI_Display *d,const char *left,const char *right,bool alert) {
    if(alert&&left&&*left&&(!right||!*right)){alertBand(d,left,false);return;}
    if(alert){
        d->resetClip();d->beginFrame();
        alertPaper(d,descriptionRule,bottom-descriptionRule);
    } else {
        d->draw_hline(0,255,descriptionRule,UI_COL_BORDER);
        d->draw_rect(0,descriptionY,256,bottom-descriptionY,-1,UI_COL_ALT_ROW);
    }
    int rightRoom=0;
    if(right && *right) {
#ifdef EXISTOS_UI_ZH
        const bool rWide=UIFontIsLabel(right);
#else
        const bool rWide=false;
#endif
        const int rFace=rWide ? 12 : 8;
        int rw=d->measure_text_px(right,rFace);
        if(rw>116)rw=116;
        d->draw_text_clipped(250-rw,rWide ? 97 : 100,rw,rFace,
                             alert ? UI_COL_INK : UI_COL_SECONDARY,-1,right);
        rightRoom=rw+6;
    }
    if(left && *left) {
#ifdef EXISTOS_UI_ZH
        const bool lWide=UIFontIsLabel(left);
#else
        const bool lWide=false;
#endif
        const int lFace=lWide ? 12 : 8;
        const int maxW=244-rightRoom;
        if(maxW>6) {
            const uint8_t fg=alert ? UI_COL_INK : (rightRoom ? UI_COL_INK : UI_COL_SECONDARY);
            d->draw_text_clipped(6,lWide ? 97 : 100,maxW,lFace,fg,-1,left);
        }
    }
    if(alert)d->endFrame();
}

// Unified Datum R9 rounded input field (retiring raw black rectangular boxes).
// style: 0=Idle (ALT_ROW/GROUP), 1=Edit (WHITE/MUTED + 2px INK rail),
//        2=Replace (FOCUS_BG/MUTED + 2px INK rail).
void UI_Chrome::inputField(UI_Display *d,int x,int y,int w,int h,uint8_t style) {
    if(w<4||h<4)return;
    const bool focused=style!=0;
    const uint8_t border=focused ? UI_COL_MUTED : UI_COL_GROUP;
    const uint8_t fill=style==2 ? UI_COL_FOCUS_BG : (style==1 ? UI_COL_WHITE : UI_COL_ALT_ROW);
    d->draw_round_rect(x,y,w,h,border,fill);
    if(focused && h>=8)
        d->draw_rect(x+1,y+2,2,h-4,-1,UI_COL_INK);
}

// Top-right uniform "1/2" page pill placed immediately before the status cluster.
// Returns the updated maxRight to pass to titleStatus() so text never overlaps.
int UI_Chrome::pagePill(UI_Display *d,unsigned page1,unsigned totalPages,int maxRight) {
    if(totalPages<=1 || maxRight<30)return maxRight;
    char buf[12];
    const int n=snprintf(buf,sizeof(buf),"%u/%u",page1,totalPages);
    if(n<=0)return maxRight;
    const int pw=n*6+6;
    const int px=maxRight-pw;
    if(px<margin+24)return maxRight;
    d->draw_round_rect(px,2,pw,10,-1,UI_COL_ALT_ROW);
    d->draw_text_raw(px+3,3,8,UI_COL_SECONDARY,-1,buf);
    return px-4;
}

void UI_Chrome::sheetTitle(UI_Display *d,int x,int y,int w,const char *label,const char *end) {
    const int room=w-12;
    if (room<=0) return;
    int endW=0;
    if (end && *end) {
        endW=d->measure_text_px(end,12);
        if (endW>room/2) endW=room/2;
    }
    if (label && *label)
        d->draw_text_clipped(x+6,y+1,room-(endW ? endW+6 : 0),12,UI_COL_INK,-1,label);
    if (endW) d->draw_text_clipped(x+w-6-endW,y+1,endW,12,UI_COL_HELP,-1,end);
}

constexpr uint16_t UI_SoftBar::edges[count+1];

void UI_SoftBar::label(UI_Display *d,int i,const char *s,bool active) {
    if (!s || !*s) return;
    d->draw_text_centered(left(i)+1,labelY,labelWidth(i),labelFace,
                          active ? UI_COL_WHITE : UI_COL_TEXT,-1,s);
}

void UI_SoftBar::paint(UI_Display *d,const char *const labels[count],int /*current*/,
                       bool /*shift*/,bool firstOnly,int pressed) {
    const int n=firstOnly ? 1 : count;
    d->beginFrame();
    d->draw_rect(0,line+1,left(n),bottom-line,-1,UI_COL_KEYBAR);
    // Softkeys are actions; selection belongs to the page, not a rail.
    d->draw_hline(0,left(n)-1,line,UI_COL_BORDER);
    for (int i=0; i<n; ++i) {
        const bool on=i==pressed && labels[i] && *labels[i];
        const int last=left(i+1)-1;
        if (on) d->draw_box(left(i),line,last,bottom,-1,UI_COL_ACTION);
        else if (i+1<n && i+1!=pressed &&
                 labels[i] && *labels[i] && labels[i+1] && *labels[i+1])
            d->draw_vline(left(i+1),line+2,bottom-2,UI_COL_BORDER);
        label(d,i,labels[i],on);
    }
    d->endFrame();
}

// Option A Top-Bar VIEWS Segmented Capsule (14px height: y=0..13), non-inverted:
//  - Preserves app identity prefix ("数据 |", "概率 |", etc.) when width allows.
//  - Unfocused active tab: PILL_BG (204) fill + BORDER (170) sides + crisp 1px
//    INK (17) underline strictly on y=13 (1px below Han12 ink y=1..11!).
//  - Focused active tab: ALT_ROW (238) / BORDER (170) outer track + crisp WHITE
//    (255) active tab with 1px INK (17) rounded border + 2px bottom INK bar
//    (y=12..13) + crisp WHITE/INK [VIEWS] keycap (zero heavy black slab!).
int UI_Chrome::segmentedHeader(UI_Display *d,const char *identity,const char *const *names,
                                unsigned count,unsigned active,bool focus,int maxRight) {
    if(!count||count>4)return margin;
    int widths[4]{}, total=0;
    for(unsigned i=0;i<count;++i){ widths[i]=d->measure_text_px(names[i],12);total+=widths[i]; }
    const int idW=(identity && *identity) ? d->measure_text_px(identity,12) : 0;
    constexpr int cueW=36; // "VIEWS" (5*6=30) + 6px keycap padding
    bool showId=idW>0;
    int idBlock=showId ? (idW+8) : 0;
    int pad=8;
    const int avail=maxRight-margin-total;
    if(idBlock+int(count)*pad+4+cueW>avail) pad=6;
    if(idBlock+int(count)*pad+4+cueW>avail) pad=4;
    if(idBlock+int(count)*pad+4+cueW>avail && showId) {
        showId=false; idBlock=0; pad=6;
        if(int(count)*pad+4+cueW>avail) pad=4;
    }
    if(idBlock+int(count)*pad>avail) pad=2;
    if(idBlock+int(count)*pad>avail) return maxRight;

    int x=margin;
    if(showId) {
        d->draw_text_raw(x,0,12,UI_COL_INK,-1,identity);
        x+=idW+3;
        identitySplit(d,x);
        x+=5;
    }

    int rx[4]{}, rw[4]{};
    int tx=x;
    for(unsigned i=0;i<count;++i) {
        rx[i]=tx;
        rw[i]=widths[i]+pad;
        tx+=rw[i];
    }

    if(focus) d->draw_round_rect(x,0,tx-x,13,UI_COL_BORDER,UI_COL_ALT_ROW);

    for(unsigned i=0;i<count;++i) {
        const bool isAct=(i==active);
        if(isAct) {
            if(focus) {
                d->draw_round_rect(rx[i],0,rw[i],13,UI_COL_INK,UI_COL_WHITE);
                if(rw[i]>=4) {
                    d->draw_hline(rx[i]+1,rx[i]+rw[i]-2,12,UI_COL_INK);
                    d->draw_hline(rx[i]+1,rx[i]+rw[i]-2,13,UI_COL_INK);
                }
                d->draw_text_raw(rx[i]+(rw[i]-widths[i])/2,0,12,UI_COL_INK,-1,names[i]);
            } else {
                d->draw_round_rect(rx[i],0,rw[i],13,-1,UI_COL_PILL_BG);
                if(rw[i]>=4) {
                    d->draw_vline(rx[i],1,11,UI_COL_BORDER);
                    d->draw_vline(rx[i]+rw[i]-1,1,11,UI_COL_BORDER);
                    d->draw_hline(rx[i]+1,rx[i]+rw[i]-2,13,UI_COL_INK);
                }
                d->draw_text_raw(rx[i]+(rw[i]-widths[i])/2,0,12,UI_COL_INK,-1,names[i]);
            }
        } else {
            if(i>0 && (i-1)!=active) d->draw_vline(rx[i],3,9,UI_COL_GROUP);
            d->draw_text_raw(rx[i]+(rw[i]-widths[i])/2,0,12,focus ? UI_COL_INK : UI_COL_SECONDARY,-1,names[i]);
        }
    }

    // Tactile miniature [VIEWS] keycap cue right next to the tabs.
    const int cx=tx+4;
    if(cx+cueW<=maxRight) {
        if(focus) {
            d->draw_round_rect(cx,2,cueW,10,UI_COL_INK,UI_COL_WHITE);
            d->draw_text_raw(cx+3,3,8,UI_COL_INK,-1,"VIEWS");
        } else {
            d->draw_round_rect(cx,2,cueW,10,UI_COL_BORDER,UI_COL_ALT_ROW);
            d->draw_text_raw(cx+3,3,8,UI_COL_SECONDARY,-1,"VIEWS");
        }
    }
    return (cx+cueW<=maxRight ? cx+cueW : tx)+4;
}

void UI_Chrome::segmentedHeader(UI_Display *d,const char *const *names,unsigned count,
                                unsigned active,bool focus,int maxRight) {
    segmentedHeader(d,nullptr,names,count,active,focus,maxRight);
}
