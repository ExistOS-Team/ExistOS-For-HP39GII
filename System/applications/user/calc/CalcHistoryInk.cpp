#include "CalcInternal.h"
#include "CalcPaintInternal.h"
#include "CalcEquation.h"
#include "../workbench/InputAssist.h"
#include "CalcEditorActions.h"
#include "CalcNaturalTokens.h"
#include "CalcLinearMath.h"
#include "CalcHistoryCodec.h"
#include "CalcResultRows.h"
#include "CalcOptional.h"
#include "CalcConstantTokens.h"
#include "CalcDirectoryCard.h"
#include "CalcPickerUi.h"

namespace calc_internal {
static inline EditorMarks editorRange(const CalcEditor *ed,int width) {
    const int a=int(ed->wrap)-1-ed->scroll, b=ed->cursor-ed->scroll;
    const int l=a<b ? a : b, r=a<b ? b : a;
    return {int8_t(l<0 ? 0 : l),int8_t(r>width ? width : r)};
}

static CALC_DRAW_FAST EditorMarks editorMarks(CalcEditor *ed,int width) {
    const int at=editorAdjacent(ed);
    if (at<0) return {-1,-1};
    const int other=editorPartner(ed,at);
    if (other==-2) return {-1,-1};
    auto col=[&](int n) -> int8_t {
        const int x=n-ed->scroll;
        return x>=0 && x<width ? x : -1;
    };
    const int8_t mate=other<0 ? -2 : other<ed->scroll ? -3 :
                      other>=ed->scroll+width ? -4 : col(other);
    return {col(at),mate};
}


static inline uint8_t editorCell(const CalcEditor *ed,int at) {
    const uint8_t ch=ed->buf[at];
    if (ch<32 || ch>126) return ' '; // unrenderable bytes are blank, not previews
    return ed->generated.has(at) ? ch|128 : ch;
}

// Glyph substitution never writes the source, clipboard or history.
static_assert(CalcPi==UI_Display::MathPi && CalcInfinity==UI_Display::MathInfinity,
              "renderer and editor constant IDs");
static inline bool calcEditorGlyph(uint8_t cell) {
    return cell>0 && cell<=ui_math_ink::MATH_SYM_COUNT;
}
struct CalcSymbolScan {
    const char *s;
    int pos=0;
    CalcLinearMath::Literal literal;

    uint8_t next(int &count) {
        const uint8_t c=s[pos];
        count=1;
        uint8_t ch=c<32 ? ' ' : c;
        const bool quoted=literal.take(s+pos);
        const auto token=quoted ? CalcLinearMath::unicodeAt(s,pos) : CalcLinearMath::at(s,pos);
        if (CalcLinearMath::math(token)) {
            count=token.bytes;
            ch=token.symbol+1;
        }
        pos+=count;
        return ch;
    }
};
static bool calcHasDisplaySymbols(const char *s) {
    // Skip the expensive lexical work entirely for plain digits, brackets
    // or arithmetic which has no display substitution.
    // One pass over short ASCII drafts, instead of libc strpbrk's nested
    // accept-set scan on every repaint. Full token/quoted semantics below.
    static constexpr uint8_t leads[32]={0,0,0,0,2,36,0,80,16,0,0,0,150,178,25,0,0,0,0,0,0,0,0,0,12,0,0,0,4,0,0,0};
    const unsigned char *q=reinterpret_cast<const unsigned char *>(s);
    for (;;++q) {
        const unsigned c=*q;
        if (!c) return false;
        if (leads[c>>3] & (1U<<(c&7))) break;
    }
    CalcSymbolScan scan{s};
    while (s[scan.pos]) {
        int n;
        if (calcEditorGlyph(scan.next(n))) return true;
    }
    return false;
}

static constexpr uint8_t CalcGlyphTail=31;
static_assert(CalcGlyphTail>ui_math_ink::MATH_SYM_COUNT,"collapsed glyph tail must be distinct");
static inline int calcGlyphWidth(uint8_t glyph) {
    return glyph==UI_Display::MathInfinity ? ui_math_ink::InfinityWidth : ui_math_ink::Width;
}
static void calcEditorSymbols(const CalcEditor *ed,int count,uint8_t *cell) {
    CalcSymbolScan scan{ed->buf};
    const int start=ed->scroll, end=start+count, cols=ui_math_ink::Width;
    int pixels=0;
    while (scan.pos<end) {
        const int at=scan.pos;
        int n;
        const uint8_t glyph=scan.next(n);
        if (!calcEditorGlyph(glyph)) {
            if (at>=start) pixels+=cols;
            continue;
        }
        // Atomic even at either raw byte viewport edge. Only mark tails
        // inside the viewport, and never paint a glyph into the padding
        // reserved for the insertion bar or past the editor's clip edge.
        for (int i=at<start ? start : at;i<end && i<at+n;++i)
            cell[i-start]=CalcGlyphTail;
        if (at<start) continue;
        const int advance=calcGlyphWidth(glyph);
        if (pixels+advance<=count*cols) {
            cell[at-start]=glyph;
            pixels+=advance;
        } else {
            cell[at-start]=' ';
            pixels+=cols;
        }
    }
}
static inline int calcDisplayAdvance(CalcSymbolScan &scan) {
    int n;
    const uint8_t glyph=scan.next(n);
    return calcEditorGlyph(glyph) ? calcGlyphWidth(glyph) : ui_math_ink::Width;
}
static int calcDisplayWidth(CalcSymbolScan scan) {
    int pixels=0;
    while (scan.s[scan.pos]) pixels+=calcDisplayAdvance(scan);
    return pixels;
}
struct CalcTextFit { int pixels, pan; };
static CalcTextFit calcFitSymbols(const char *s,int width,int prefix=0) {
    CalcSymbolScan scan{s};
    const int pixels=prefix*ui_math_ink::Width+calcDisplayWidth(scan);
    int rest=pixels, pan=0;
    while (rest>width && pan<prefix) { rest-=ui_math_ink::Width; ++pan; }
    while (rest>width && s[scan.pos]) { rest-=calcDisplayAdvance(scan); ++pan; }
    return {pixels,pan};
}

// Unlike the editor, static history pans by painted columns. Never
// enter the middle of a constant's ASCII spelling on a history scroll.
void calcTextSymbols(UI_Display *d,int x,int y,int width,int size,
                            int fg,const char *s,int start,int knownPixels) {
    if (knownPixels<0 && !calcHasDisplaySymbols(s)) {
        d->draw_text_clipped(x,y,width,size,fg,-1,s+start);
        return;
    }
    const int cols=ui_math_ink::Width;
    CalcSymbolScan scan{s};
    int skipped=0;
    while (start>0 && s[scan.pos]) { skipped+=calcDisplayAdvance(scan); --start; }
    const bool truncated=width>=3*cols && (knownPixels>=0 ? knownPixels-skipped : calcDisplayWidth(scan))>width;
    const int end=x+width-(truncated ? 3*cols : 0);
    // Buffer at most one LCD row of ordinary letters, then use the
    // packed text renderer for that run instead of one call per glyph.
    char ascii[LCD_PIX_W/ui_math_ink::Width+1];
    int run=0;
    auto flush=[&] {
        if (!run) return;
        ascii[run]='\0';
        d->draw_text_raw(x-run*cols,y,size,fg,-1,ascii);
        run=0;
    };
    d->beginFrame();
    while (s[scan.pos] && x+cols<=end) {
        int n;
        const uint8_t ch=scan.next(n);
        const bool math=calcEditorGlyph(ch);
        const int advance=math ? calcGlyphWidth(ch) : cols;
        if (x+advance>end) break;
        if (!math && ch>=32 && ch<=126) {
            ascii[run++]=ch;
            x+=cols;
            if (run==int(sizeof(ascii))-1) flush();
            continue;
        }
        flush();
        if (math) {
            const bool small=size==8;
            d->draw_math_glyph(x,y+(small ? 0 : 1),ui_math_ink::face(ch-1,small),
                               advance,small ? 8 : 10,fg);
        }
        x+=advance;
    }
    flush();
    if (truncated) d->draw_text_raw(end,y,size,fg,-1,"...");
    d->endFrame();
}

// Editor and retained-history drawing; rendering caches remain on the sole CalcState.
static inline int editorHints(const CalcEditor *ed,int width,EditorMarks m) {
    return (ed->scroll>0 ? 1 : 0) | (ed->len-ed->scroll>width ? 2 : 0) |
           (m.second==-3 ? 4 : m.second==-4 ? 8 : 0);
}
static void editorSide(UI_Display *d,int x,int y,int hints,int side) {
    const bool active=hints&(side<<2);
    d->draw_vline(x,y+2,y+9,active ? UI_COL_INK : hints&side ? UI_COL_MUTED : UI_COL_WHITE);
    const int q=x+(side==1 ? 1 : -1);
    d->draw_vline(q,y+2,y+9,active ? UI_COL_INK : UI_COL_WHITE);
    if (active) {
        d->draw_vline(x,y+2,y+3,UI_COL_WHITE);
        d->draw_vline(x,y+8,y+9,UI_COL_WHITE);
    }
}

// 1px insertion bar + a clear 1px gap. The gap survives blinking so
// neither the minus sign nor the decimal moves, and only 10 LCD pixels
// need to be sent on a blink. Reuse the spare high bit of the hint mask.
static constexpr int EditorBar=0x10;
static inline int editorStyle(EditorMarks m,int i,bool range) {
    if (!range) return m.style(i);
    if (i<m.first || i>=m.second) return 0;
    return 4; // continuous Wrap highlight with no corner strokes
}


struct EditorProjection {
    uint8_t glyph[CALC_ED_VIS_CHARS], mark[CALC_ED_VIS_CHARS];
    int count=0, caret=-1, pixels=0;

    EditorProjection(const uint8_t *source,int len,int at,EditorMarks marks,bool range) {
        for (int i=0;i<len;++i) {
            if (i==at) caret=pixels;
            if (source[i]==CalcGlyphTail) continue;
            glyph[count]=source[i];
            mark[count++]=editorStyle(marks,i,range);
            pixels+=calcGlyphWidth(source[i]);
        }
        if (at==len) caret=pixels;
    }
};

// Compare visual columns, not source offsets, because pi and infinity
// hide multiple ASCII bytes and infinity is one pixel wider.
static __attribute__((noinline)) bool paintCompactEditor(UI_Display *d,CalcEditor *ed,
                    EditorInk &ink,int x,int y,int count,int caret,
                    EditorMarks marks,bool range,bool oldRange,int hints,bool symbols) {
    const bool rebuild=ed->changed_from!=255 || ed->scroll!=ink.offset ||
                       count!=ink.count || symbols!=ink.symbols;
    if (!rebuild && !(marks!=ink.marks) && range==oldRange &&
        caret>=0 && ink.caret>=0 && caret<=count && ink.caret<=count) {
        // Only the cells between the two insertion bars move. Walk the
        // cached source-to-ink projection once; don't rebuild two complete
        // visual rows to advance one column or blink a stationary caret.
        const int lo=caret<ink.caret ? caret : ink.caret;
        const int hi=caret>ink.caret ? caret : ink.caret;
        int px=0;
        for (int i=0;i<lo;++i)
            if (ink.cells[i]!=CalcGlyphTail) px+=calcGlyphWidth(ink.cells[i]);
        int newBar=px;
        for (int i=lo;i<hi;++i) {
            const uint8_t cell=ink.cells[i];
            if (cell==CalcGlyphTail) continue;
            const int style=editorStyle(marks,i,range)|(calcEditorGlyph(cell) ? UI_Display::MathCell : 0);
            if (!d->drawEditorCell(x+px+(i>=caret ? 2 : 0),y,cell&127,false,style,cell&128)) return false;
            px+=calcGlyphWidth(cell);
        }
        if (caret==hi) newBar=px;
        if (caret!=ink.caret) d->draw_rect(x+newBar,y,2,12,-1,UI_COL_WHITE);
        if (caret!=ink.caret || ((ink.hints^hints)&EditorBar))
            d->draw_vline(x+newBar,y+1,y+10,(hints&EditorBar) ? UI_COL_INK : UI_COL_WHITE);
        return true;
    }
    const EditorProjection old(ink.cells,ink.count,ink.caret,ink.marks,oldRange);
    uint8_t rendered[CALC_ED_VIS_CHARS];
    if (rebuild) {
        for (int i=0;i<count;++i) rendered[i]=editorCell(ed,ed->scroll+i);
        if (symbols) calcEditorSymbols(ed,count,rendered);
    }
    // Movement and blinking change glyph positions/styles, not tokenization.
    const EditorProjection next(rebuild ? rendered : ink.cells,count,caret,marks,range);
    int oldX=0, nextX=0;
    for (int i=0;i<next.count;++i) {
        const uint8_t cell=next.glyph[i];
        const int mark=next.mark[i];
        const int col=nextX+(nextX>=next.caret ? 2 : 0);
        const bool same=i<old.count && cell==old.glyph[i] && mark==old.mark[i] &&
                        col==oldX+(oldX>=old.caret ? 2 : 0);
        if (i<old.count) oldX+=calcGlyphWidth(old.glyph[i]);
        nextX+=calcGlyphWidth(cell);
        if (same) continue;
        const int style=calcEditorGlyph(cell) ? mark|UI_Display::MathCell : mark;
        if (!d->drawEditorCell(x+col,y,cell&127,false,style,cell&128)) return false;
    }
    if (old.pixels>next.pixels)
        d->fillBand(x+next.pixels+2,y,old.pixels-next.pixels,12,UI_COL_WHITE);
    const int bar=x+next.caret;
    if (old.caret!=next.caret) d->draw_rect(bar,y,2,12,-1,UI_COL_WHITE);
    if (old.caret!=next.caret || ((ink.hints^hints)&EditorBar))
        d->draw_vline(bar,y+1,y+10,(hints&EditorBar) ? UI_COL_INK : UI_COL_WHITE);
    if (rebuild) memcpy(ink.cells,rendered,count);
    return true;
}

// A clean editor keeps its border, margins and unmodified cells. Redraw
// conservatively on any change of focus or view. A caret one past the last
// visible column uses two pixels of padding, not a 41st glyph.
template<bool wrap>
CALC_DRAW_FAST bool paintEditorDelta(UI_Display *d, CalcEditor *ed,
                                          EditorInk &ink, int width, bool visible) {
    if ((ink.width & (wrap ? 127 : 255)) != width) return false;
    const bool symb = width == SYMB_VIS;
    const int x = symb ? 60 : CALC_ED_TEXT_X, y = symb ? GRAPH_EDITOR_Y+3 : CALC_ED_TEXT_Y;
    const int count = ed->len-ed->scroll < width ? ed->len-ed->scroll : width;
    const int caret = ed->cursor-ed->scroll;
    const bool oldRange=wrap && (ink.width&128), range=wrap && ed->wrap;
    const EditorMarks marks=range ? editorRange(ed,width) : editorMarks(ed,width);
    const bool highlights=marks!=ink.marks || range!=oldRange;
    const int hints=editorHints(ed,width,marks)|(visible ? EditorBar : 0);
    if ((hints^ink.hints)&5) {
        editorSide(d,symb ? 58 : CALC_ED_BOX_X+2,y,hints,1);
        // The left marker shares one column with the focused field rail.
        // A disappearing scroll/wrap marker must restore its base pixels.
        if(!symb && !(hints&5))d->draw_vline(CALC_ED_BOX_X+2,y+2,y+9,UI_COL_INK);
    }
    if ((hints^ink.hints)&10) editorSide(d,symb ? 243 : CALC_ED_BOX_X+CALC_ED_BOX_W-3,y,hints,2);
    const bool symbols=ed->changed_from==255 ? ink.symbols : calcHasDisplaySymbols(ed->buf);
    if (symbols || ink.symbols) {
        if (!paintCompactEditor(d,ed,ink,x,y,count,caret,marks,range,oldRange,hints,symbols))
            return false;
        ink.symbols=symbols;
        ink.marks=marks;
        if (wrap) ink.width=width|(range ? 128 : 0);
        ink.offset=ed->scroll;
        ed->changed_from=255;
        ink.count=count;
        ink.caret=caret;
        ink.hints=hints;
        return true;
    }
    int n = count>ink.count ? count : ink.count;
    // Text edits damage a suffix; pure cursor moves usually change two
    // cells. A viewport shift can change the entire row. Preserve the
    // unchanged opening bracket when its other end advances.
    int first=ink.offset==ed->scroll ? ed->changed_from-ed->scroll : 0;
    if (first<0) first=0;
    int last=first<n ? n : 0;
    auto include=[&](int i) {
        if (i<0 || i>=n) return;
        if (i<first) first=i;
        if (i>=last) last=i+1;
    };
    if (ink.caret!=caret) {
        include(ink.caret); include(caret);
        if (ink.caret==n || caret==n) last=n;
    }
    // The selection endpoints can both lie outside the viewport. Compare
    // the visible styles, not just the two endpoints. Keep the regular
    // typing path specialized for individual bracket highlights.
    if (wrap && highlights) { first=0; last=n; }
    else if (highlights) {
        const auto changed=[&](int i) {
            if (i>=0 && marks.style(i)!=ink.marks.style(i)) include(i);
        };
        changed(marks.first); changed(marks.second);
        changed(ink.marks.first); changed(ink.marks.second);
    }
    for (int i=first;i<last;++i) {
        const uint8_t cell=i<count ? editorCell(ed,ed->scroll+i) : ' ';
        const uint8_t previous=i<ink.count ? ink.cells[i] : ' ';
        ink.cells[i]=cell;
        if (previous==cell && (i>=ink.caret)==(i>=caret) &&
            (!highlights || editorStyle(marks,i,range)==editorStyle(ink.marks,i,oldRange))) continue;
        const int col=x+6*i+(i>=caret ? 2 : 0);
        if (!d->drawEditorCell(col,y,cell&127,false,editorStyle(marks,i,range),cell&128)) return false;
    }
    const int bar=x+caret*6;
    if (ink.caret!=caret) d->draw_rect(bar,y,2,12,-1,UI_COL_WHITE);
    if (ink.caret!=caret || ((ink.hints^hints)&EditorBar))
        d->draw_vline(bar,y+1,y+10,visible ? UI_COL_INK : UI_COL_WHITE);
    ink.marks = marks;
    if (wrap) ink.width=width|(range ? 128 : 0);
    ink.offset=ed->scroll;
    ed->changed_from=255;
    ink.count = count;
    ink.caret = caret;
    ink.hints = hints;
    return true;
}

void drawEditorBox(UI_Display *disp, CalcEditor *ed, EditorInk &ink,
                          int box_x, int box_y, int box_w, int box_h,
                          int text_x, int text_y, int vis_chars,
                          bool focused, bool cursor_vis, int paper) {
    if(paper==UI_COL_WHITE)
        UI_Chrome::inputField(disp,box_x,box_y,box_w,box_h,focused ? 1 : 0);
    else
        disp->draw_rect(box_x,box_y,box_w,box_h,-1,paper);

    disp->setClip(box_x + 2, box_y + 1, box_x + box_w - 3, box_y + box_h - 2);

    int x = text_x;
    int end_idx = ed->scroll + vis_chars;
    if (end_idx > ed->len) end_idx = ed->len;
    const bool range=focused && ed->wrap;
    ink.marks=range ? editorRange(ed,vis_chars) :
              focused ? editorMarks(ed,vis_chars) : EditorMarks{-1,-1};
    ink.hints=editorHints(ed,vis_chars,ink.marks)|(focused && cursor_vis ? EditorBar : 0);
    if (ink.hints&1) editorSide(disp,box_x+2,text_y,ink.hints,1);
    if (ink.hints&2) editorSide(disp,box_x+box_w-3,text_y,ink.hints,2);
    ink.symbols=calcHasDisplaySymbols(ed->buf);
    for (int i=ed->scroll;i<end_idx;++i) ink.cells[i-ed->scroll]=editorCell(ed,i);
    if (ink.symbols) calcEditorSymbols(ed,end_idx-ed->scroll,ink.cells);
    int caret_x=-1;
    for (int i=ed->scroll;i<end_idx;++i) {
        const uint8_t cell=ink.cells[i-ed->scroll];
        if (focused && i==ed->cursor) {
            caret_x=x;
            x+=2;
        }
        if (cell==CalcGlyphTail) continue;
        const int mark=editorStyle(ink.marks,i-ed->scroll,range);
        const bool symbol=calcEditorGlyph(cell);
        if ((!mark && !(cell&128) && !symbol) ||
            !disp->drawEditorCell(x,text_y,cell&127,false,symbol ? mark|UI_Display::MathCell : mark,cell&128)) {
            if (symbol)
                disp->draw_math_glyph(x,text_y+1,ui_math_ink::face(cell-1,false),calcGlyphWidth(cell),10,UI_COL_INK);
            else
                disp->draw_char_ascii(x,text_y,cell&127,12,UI_COL_INK,-1);
        }
        x+=calcGlyphWidth(cell);
    }

    if (focused && cursor_vis)
        disp->draw_vline(caret_x>=0 ? caret_x : x,text_y+1,text_y+10,UI_COL_INK);

    disp->resetClip();
    ink.width = focused ? vis_chars|(range ? 128 : 0) : 0;
    ink.offset=ed->scroll;
    ed->changed_from=255;
    ink.caret = focused ? ed->cursor-ed->scroll : -1;
    ink.count = end_idx-ed->scroll;
}

static CalcHistAnswer measureAnswer(const char *text) {
    if (calcPrettyHasRichMath(text)) {
        CalcPrettyBounds b;
        const bool small=!calcPrettyMeasure(text,false,&b) || !b.ok || b.height>38;
        if ((!small || (calcPrettyMeasure(text,true,&b) && b.ok)) && b.height>0) {
            return {(int16_t)b.width,(int16_t)b.height,(int16_t)b.baseline,small};
        }
    }
    return {};
}

static constexpr int HIST_INNER_H=CALC_HIST_Y1-CALC_HIST_Y0-1; // 15..91
static void measureHistCard(CalcState *st, CalcHistEntry *e, int inner_w, CalcHistCardLayout *out) {
    const int budget=HIST_INNER_H-(st->natural ? 18 : 0);
    if (e->layout_inner_w == inner_w) {
        *out = e->layout;
        return;
    }

    // Reserve the taller of the two measured answers, regardless of which
    // one is initially visible (DEC, rapid F3 or returning from Both/Res).
    // Only one live alternate; archived cards require no second parse.
    int max_h=0;
    if (e->canFlip()) {
        st->live_layout=measureAnswer(e->matrix==MatrixPreview::Ready ? st->live_matrix : e->alternate());
        max_h=st->live_layout.height;
    }
    const bool eq_plain = st->natural && !e->is_error &&
        calc_eq::resultText(e->expr,e->result,e->is_approx,st->scratch,sizeof(st->scratch),&e->equation_label);
    out->primary=e->is_error || eq_plain ? CalcHistAnswer{} : measureAnswer(e->result);
    if (max_h<out->primary.height) max_h=out->primary.height;
    int need=max_h+2;
    if (need<12) need=12;

    // Fit the actual expression, not a fixed output-height threshold.
    // A one-line fallback is stable, scrollable and never costs result rows.
    out->top_base=-1;
    out->top_h=8;
    CalcPrettyBounds eb;
    if (need+10+4<=budget && calcPrettyHasRichMath(e->expr) &&
        calcPrettyMeasure(e->expr,true,&eb) && eb.ok && eb.width<=inner_w-8 &&
        eb.height+2+need+4<=budget) {
        out->top_base=(int8_t)eb.baseline;
        if (eb.height+2>10) out->top_h=(uint8_t)(eb.height+2);
    }
    const int room=budget-out->top_h-4;
    out->res_h=(uint8_t)(need>room ? room : need);
    out->card_h=(uint8_t)(out->top_h+out->res_h+4);

    e->layout=*out;
    e->layout_inner_w=(int16_t)inner_w;
}

// Input and result keep their own endpoints. A short answer (or a
// narrower 2D result) must not make the tail of a long input unreachable.
static int histPan(CalcState *st, int end) {
    if (end > st->hist_end) st->hist_end = end;
    return st->hist_hscroll < end ? st->hist_hscroll : end;
}

static void drawHistInput(UI_Display *disp, CalcState *st, const char *expr,
                          bool focused, int x, int y, int w, bool pan_only, bool flip_only) {
    const int width=w-12;
    const bool symbols=calcHasDisplaySymbols(expr);
    const CalcTextFit fit=symbols ? calcFitSymbols(expr,width) :
        CalcTextFit{-1,(int)strlen(expr)-width/ui_math_ink::Width};
    const int end=fit.pan;
    const int pan = focused && end > 0 ? histPan(st, end) : 0;
    if (flip_only) return; // preserve the input limit even when not painting
    if (pan_only) {
        if (end <= 0) return;
        disp->fillBand(x,y,w,8,UI_COL_SURFACE);
    }
    disp->draw_char_ascii(x, y, pan ? '<' : '>', 8, UI_COL_MUTED, -1);
    if (symbols) calcTextSymbols(disp,x+12,y,width,8,UI_COL_SECONDARY,expr,pan,fit.pixels);
    else disp->draw_text_clipped(x+12,y,width,8,UI_COL_SECONDARY,-1,expr+pan);
}

static void drawHistPlainResult(UI_Display *disp, CalcState *st, const CalcHistEntry &entry,
                                bool focused, int card_x, int card_w, int y, bool pan_only) {
    const int inner_x = card_x + 6;
    const int inner_w = card_w - 11;
    const char *prefix = entry.displayError() ? "[!] " : (entry.visibleApprox() ? "~ " : "= ");
    const uint8_t fg = entry.displayError() ? UI_COL_MUTED : UI_COL_INK;
    // Keep the marker outside the 256-byte result buffer. A legal
    // 255-byte answer (or diagnostic) used to lose its final 2 (or 4)
    // bytes before measuring, making the missing digits unrecoverable.
    static_assert(sizeof(st->scratch) >= CALC_OUT_MAX, "history result");
    const char *body = entry.visibleResult(st->live_matrix);
    bool engMode = false;
    if (st->eng_card >= 0 && st->hist_focus == st->eng_card && &entry == &st->hist[st->eng_card] && !entry.displayError()) {
        char tok[26]; double xv = 0.0;
        if (transfer::scalar(body, strlen(body), tok, xv) && isfinite(xv)) {
            formatEngResult(xv, st->eng_shift, st->scratch, sizeof(st->scratch));
            body = st->scratch;
            engMode = true;
        }
    }
    const bool equation = !engMode && st->natural && !entry.displayError() &&
        calc_eq::resultText(entry.expr,body,entry.visibleApprox(),st->scratch,sizeof(st->scratch),&entry.equation_label);
    if (equation) body = st->scratch;
    else if (!engMode && !entry.displayError() && (strchr(body, '[') || strchr(body, '('))) {
        calcFormatPlainDisplay(body, st->scratch, sizeof(st->scratch));
        body = st->scratch;
    }
    const int pfx = equation ? 0 : entry.displayError() ? 4 : 2;
    const bool symbols=!entry.displayError() && calcHasDisplaySymbols(body);
    const int cap=inner_w/ui_math_ink::Width;
    const int len=symbols ? 0 : pfx+(int)strlen(body);
    const CalcTextFit fit=symbols ? calcFitSymbols(body,inner_w,pfx) :
        CalcTextFit{len*ui_math_ink::Width,len>cap ? len-cap : 0};
    const int end=fit.pan;
    if (pan_only) {
        if (!end) return;
        // The left arrow starts just beyond the two-column stripe.
        disp->fillBand(card_x+2,y,card_w-3,12,UI_COL_SURFACE);
    }
    const int scroll = focused ? histPan(st, end) : 0;
    const int right = card_x + card_w - 5;
    int x = end ? inner_x : right - fit.pixels;
    if (scroll < pfx) {
        disp->draw_text_raw(x, y, 12, fg, -1, prefix + scroll);
        x += 6*(pfx - scroll);
    }
    const int start=scroll>pfx ? scroll-pfx : 0;
    if (symbols) calcTextSymbols(disp,x,y,right-x,12,fg,body,start,fit.pixels-pfx*ui_math_ink::Width);
    else disp->draw_text_clipped(x,y,right-x,12,fg,-1,body+start);
    if (focused && scroll > 0) {
        disp->draw_char_ascii(card_x + 2, y + 3, '<', 8, UI_COL_MUTED, UI_COL_SURFACE);
    }
    if (focused && scroll < end) {
        disp->draw_char_ascii(card_x + card_w - 7, y + 3, '>', 8, UI_COL_MUTED, UI_COL_SURFACE);
    }
}

// Clear answer ink and both arrowheads, not the stripe or row above.
static void clearHistAnswer(UI_Display *disp,int x,int y,int w,int h,bool focused) {
    disp->fillBand(x+2,y,w-3,h,focused ? UI_COL_SURFACE : UI_COL_WHITE);
}



bool setNaturalInputMode(CalcState *st,bool enable) {
    if (enable && !st->natural) {
        void *p=malloc(sizeof(NaturalSession));
        if (!p) { setToast(st,UI_TR("Low RAM: using Linear","内存不足，保留线性")); return false; }
        st->natural=new (p) NaturalSession();
    } else if (!enable && st->natural) {
        const auto allowLinear=[&](const CalcEditor &ed,bool parked) {
            if (strchr(ed.buf,'\n')) {
                setToast(st,parked ?
                    UI_TR("Other draft: two equations","另一草稿有两个方程") :
                    UI_TR("Finish or remove second equation","请完成或删除第二个方程"));
                return false;
            }
            EditorClosers omit;
            const bool optional=calcOptionalMathTail(ed.buf,ed.len,ed.generated,omit);
            if (CalcNaturalEdit::firstRequired(ed.buf,optional ? &omit : nullptr)>=0) {
                setToast(st,parked ?
                    UI_TR("Other draft: fill empty slots","另一草稿：请先填好空槽") :
                    UI_TR("Fill slots before switching","请填好空槽再切换"));
                return false;
            }
            return true;
        };
        // Layout is shared by A and B. A parked draft can still contain
        // Natural-only state that Linear cannot safely display or submit.
        if (!allowLinear(st->editor,false) ||
            (st->parked && st->parked->editor.len && !allowLinear(st->parked->editor,true))) return false;
        free(st->natural);
        st->natural=nullptr;
    }
    for (int i=0;i<st->hist_count;i++) st->hist[i].layout_inner_w=0;
    st->editor.changed_from=0;
    st->ink.width=0;
    if (enable!=config_get_calc_natural()) config_set_calc_natural(enable);
    st->dirty_mask=CALC_DIRTY_FULL;
    return true;
}
static constexpr int NATURAL_COMPACT_RULE=74, NATURAL_TALL_RULE=42;
bool naturalEditingWide(const CalcState *st) {
    const auto *n=st->natural;
    return n && st->hist_focus<0 &&
        (n->expanded || (n->view.valid && n->view.panel_y<=NATURAL_TALL_RULE+1));
}



struct NaturalFitContext {
    UI_Display *display;
    CalcState *state;
    bool delta, history;
};

static int fitNaturalPanel(void *opaque,int contentHeight) {
    auto &f=*static_cast<NaturalFitContext *>(opaque);
    auto &n=*f.state->natural;
    const int y=f.state->hist_focus>=0 ? NATURAL_COMPACT_RULE :
        contentHeight>CALC_ED_Y1-NATURAL_TALL_RULE ? UI_CONTENT_Y :
        n.expanded || contentHeight>CALC_ED_Y1-NATURAL_COMPACT_RULE ? NATURAL_TALL_RULE :
        NATURAL_COMPACT_RULE;
    const bool move=n.view.valid && n.view.panel_y!=y+1;
    // Do not render History while the Natural panel's tree is live on
    // the UI stack. Its own rich-result drawing is another recursion.
    f.history=y==NATURAL_COMPACT_RULE && (move || f.history);
    if (y==NATURAL_TALL_RULE && (move || !f.delta)) {
        f.display->fillBand(0,UI_CONTENT_Y,LCD_PIX_W,y-UI_CONTENT_Y,UI_COL_WHITE);
        if (n.expanded && contentHeight<=CALC_ED_Y1-NATURAL_COMPACT_RULE)
            f.display->draw_text_raw(5,15,12,UI_COL_SECONDARY,-1,
                UI_TR("Natural   SH+F4: shrink","自然输入  SH+F4 收起"));
        else if (n.expanded)
            f.display->draw_text_raw(5,15,12,UI_COL_SECONDARY,-1,
                UI_TR("SH+F4: auto fit","SH+F4 自适应"));
        else
            f.display->draw_text_raw(5,15,12,UI_COL_SECONDARY,-1,
                UI_TR("Expanded input","展开输入"));
    }
    if (move || !f.delta)
        f.display->draw_hline(0,LCD_PIX_W-1,y,UI_COL_RULE);
    return y+1;
}

void naturalPaint(UI_Display *d, CalcState *st,bool delta,bool history) {
    auto &n=*st->natural;
    auto &e=st->editor;
    const bool focus=st->hist_focus<0;
    const bool on=focus && st->cursor_visible && !st->engine.isBusy();
    const int anchor=e.wrap ? int(e.wrap)-1 : focus ? n.deleteStart : -1;
    n.wrapPainted=bool(e.wrap);
    if (anchor>=0 && !e.wrap) n.deleteShown=true;
    if (delta && e.changed_from==255 && n.cursor==e.cursor && n.anchor==anchor) {
        calcNaturalBlink(d,n.view,UI_COL_INK,on);
        return;
    }
    const char *at=strchr(e.buf,'\n');
    NaturalFitContext fit{d,st,delta,history};
    calcNaturalRender(d,e.buf,e.cursor,anchor,at ? int(at-e.buf) : -1,0,NATURAL_COMPACT_RULE+1,
                      LCD_PIX_W,CALC_ED_Y1-NATURAL_COMPACT_RULE,UI_COL_INK,on,&n.view,
                      delta,!e.wrap && n.deleteStart>=0,fitNaturalPanel,&fit,
                      !delta || n.expanded || !n.view.valid || n.view.panel_y!=NATURAL_COMPACT_RULE+1);
    if (fit.history) drawCalcHistory(d,st);
    n.cursor=e.cursor;n.anchor=anchor;e.changed_from=255;
}

void drawCalcKeys(UI_Display *d,const CalcState *st) {
    const bool alert=st->toast_until_ms && (int32_t)(ll_get_time_ms()-st->toast_until_ms)<0;
    if(st->popup!=POPUP_NONE)return;
    if(alert){
        d->fillBand(0,14,LCD_PIX_W,14,UI_COL_ALT_ROW);
        d->draw_rect(0,14,2,14,-1,UI_COL_INK);
        d->draw_hline(0,255,27,UI_COL_INK);
        d->draw_text_centered(4,15,LCD_PIX_W-8,12,UI_COL_INK,-1,st->toast_msg);
    }
}
void drawCalcHistory(UI_Display *disp, CalcState *st, bool pan_only, bool flip_only) {
    const int shave=st->natural ? 18 : 0;
    const int last=CALC_HIST_Y1-shave;
    const int slots=st->natural ? 3 : CALC_HIST_VISIBLE;
    const bool partial=pan_only || flip_only;
    disp->setClip(0, CALC_HIST_Y0, LCD_PIX_W - 1, last);
    if (!partial) disp->fillBand(0,CALC_HIST_Y0,LCD_PIX_W,last-CALC_HIST_Y0+1,UI_COL_WHITE);
    st->hist_end = 0;
    if (st->hist_focus < 0) histEnsureVisible(st);

    if (st->hist_count == 0) {
        // Empty paper, with an unobtrusive ready-state label rather than
        // repeated menu keys and a permanently occupied footer.
        disp->draw_text_raw(10,30,12,UI_COL_SECONDARY,-1,UI_TR("New calculation","新计算"));

    } else if (!st->pretty_mode) {
        bool has_sb = (st->hist_count > slots);
        int card_x = 3;
        int card_w = has_sb ? 245 : 250;
        int visible = (st->hist_count < slots) ? st->hist_count : slots;
        int first_slot = slots - visible;

        for (int i = 0; i < visible; i++) {
            int idx = st->hist_scroll + i;
            if (idx < 0 || idx >= st->hist_count) continue;
            const CalcHistEntry *e = &st->hist[idx];
            bool focused = (idx == st->hist_focus);
            if (partial && (flip_only ? idx!=st->hist_count-1 : !focused)) continue;
            int card_y = 15 + (st->natural?1:0) + (first_slot + i) * CALC_HIST_ITEM_STRIDE;

            if (focused && !partial) {
                UI_Chrome::rowFocus(disp,card_x,card_y,card_w,CALC_HIST_ITEM_H,true);
            } else if (!partial && i + 1 < visible) {
                disp->draw_hline(card_x + 4, card_x + card_w - 5,
                                 card_y + CALC_HIST_ITEM_H-1, UI_COL_PILL_BG);
            }

            /* Top sub-row: "> expr" left-aligned */
            int inner_x = card_x + 6;
            int inner_w = card_w - 11;
            drawHistInput(disp, st, e->expr, focused, inner_x, card_y, inner_w, pan_only, flip_only);
            if (flip_only) clearHistAnswer(disp,card_x,card_y+7,card_w,12,focused);
            drawHistPlainResult(disp, st, *e, focused, card_x, card_w, card_y + 7, pan_only);
        }

        if (has_sb && !partial) {
            disp->draw_scrollbar(251, 16, CALC_HIST_Y1-16-shave,
                                 (uint32_t)st->hist_count,
                                 (uint32_t)slots,
                                 (uint32_t)st->hist_scroll);
        }
    } else {
        /* Inline Adaptive 2D Natural Display Mode */
        const int avail_h = HIST_INNER_H-shave;
        bool has_sb = (st->hist_count > 1);
        int card_x = 3;
        int card_w = has_sb ? 245 : 250;
        int inner_x = card_x + 6;
        int inner_w = card_w - 11;

        /* Pack visible cards (up to 3 fit in 77px) */
        int vis_idx[CALC_HIST_VISIBLE];
        CalcHistCardLayout vis_lay[CALC_HIST_VISIBLE];
        int vis_cnt = 0;
        int total_h = 0;

        if (st->hist_focus < 0 || st->hist_focus >= st->hist_count) {
            /* Editor focused: anchor newest entries at bottom */
            for (int idx = st->hist_count - 1; idx >= 0 && vis_cnt < CALC_HIST_VISIBLE; idx--) {
                CalcHistCardLayout lay;
                measureHistCard(st, &st->hist[idx], inner_w, &lay);
                int need = lay.card_h + ((vis_cnt > 0) ? 1 : 0);
                if (vis_cnt > 0 && total_h + need > avail_h) break;
                vis_idx[vis_cnt] = idx;
                vis_lay[vis_cnt] = lay;
                vis_cnt++;
                total_h += need;
            }
            /* Reverse so vis_idx[0..vis_cnt-1] is oldest -> newest */
            for (int i = 0; i < vis_cnt / 2; i++) {
                int ti = vis_idx[i];
                vis_idx[i] = vis_idx[vis_cnt - 1 - i];
                vis_idx[vis_cnt - 1 - i] = ti;
                CalcHistCardLayout tl = vis_lay[i];
                vis_lay[i] = vis_lay[vis_cnt - 1 - i];
                vis_lay[vis_cnt - 1 - i] = tl;
            }
        } else {
            /* Browsing history: guarantee hist_focus is visible */
            const int f = st->hist_focus;
            vis_idx[0] = f;
            measureHistCard(st, &st->hist[f], inner_w, &vis_lay[0]);
            vis_cnt = 1;
            total_h = vis_lay[0].card_h;

            /* Expand downward first, then upward */
            for (int idx = f + 1; idx < st->hist_count && vis_cnt < CALC_HIST_VISIBLE; idx++) {
                measureHistCard(st, &st->hist[idx], inner_w, &vis_lay[vis_cnt]);
                const int need = 1 + vis_lay[vis_cnt].card_h;
                if (total_h + need > avail_h) break;
                vis_idx[vis_cnt++] = idx;
                total_h += need;
            }
            for (int idx = f - 1; idx >= 0 && vis_cnt < CALC_HIST_VISIBLE; idx--) {
                CalcHistCardLayout play;
                measureHistCard(st, &st->hist[idx], inner_w, &play);
                if (total_h + 1 + play.card_h > avail_h) break;
                for (int i = vis_cnt; i > 0; i--) {
                    vis_idx[i] = vis_idx[i - 1];
                    vis_lay[i] = vis_lay[i - 1];
                }
                vis_idx[0] = idx;
                vis_lay[0] = play;
                vis_cnt++;
                total_h += 1 + play.card_h;
            }
        }

        if (vis_cnt > 0) {
            st->hist_scroll = vis_idx[0];
        }
        bool show_sb = (vis_cnt < st->hist_count);
        int cur_y = 15 + (avail_h - total_h);
        if (cur_y < 15) cur_y = 15;

        for (int i = 0; i < vis_cnt; i++) {
            int idx = vis_idx[i];
            const CalcHistEntry *e = &st->hist[idx];
            const CalcHistCardLayout &lay = vis_lay[i];
            bool focused = (idx == st->hist_focus);
            int card_y = cur_y;
            if (partial && (flip_only ? idx!=st->hist_count-1 : !focused)) {
                cur_y += lay.card_h + 1;
                continue;
            }
            const auto &rb=e->view==CalcHistoryText::View::Other ? st->live_layout : lay.primary;
            if (focused && !partial) {
                UI_Chrome::rowFocus(disp,card_x,card_y,card_w,lay.card_h,true);
            } else if (!partial && i + 1 < vis_cnt) {
                disp->draw_hline(card_x + 4, card_x + card_w - 5,
                                 card_y + lay.card_h, UI_COL_PILL_BG);
            }

            /* Top sub-row: Input expression (compact 2D or 8px text) */
            int top_y = card_y + 1;
            if (lay.top_base>=0 && !partial) {
                int my = top_y + lay.top_base - 6;
                if (my < top_y) my = top_y;
                disp->draw_char_ascii(inner_x, my, '>', 8, UI_COL_MUTED, -1);
                calcPrettyRenderEx(disp, e->expr,
                                   inner_x + 8, top_y, inner_w - 8, lay.top_h,
                                   0, 0, PRETTY_ALIGN_LEFT, true, UI_COL_SECONDARY, NULL);
                disp->setClip(0, CALC_HIST_Y0, LCD_PIX_W - 1, last);
            } else if (lay.top_base<0) {
                drawHistInput(disp, st, e->expr, focused, inner_x, top_y, inner_w, pan_only, flip_only);
            }

            /* Bottom sub-row: Output result (2D right-aligned/pannable or 1D fallback) */
            int res_y = top_y + lay.top_h + 1;
            if (pan_only && rb.height && rb.width<=inner_w-12) {
                // Only a long plain input moved. No parse/paint for a fixed result.
                cur_y += lay.card_h + 1;
                continue;
            }
            if (flip_only || (pan_only && rb.height))
                clearHistAnswer(disp,card_x,res_y,card_w,lay.res_h,focused);
            if (rb.height && !(st->eng_card == idx && focused && !e->displayError())) {
                char pfx = e->visibleApprox() ? '~' : '=';
                int draw_top = (rb.height <= lay.res_h)
                                   ? (res_y + (lay.res_h - rb.height) / 2)
                                   : (res_y + 1);
                int pfx_y = draw_top + rb.baseline - 9;
                if (pfx_y < res_y) pfx_y = res_y;
                if (pfx_y + 12 > res_y + lay.res_h) pfx_y = res_y + lay.res_h - 12;

                if (rb.width <= inner_w - 12) {
                    int rx = card_x + card_w - 5 - rb.width;
                    disp->draw_char_ascii(rx - 10, pfx_y, pfx, 12, UI_COL_MUTED, -1);
                    calcPrettyRenderEx(disp, e->visibleResult(st->live_matrix),
                                       rx, res_y, rb.width, lay.res_h,
                                       0, 0, PRETTY_ALIGN_LEFT, rb.small, UI_COL_INK, NULL);
                    disp->setClip(0, CALC_HIST_Y0, LCD_PIX_W - 1, last);
                } else {
                    int vw = inner_w - 12;
                    int max_px = rb.width - vw + 4;
                    if (max_px < 0) max_px = 0;
                    int pan = 0;
                    if (focused) {
                        pan = histPan(st, (max_px + 9) / 10) * 10;
                        if (pan > max_px) pan = max_px;
                    }
                    disp->draw_char_ascii(inner_x, pfx_y, pfx, 12, UI_COL_MUTED, -1);
                    calcPrettyRenderEx(disp, e->visibleResult(st->live_matrix),
                                       inner_x + 10, res_y, vw, lay.res_h,
                                       pan, 0, PRETTY_ALIGN_LEFT, rb.small, UI_COL_INK, NULL);
                    disp->setClip(0, CALC_HIST_Y0, LCD_PIX_W - 1, last);
                    if (focused) {
                        if (pan > 0) {
                            disp->draw_char_ascii(card_x + 2, res_y + lay.res_h / 2 - 4, '<', 8, UI_COL_MUTED, UI_COL_SURFACE);
                        }
                        if (pan < max_px) {
                            disp->draw_char_ascii(card_x + card_w - 7, res_y + lay.res_h / 2 - 4, '>', 8, UI_COL_MUTED, UI_COL_SURFACE);
                        }
                    }
                }
                if (rb.height + 2 > lay.res_h) {
                    disp->draw_char_ascii(card_x + card_w - 7, res_y + lay.res_h - 8, 'v', 8, UI_COL_MUTED,
                                          focused ? UI_COL_SURFACE : UI_COL_WHITE);
                }
            } else {
                drawHistPlainResult(disp, st, *e, focused, card_x, card_w,
                                    res_y+(lay.res_h-13)/2, pan_only);
            }

            cur_y += lay.card_h + 1;
        }

        if (show_sb && !partial) {
            disp->draw_scrollbar(251, 16, CALC_HIST_Y1-16-shave,
                                 (uint32_t)st->hist_count,
                                 (uint32_t)(vis_cnt > 0 ? vis_cnt : 1),
                                 (uint32_t)st->hist_scroll);
        }
    }

    if (st->hist_hscroll > st->hist_end) st->hist_hscroll = st->hist_end;

    disp->resetClip();
}



void drawPrettyBand(UI_Display *disp, CalcState *st, const CalcHistEntry &e, bool pan) {
    const int h = st->pretty_last_res_h;
    const int y = PRETTY_Y + PRETTY_H - h;
    if (pan) disp->fillBand(PRETTY_X,y,PRETTY_W,h,UI_COL_WHITE);
    calcPrettyRenderEx(disp, st->pretty_view_mode == 2 ? e.expr : e.visibleResult(st->live_matrix),
                       PRETTY_X, y, PRETTY_W, h, st->pretty_pan_x, st->pretty_pan_y,
                       PRETTY_ALIGN_CENTER, false, UI_COL_INK, &st->pretty_bounds);
    // Any clipped expression can look complete. The two rails occupy
    // only the outer gutter; Input and scalar results pan just like matrices.
    const auto rail=[&](bool vertical,int size,int span,int pan_at) {
        if (size<=span) return;
        int thumb=span*span/(size+8);
        if (thumb<6) thumb=6;
        int off=pan_at*(span-thumb)/(size+8-span);
        if (off>span-thumb) off=span-thumb;
        if (vertical) {
            disp->draw_vline(PRETTY_X+PRETTY_W+1,y,y+h-1,UI_COL_BORDER);
            disp->draw_vline(PRETTY_X+PRETTY_W+1,y+off,y+off+thumb-1,UI_COL_INK);
        } else {
            disp->draw_hline(PRETTY_X,PRETTY_X+PRETTY_W-1,y+h+1,UI_COL_BORDER);
            disp->draw_hline(PRETTY_X+off,PRETTY_X+off+thumb-1,y+h+1,UI_COL_INK);
        }
    };
    rail(false,st->pretty_bounds.width,PRETTY_W,st->pretty_pan_x);
    rail(true,st->pretty_bounds.height,h,st->pretty_pan_y);
}

// Only these modal pickers share the immutable panel + cursor path.
bool picker(const CalcState *st) {
    return st->popup==POPUP_CAS || st->popup==POPUP_FUNC || st->popup==POPUP_MENU ||
           st->popup==POPUP_CATALOG || st->popup==POPUP_MODES || st->popup==POPUP_EQUATION ||
           st->popup==POPUP_VARS;
}


template bool paintEditorDelta<false>(UI_Display *,CalcEditor *,EditorInk &,int,bool);
template bool paintEditorDelta<true>(UI_Display *,CalcEditor *,EditorInk &,int,bool);

}
