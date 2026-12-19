#include "CalcNaturalView.h"
#include "CalcNaturalTokens.h"
#include "CalcNaturalSyntax.h"
#ifndef vPortFree
#include "FreeRTOS.h"
#endif
#ifdef HP39
#include "SystemUI.h"
#endif
#include "UICore.h"
#include "CalcOperatorInk.h"
#include "CalcOperatorForm.h"
#include "CalcMathLayout.h"

namespace {
constexpr int MaxBytes = CalcNaturalSyntax::PairMap::Max;
constexpr int MaxDepth = 5;
constexpr int Compact = 8; // Encoded independently of structural nesting.
constexpr int nesting(int level) {return level&7;}
constexpr bool smallFont(int level) {return (level&Compact)!=0;}
using namespace calc_math_layout;
int callFieldLevel(CalcNaturalSyntax::CallKind kind,int j,int level) {
    using namespace CalcNaturalSyntax;
    const bool compact=kind==Binomial || (j>0 && kind!=Absolute &&
        (kind!=Integral || j>=2));
    return (level+1)|(compact ? Compact : 0);
}
int maxI(int a, int b) { return a > b ? a : b; }
int minI(int a, int b) { return a < b ? a : b; }
int clamp(int n, int hi) { return minI(maxI(n, 0), maxI(hi, 0)); }

// This is a bounded 191-byte draft, not a general-purpose typesetter.
struct Box {
    int16_t w,up,down;
    constexpr Box(int width=0,int rise=0,int fall=0) : w(width),up(rise),down(fall) {}
};
struct Place { int x, y, h, rank; };
constexpr int caretAxis(int top,int h) {
    return top+(h==7 ? 3 : baselineFromTop(h==8)-axisFromBaseline);
}
struct VerticalSearch {
    int x,axis,cursor,lo,hi,direction;
    int best=-1, score=0, drift=0, rank=0;
    void consider(int at,int qx,int top,int h,int order) {
        if (at<lo || at>hi || at==cursor) return;
        const int qaxis=caretAxis(top,h);
        const int dy=(qaxis-axis)*direction;
        if (dy<=0) return;
        const int dx=qx>x ? qx-x : x-qx;
        // The first nearby visual lane matters more than horizontal drift,
        // but a slightly deeper cell directly under the caret beats a
        // distant corner on a neighboring lane within the same construct.
        const int cost=3*dy+dx;
        const int distance=at>cursor ? at-cursor : cursor-at;
        if (best>=0) {
            const int bestDistance=best>cursor ? best-cursor : cursor-best;
            const bool worse=cost!=score ? cost>score :
                             dx!=drift ? dx>drift :
                             order!=rank ? order<rank : distance>=bestDistance;
            if (worse) return;
        }
        best=at; score=cost; drift=dx; rank=order;
    }
};
enum Role : uint8_t { Plain, Fraction, FractionGrouped, Power, Call, Container };

struct Shape {
    Role role;
    uint8_t end,a,b,c,d;
    constexpr Shape(Role kind,int tail,int aa,int bb,int cc,int dd)
        : role(kind),end(tail),a(aa),b(bb),c(cc),d(dd) {}
};

// Match Linear and Pretty's 12-row cell. Compact subfields keep
// the 8-row ASCII axis: '+' and '-' are at row 3; the shared 2x2 dot
// ends on that row, as it does on row 6 of the ordinary editor.
void drawNaturalSymbol(UI_Display *d,int x,int y,int h,uint8_t sym,uint8_t ink) {
    using namespace ui_math_ink;
    if (h==12) {
        // LCD mask primitive accepts at most ten rows. The shared
        // cell has blank first/last rows, so preserve its origin.
        d->draw_math_glyph(x,y+1,face(sym,false),symbolWidth(sym),10,ink);
        return;
    }
    const int offset=sym==MATH_SYM_LE || sym==MATH_SYM_GE || sym==MATH_SYM_PM ||
                     sym==MATH_SYM_ARROW || sym==MATH_SYM_TIMES;
    d->draw_math_glyph(x,y+offset,face(sym,true),symbolWidth(sym),8,ink);
}

struct Panel {
    const char *s;
    CalcNaturalSyntax::PairMap pairs;
    struct Memo { uint16_t w,up,down; uint8_t a=255,b; } memo[16];
    Box measure(int from,int end,int depth) {
        if (from == end) return {nesting(depth) ? 8 : 0, cellHeight(smallFont(depth)), 0};
        if (end-from == 1 && s[from]>='0' && s[from]<='9')
            return {6,cellHeight(smallFont(depth)),0};
        if (end-from < 7) return row(from,end,depth,false);
        auto &m=memo[(from+end*3+depth*7)&15];
        if (m.a==from && m.b==end) return {m.w,m.up,m.down};
        const Box v=row(from,end,depth,false);
        m={uint16_t(v.w),uint16_t(v.up),uint16_t(v.down),uint8_t(from),uint8_t(end)};
        return v;
    }
    int cursor, lo, hi;
    Place place{};
    UI_Display *display = nullptr;
    uint8_t ink = 0, selectionPaper=UI_COL_SURFACE;
    bool locate = false, activeSlot = false;
    VerticalSearch *search=nullptr;
    int barePowerEnd=-1;

    Panel(const char *text, int n, int cur, int anchor) : s(text), pairs(text,n), cursor(cur) {
        lo=anchor<0 ? cur : minI(cur,anchor);
        hi=anchor<0 ? cur : maxI(cur,anchor);
    }
    int match(int i) const {
        const int m=pairs.pair(i);
        return m<0 ? 255 : m;
    }

    __attribute__((noinline)) Shape shape(int i, int end, int depth, CalcNaturalSyntax::Call *parsed=nullptr) const {
        if (nesting(depth) < MaxDepth) {
            if ((s[i]=='[' || s[i]=='{') && match(i)<end && match(i)>i+1)
                return {Container,match(i)+1,i+1,match(i),0,0};
            if (s[i] == '(') {
                int prev=i-1;
                while (prev>=0 && (s[prev]==' ' || s[prev]=='\t')) --prev;
                const bool call=prev>=0 && (calcSymbolByte(s[prev]) || s[prev] == ')' || s[prev] == ']');
                if (!call && i+1 < end && s[i+1] == '(' && match(i) < end) {
                    const int a=match(i+1), open=a+2;
                    if (open < match(i) && s[a+1] == '/' && s[open] == '(' &&
                        match(open)+1 == match(i))
                        {
                        int tail=match(i)+1;
                        while (tail<end && (s[tail]==' ' || s[tail]=='\t')) ++tail;
                        if (tail<end && (s[tail]=='^' || (s[tail]=='!' && s[tail+1]!='=') ||
                            s[tail]=='[' || (s[tail]=='*' && tail+1<end && s[tail+1]=='*')))
                            return {FractionGrouped, match(i)+1, i+2, a, open+1, match(open)};
                        return {Fraction, match(i)+1, i+2, a, open+1, match(open)};
                    }
                }
                const int paired=match(i);
                const Shape plainGroup=paired<end && paired>i+1 ?
                    Shape{Container,paired+1,i+1,paired,0,0} : Shape{Plain,i+1,0,0,0,0};
                if (call || (prev>=0 && (s[prev] == '/' || s[prev] == '^' ||
                    (prev>0 && s[prev]=='*' && s[prev-1]=='*'))))
                    return plainGroup;
                const int a = match(i), open = a+2;
                if (open < end && s[a+1] == '/' && s[open] == '(' && match(open) < end) {
                    const int after=match(open)+1;
                    int postfix=after;
                    while (postfix<end && (s[postfix]==' ' || s[postfix]=='\t')) ++postfix;
                    if (postfix == end || (s[postfix] != '^' && s[postfix] != '!' && s[postfix] != '['
                                          && s[postfix] != '(' &&
                                          !(s[postfix]=='*' && postfix+1<end && s[postfix+1]=='*') && !calcSymbolByte(s[postfix])))
                        return {Fraction, after, i+1, a, open+1, match(open)};
                }
                return plainGroup;
            } else if (s[i] == '^' || (s[i] == '*' && i+1 < end && s[i+1] == '*')) {
                const int operand=i+(s[i]=='^' ? 1 : 2);
                if (operand >= end) return {Plain,i+1,0,0,0,0};
                // A factorial or index immediately after the exponent still binds
                // INSIDE that exponent in Giac. Do not paint the suffix back
                // at the base of the power for unchanged, recalled raw text.
                const bool group=s[operand]=='(' && match(operand)<end;
                int exponentEnd=group ? match(operand)+1 : operand;
                if (!group) {
                    const auto digit=[](unsigned char c) {return c>='0' && c<='9';};
                    if (digit(s[operand]) || (s[operand]=='.' && operand+1<end && digit(s[operand+1]))) {
                        while (exponentEnd<end && digit(s[exponentEnd])) ++exponentEnd;
                        if (exponentEnd+1<end && s[exponentEnd]=='.' && digit(s[exponentEnd+1]))
                            while (++exponentEnd<end && digit(s[exponentEnd])) {}
                        if (exponentEnd<end && (s[exponentEnd]=='e' || s[exponentEnd]=='E')) {
                            int e=exponentEnd+1;
                            if (e<end && (s[e]=='+' || s[e]=='-')) ++e;
                            if (e<end && digit(s[e])) {
                                while (++e<end && digit(s[e])) {}
                                exponentEnd=e;
                            }
                        }
                    } else if (uint8_t(s[operand])<128 && calcSymbolByte(s[operand])) {
                        while (exponentEnd<end && calcSymbolByte(s[exponentEnd])) ++exponentEnd;
                    }
                }
                if (exponentEnd==operand) return {Plain,i+1,0,0,0,0};
                int tail=exponentEnd;
                while (tail<end && (s[tail]==' ' || s[tail]=='\t')) ++tail;
                if (tail<end && ((s[tail]=='!' && s[tail+1]!='=') || s[tail]=='[' || s[tail]=='^' ||
                                 s[tail]=='(' || calcSymbolByte(s[tail]) || (s[tail]=='*' && tail+1<end && s[tail+1]=='*')))
                    return {Plain,i+1,0,0,0,0};
                if (group) return {Power,exponentEnd,operand+1,match(operand),0,0};
                if (exponentEnd==end || s[exponentEnd]!='.')
                    return {Power,exponentEnd,operand,exponentEnd,0,0};
            } else if (s[i]=='s' || s[i]=='a' || s[i]=='r' ||
                       s[i]=='c' || s[i]=='b' || s[i]=='l' || s[i]=='p' ||
                       s[i]=='i' || s[i]=='d') {
                const auto c=CalcNaturalSyntax::call(s,pairs,i,end);
                if (c.kind==CalcNaturalSyntax::Derivative &&
                    (!calc_operator_form::variableField(s,c.a[1],c.b[1]) ||
                     (c.count==3 && !calc_operator_form::orderField(s,c.a[2],c.b[2]))))
                    return {Plain,i+1,0,0,0,0};
                if (c.kind) { if (parsed) *parsed=c; return {Call,c.end,0,0,0,0}; }
            }
        }
        return {Plain, i+1, 0, 0, 0, 0};
    }

    void point(int here,int x,int y,int h,int rank) {
        if (locate) {
            if (here==cursor && rank>=place.rank) place={x,y,h,rank};
        } else if (search && here!=barePowerEnd) search->consider(here,x,y,h,rank);
    }
    // Marker offsets inside invisible syntax explain legacy raw placement,
    // but are never a landing pad for direction keys.
    void syntaxPoint(int here,int x,int y,int h,int rank) {
        if (locate && here==cursor && rank>=place.rank) place={x,y,h,rank};
    }

    bool selected(int a,int b) const { return a < hi && lo < b; }

    bool projectChild(int from,int end) const {
        // Widths/extents have already been measured. A hidden child in a
        // position-only pass cannot influence its siblings' coordinates.
        if (display) return true;
        if (locate) return from<=cursor && cursor<=end;
        return search && from<=search->hi && search->lo<=end;
    }

    void span(int x,int y,const Box &box) {
        if (display) display->draw_rect(x,y-box.up,box.w,box.up+box.down,-1,selectionPaper);
    }

    bool signedAdditiveBody(int from,int end) const {
        for (int i=from;i<end;++i) {
            if (pairs.quoted(i)) continue;
            const int nested=pairs.pair(i);
            if (nested>i && nested<end) {i=nested;continue;}
            if (s[i]!='+' && s[i]!='-') continue;
            if (i>=from+2 && i+1<end && (s[i-1]=='e' || s[i-1]=='E') &&
                calc_operator_form::digit(s[i+1])) {
                int j=i-2;
                while (j>=from && (calc_operator_form::digit(s[j]) || s[j]=='.')) --j;
                if (j!=i-2 && (j<from || !calcSymbolByte(s[j]))) continue;
            }
            return true;
        }
        return false;
    }
    void drawOperatorBodyParens(int bx,int y,const Box &b) {
        const int l=bx-3,r=bx+b.w+2,t=y-b.up-1,e=y+b.down;
        display->draw_vline(l,t+1,e-1,ink); display->draw_vline(r,t+1,e-1,ink);
        display->draw_point(l+1,t,ink);display->draw_point(r-1,t,ink);
        display->draw_point(l+1,e,ink);display->draw_point(r-1,e,ink);
    }

    __attribute__((noinline)) Box operatorBox(const CalcNaturalSyntax::Call &c,int depth,bool run,
                        int x,int y,const Box *m,int16_t *px,int16_t *py) {
        using namespace CalcNaturalSyntax;
        const int h=cellHeight(smallFont(depth));
        // Natural coordinates reference the bottom of the ASCII cell; Pretty
        // references the same cell's baseline (two/three pixels above it).
        const bool small=smallFont(depth);
        const int axis=y-axisFromCellBottom(small);
        const bool integral=c.kind==Integral, lim=c.kind==Limit, deriv=c.kind==Derivative;
        int right=x;
        Box out{0,h,0};
        if (deriv) {
            const bool hasOrder=c.count==3;
            const int ow=hasOrder ? m[2].w : 0;
            const int num=6+ow, den=6+m[1].w+ow, width=maxI(num,den)+4;
            const int bar=axis;
            const int ny=bar-2, nx=x+(width-num)/2;
            const int dy=bar+3+maxI(m[1].up,hasOrder ? m[2].up+2 : 0);
            const int dx=x+(width-den)/2;
            // Keep a compound body explicitly grouped: d/dx(a+b), not
            // d/dx(a)+b. The parentheses are ink only, never new input bytes.
            const int start=c.a[0], end=c.b[0];
            bool group=false;
            int i=start;
            while (i<end && (calcSymbolByte(s[i]) || s[i]=='.')) ++i;
            if (i<end) {
                const auto part=shape(i,end,depth+1);
                // Atomic powers and named calls already bind more tightly
                // than the differential; don't paint redundant parentheses.
                const bool power=i>start && part.role==Power && part.end==end;
                const bool call=i>start && s[i]=='(' && match(i)+1==end;
                const bool atom=i==start && (part.role==Call ||
                    (s[i]=='(' && part.role==Container && match(i)+1==end));
                group=!(power || call || atom);
            }
            px[0]=x+width+2+(group ? 4 : 0); py[0]=y;
            right=px[0]+m[0].w+(group ? 4 : 0);
            px[1]=dx+6; py[1]=dy;
            if (hasOrder) {
                px[2]=nx+6;py[2]=ny-2;
                px[3]=dx+6+m[1].w;py[3]=dy-2;
            }
            out.up=maxI(out.up,y-ny+8);
            if (hasOrder && c.a[2]!=c.b[2]) out.down=maxI(out.down,dy-2-y+m[2].down);
            if (group) {
                out.up=maxI(out.up,m[0].up+1);
                out.down=maxI(out.down,m[0].down+1);
            }
            if (run && display) {
                if (lo<=c.start && hi>=c.end) {
                    const int up=hasOrder ? maxI(out.up,y-py[2]+m[2].up) : out.up;
                    span(x,y,Box(right-x,up,maxI(out.down,dy-y+m[1].down)));
                }
                display->draw_char_ascii(nx,ny-8,'d',8,ink,-1);
                display->draw_hline(x+1,x+width-2,bar,ink);
                display->draw_char_ascii(dx,dy-8,'d',8,ink,-1);
                if (group) drawOperatorBodyParens(px[0],y,m[0]);
            }
        } else if (integral) {
            const auto mark=calc_math_layout::integral(axis,small,
                axis-y+m[0].up,y+m[0].down-axis-1);
            out.up=maxI(h,y-mark.top); out.down=maxI(0,mark.bottom+1-y);
            int limw=0;
            if (c.count==4) {
                limw=maxI(m[2].w,m[3].w)+1;
                px[3]=x+8; py[3]=upperScriptTop(mark,axis,m[3].up+m[3].down)+m[3].up;
                px[2]=x+7; py[2]=lowerScriptBottom(mark,axis,m[2].up+m[2].down)-m[2].down;
            }
            px[0]=x+10+limw; py[0]=y;
            px[1]=px[0]+m[0].w+9; py[1]=y;
            right=px[1]+m[1].w;
            if (run && display) {
                if (lo<=c.start && hi>=c.end) {
                    Box area{right-x,out.up,out.down};
                    for (int i=0;i<c.count;++i) {
                        area.up=maxI(area.up,y-py[i]+m[i].up);
                        area.down=maxI(area.down,py[i]-y+m[i].down);
                    }
                    span(x,y,area);
                }
                calc_operator_ink::drawIntegralSign(display,x,mark.top,mark.bottom,ink);
                display->draw_char_ascii(px[1]-6,y-h,'d',h,ink,-1);
            }
        } else {
            const int sign=lim ? 18 : bigWidth(small);
            const int join=lim ? 8 : 6;
            const int floor=m[1].w+join+m[2].w;
            const int ceiling=c.count==4 ? m[3].w+(lim ? 8 : 0) : 0;
            const int width=maxI(sign,maxI(floor,ceiling));
            const auto mark=bigOperator(axis,small);
            const int top=lim ? y-h : mark.top;
            const int bottom=lim ? y : mark.bottom+1;
            const int left=x+(width-sign)/2;
            const bool group=!lim && signedAdditiveBody(c.a[0],c.b[0]);
            px[0]=x+width+3+(group ? 4 : 0); py[0]=y;
            right=px[0]+m[0].w+(group ? 4 : 0);
            if (group) {
                out.up=maxI(out.up,m[0].up+1);out.down=maxI(out.down,m[0].down+1);
            }
            px[1]=x+(width-floor)/2; py[1]=bottom+1+maxI(m[1].up,m[2].up);
            px[2]=px[1]+m[1].w+join;py[2]=py[1];
            if (c.count==4) {px[3]=x+(width-m[3].w)/2;py[3]=top-1-m[3].down;}
            out.up=maxI(out.up,y-top);out.down=maxI(out.down,bottom-y);
            if (run && display) {
                if (lo<=c.start && hi>=c.end) {
                    Box area{right-x,out.up,out.down};
                    for (int i=0;i<c.count;++i) {
                        area.up=maxI(area.up,y-py[i]+m[i].up);
                        area.down=maxI(area.down,py[i]-y+m[i].down);
                    }
                    span(x,y,area);
                }
                if (lim) {
                    const char *label="lim";
                    for (int i=0;i<3;++i) display->draw_char_ascii(left+6*i,y-h,label[i],h,ink,-1);
                    drawNaturalSymbol(display,px[2]-7,py[2]-8,8,ui_math_ink::MATH_SYM_ARROW,ink);
                    if (c.count==4) { // The editable direction stays explicit instead of pretending to be an exponent.
                        const int t=py[3]-m[3].up, b=py[3]+m[3].down-1;
                        const int l=px[3]-3, r=px[3]+m[3].w+2;
                        display->draw_vline(l,t,b,ink); display->draw_vline(r,t,b,ink);
                        display->draw_hline(l,l+1,t,ink); display->draw_hline(r-1,r,t,ink);
                        display->draw_hline(l,l+1,b,ink); display->draw_hline(r-1,r,b,ink);
                    }
                } else {
                    calc_operator_ink::drawBigOp(display,left,top,sign,bottom-top,c.kind==Product,ink);
                    display->draw_char_ascii(px[2]-6,py[2]-8,'=',8,ink,-1);
                    if (group) drawOperatorBodyParens(px[0],y,m[0]);
                }
            }
        }
        out.w=right-x;
        for (int i=0;i<c.count;++i) {
            out.up=maxI(out.up,y-py[i]+m[i].up);
            out.down=maxI(out.down,py[i]-y+m[i].down);
        }
        return out;
    }
    // Geometry/drawing helpers are nonrecursive. Return field coordinates
    // and leave all nested traversal to row() after these frames unwind.
    __attribute__((noinline)) Box callBox(const CalcNaturalSyntax::Call &c,int depth,bool run,
                int x,int y,const Box *m,int16_t *px,int16_t *py) {
        using namespace CalcNaturalSyntax;
        const int h=cellHeight(smallFont(depth));
        Box out{};
        if (run && locate) {
            for (int p=c.start+1;p<c.a[0];++p) syntaxPoint(p,x,y-h,h,nesting(depth)*2+1);
        }
        auto field=[&](int i,int xx,int base) {px[i]=xx;py[i]=base;};
        if (c.kind==Sqrt || c.kind==Root || c.kind==Surd) {
            const bool indexed=c.kind!=Sqrt;
            const int i=0, k=1;
            const Box a=m[i];
            const int extra=indexed ? maxI(0,m[k].w-4) : 0;
            const int indexRise=maxI(2,a.up-2)+(indexed ? m[k].down : 0);
            out={a.w+9+extra,maxI(a.up+3,indexed ? m[k].up+indexRise : 0),a.down};
            if (run && display) {
                if (lo<=c.start && hi>=c.end) span(x,y,out);
                const int left=x+extra, top=y-a.up-2, foot=y+a.down;
                display->draw_hline(left+6,x+out.w-2,top,ink);
                display->draw_vline(left+6,top,foot-3,ink);
                display->draw_hline(left+1,left+2,foot-4,ink);
                display->draw_point(left+3,foot-2,ink);
                display->draw_point(left+4,foot-1,ink);
                display->draw_point(left+5,foot-2,ink);
            }
            field(i,x+extra+8,y);
            if (indexed) field(k,x,y-indexRise);
        } else if (c.kind==Absolute || c.kind==Binomial) {
            const bool binom=c.kind==Binomial;
            const Box a=m[0];
            const int axis=y-axisFromCellBottom(smallFont(depth));
            const int b0=binom ? binomialUpperBottom(axis)-a.down : y;
            const int b1=binom ? binomialLowerTop(axis)+m[1].up : y;
            out=binom ? Box{maxI(a.w,m[1].w)+10,y-b0+a.up+1,b1-y+m[1].down+1} :
                        Box{a.w+6,a.up,a.down};
            if (run && display) {
                if (lo<=c.start && hi>=c.end) span(x,y,out);
                const int top=y-out.up,bot=y+out.down-1,l=x+1,r=x+out.w-2;
                display->draw_vline(l,top+binom,bot-binom,ink);
                display->draw_vline(r,top+binom,bot-binom,ink);
                if (binom) {
                    display->draw_point(l+1,top,ink);display->draw_point(r-1,top,ink);
                    display->draw_point(l+1,bot,ink);display->draw_point(r-1,bot,ink);
                }
            }
            field(0,x+(out.w-a.w)/2,b0);
            if (binom) field(1,x+(out.w-m[1].w)/2,b1);
        } else if (c.kind==LogBase) {
            const int left=x+18+m[1].w, top=y-m[0].up, bot=y+m[0].down-1;
            const bool small=smallFont(depth);
            const int drop=subscriptDrop(small)+cellDrop(true)-cellDrop(small);
            out={left-x+m[0].w+8,maxI(maxI(h,m[0].up),m[1].up-drop),
                 maxI(m[0].down,drop+m[1].down)};
            if (run && display) {
                if (lo<=c.start && hi>=c.end) span(x,y,out);
                display->draw_char_ascii(x,y-h,'l',h,ink,-1);
                display->draw_char_ascii(x+6,y-h,'o',h,ink,-1);
                display->draw_char_ascii(x+12,y-h,'g',h,ink,-1);
                display->draw_vline(left,top+1,bot-1,ink);
                display->draw_vline(left+m[0].w+6,top+1,bot-1,ink);
                display->draw_point(left+1,top,ink);
                display->draw_point(left+m[0].w+5,top,ink);
                display->draw_point(left+1,bot,ink);
                display->draw_point(left+m[0].w+5,bot,ink);
            }
            field(1,x+18,y+drop);
            field(0,left+4,y);
        } else {
            out=operatorBox(c,depth,run,x,y,m,px,py);
        }
        return out;
    }

    Box row(int from, int end, int depth, bool run, int x = 0, int y = 0) {
        const int h = cellHeight(smallFont(depth));
        const bool map=run && (locate || search);
        Box out{0,h,0};
        if (from == end) {
            if (run) {
                if (map) point(from,x,y-h,h,nesting(depth)*2+1);
                if (nesting(depth) && from==cursor) activeSlot=true;
                if (display && nesting(depth))
                    display->draw_rect(x+1,y-h+1,6,h-2,
                        from == cursor ? UI_COL_MATH_SLOT_ACTIVE : UI_COL_MATH_SLOT,
                        from == cursor ? UI_COL_MATH_SLOT_PAPER : -1);
            }
            out.w = nesting(depth) ? 8 : 0;
            return out;
        }
        // When only locating positions, no caller consumes the returned
        // extent; earlier widths still matter, later siblings cannot move
        // the requested caret(s). Keep the shared endpoint for rank ties.
        const int last=run && !display ? (locate ? cursor : search ? search->hi : end) : end;
        for (int i=from; i<end;) {
            if (i>last) return out;
            const char ch=s[i];
            // Each decimal digit is exactly one visible six-pixel cell,
            // quoted or not. Skip shape/token dispatch for a digit run in
            // measure and position-only passes; draw/selection is unchanged.
            if (!display && ch>='0' && ch<='9') {
                int tail=i+1;
                while (tail<end && s[tail]>='0' && s[tail]<='9') ++tail;
                if (map) {
                    const int xx=x+out.w;
                    if (locate) {
                        if (cursor>=i && cursor<tail)
                            point(cursor,xx+(cursor-i)*6,y-h,h,nesting(depth)*2);
                    } else {
                        const int first=maxI(i,search->lo),stop=minI(tail-1,search->hi);
                        for (int q=first;q<=stop;++q)
                            point(q,xx+6*(q-i),y-h,h,nesting(depth)*2);
                    }
                }
                out.w+=(tail-i)*6;
                i=tail;
                continue;
            }
            const bool literal=pairs.quoted(i);
            CalcNaturalSyntax::Call parsed;
            const Shape sh=literal ? Shape{Plain,i+1,0,0,0,0} : shape(i,end,depth,&parsed);
            const int xx = x+out.w;
            if (map) point(i,xx,y-h,h,nesting(depth)*2);
            Box b{6,h,0};
            int next = sh.end;
            if (sh.role == Plain) {
                const auto tok = literal ? CalcNaturalTokens::unicodeAt(s,i) : CalcNaturalTokens::at(s,i);
                const bool atomic=tok.bytes && i+tok.bytes<=end;
                if (atomic) {
                    next = i+tok.bytes;
                    b.w = tok.width();
                }
                if (run && display) {
                    if (selected(i,next)) span(xx,y,b);
                    if (atomic && tok.symbol<ui_math_ink::MATH_SYM_COUNT)
                        drawNaturalSymbol(display,xx,y-h,h,tok.symbol,ink);
                    else if (atomic)
                        for (int k=i;k<next;++k) display->draw_char_ascii(xx+(k-i)*6,y-h,s[k],h,ink,-1);
                    else display->draw_char_ascii(xx,y-h,ch >= 32 && ch <= 126 ? ch : '?',h,ink,-1);
                }
            } else if (sh.role==Call) {
                const auto &c=parsed;
                Box measured[4];
                for (int j=0;j<c.count;++j) measured[j]=measure(c.a[j],c.b[j],callFieldLevel(c.kind,j,depth));
                int16_t px[4],py[4];
                b=callBox(c,depth,run,xx,y,measured,px,py);
                if (run) {
                    for (int j=0;j<c.count;++j)
                        if (projectChild(c.a[j],c.b[j]))
                            row(c.a[j],c.b[j],callFieldLevel(c.kind,j,depth),true,px[j],py[j]);
                    // The denominator repeats the order as ink only. There
                    // is exactly one logical field, selection and cursor.
                    if (display && c.kind==CalcNaturalSyntax::Derivative &&
                        c.count==3 && c.a[2]!=c.b[2])
                        row(c.a[2],c.b[2],(depth+1)|Compact,true,px[3],py[3]);
                }
            } else {
                const int childLevel=(depth+1)|(sh.role==Container ? 0 : Compact);
                const Box a = measure(sh.a,sh.b,childLevel);
                if (sh.role==Container) {
                    const bool rounded=s[i]=='(';
                    const bool stretch=rounded && (a.up>h || a.down);
                    b={a.w+12,maxI(a.up+stretch,h),a.down+stretch};
                    if (run) {
                        if (display) {
                            if (lo<=i && hi>=next) span(xx,y,b);
                            if (a.up<=h && !a.down) {
                                display->draw_char_ascii(xx,y-h,s[i],h,ink,-1);
                                display->draw_char_ascii(xx+b.w-6,y-h,s[next-1],h,ink,-1);
                            } else if (s[i]=='(') {
                                drawOperatorBodyParens(xx+6,y,a);
                            } else {
                                const int l=xx+2,r=xx+b.w-3,t=y-b.up,e=y+b.down-1;
                                const bool brace=s[i]=='{';
                                display->draw_vline(l,t+brace,e-brace,ink);
                                display->draw_vline(r,t+brace,e-brace,ink);
                                display->draw_hline(l+brace,l+2,t,ink);
                                display->draw_hline(r-2,r-brace,t,ink);
                                display->draw_hline(l+brace,l+2,e,ink);
                                display->draw_hline(r-2,r-brace,e,ink);
                                if (brace) {
                                    display->draw_point(l-1,(t+e)/2,ink);
                                    display->draw_point(r+1,(t+e)/2,ink);
                                }
                            }
                        }
                        if (projectChild(sh.a,sh.b))
                            row(sh.a,sh.b,childLevel,true,xx+6,y);
                        if (map) point(next-1,xx+b.w-6,y-h,h,nesting(depth)*2);
                    }
                } else if (sh.role == Fraction || sh.role==FractionGrouped) {
                    const bool grouped=sh.role==FractionGrouped;
                    const int denEnd=sh.d;
                    const Box d = measure(sh.c,denEnd,childLevel);
                    // Match the mathematical axis of the surrounding row.
                    // '+' crosses at baseline-6 in 12 rows and -5 in 8.
                    const int axis = axisFromCellBottom(smallFont(depth));
                    b = {maxI(a.w,d.w)+(grouped ? 14 : 6),
                         a.up+a.down+axis+numeratorGap,d.up+d.down+denominatorGap-axis};
                    if (run) {
                        const int bar = y-axis;
                        const int ax = xx+(b.w-a.w)/2, dx = xx+(b.w-d.w)/2;
                        if (display) {
                            if (lo <= i && hi >= next) span(xx,y,b);
                            const int edge=grouped ? 5 : 1;
                            display->draw_hline(xx+edge,xx+b.w-edge-1,bar,ink);
                            if (grouped) {
                                const int top=y-b.up, bottom=y+b.down-1, right=xx+b.w-1;
                                display->draw_vline(xx,top+1,bottom-1,ink);
                                display->draw_vline(right,top+1,bottom-1,ink);
                                display->draw_point(xx+1,top,ink);
                                display->draw_point(right-1,top,ink);
                                display->draw_point(xx+1,bottom,ink);
                                display->draw_point(right-1,bottom,ink);
                            }
                        }
                        if (projectChild(sh.a,sh.b))
                            row(sh.a,sh.b,childLevel,true,ax,bar-numeratorGap-a.down);
                        if (projectChild(sh.c,denEnd))
                            row(sh.c,denEnd,childLevel,true,dx,bar+denominatorGap+d.up);
                        if (locate) {
                            for (int p=i+1; p<sh.a; ++p)
                                syntaxPoint(p,xx,bar-3,7,nesting(depth)*2+1);
                            for (int p=denEnd+1; p<next; ++p)
                                syntaxPoint(p,xx+b.w-1,bar-3,7,nesting(depth)*2+1);
                            for (int p=sh.b+1; p<sh.c; ++p)
                                syntaxPoint(p,xx+b.w-1,bar-3,7,nesting(depth)*2+1);
                        }
                    }
                } else {
                    const int raise=h/2+1+a.down;
                    b = {a.w+2,a.up+raise,0};
                    if (run) {
                        if (display && lo <= i && hi >= next) span(xx,y,b);
                        if (locate) {
                            for (int p=i+1; p<sh.a; ++p)
                                syntaxPoint(p,xx+1,y-raise-8,8,nesting(depth)*2+1);
                        }
                        if (projectChild(sh.a,sh.b)) {
                            if (search && sh.b==next) {
                                const int oldBare=barePowerEnd;
                                barePowerEnd=next;
                                row(sh.a,sh.b,childLevel,true,xx+1,y-raise);
                                barePowerEnd=oldBare;
                            } else row(sh.a,sh.b,childLevel,true,xx+1,y-raise);
                        }
                    }
                }
            }
            // A proper structural exit has its own horizontal position,
            // even if the rightmost field (e.g. dx) is on the parent axis.
            // Visible ')' / ']' / '}' and grouped fractions already supply
            // this separation and retain their normal character spacing.
            if (sh.role==Call || sh.role==Fraction || sh.role==Power) {
                const int gap=virtualCloseGap(smallFont(depth));
                if (run && display && lo<=i && hi>=next)
                    span(xx+b.w,y,Box(gap,b.up,b.down));
                b.w+=gap;
                if (sh.role==Power && sh.b==next && map) {
                    // A recalled bare power x^2 has no closing byte.
                    // There is only one end, so paint it as the parent
                    // row's exit, not as an invented second edit pose.
                    point(next,xx+b.w,y-h,h,nesting(depth)*2+2);
                }
            }
            i = next;
            out.w += b.w;
            out.up = maxI(out.up,b.up);
            out.down = maxI(out.down,b.down);
        }
        if (map) point(end,x+out.w,y-h,h,nesting(depth)*2);
        return out;
    }
};
}

void calcNaturalBlink(UI_Display *d, const CalcNaturalViewport &v, uint8_t fg, bool on) {
    if (!v.caret_h) return;
    d->beginFrame();
    if (on)
        d->draw_vline(v.caret_x,v.caret_y,v.caret_y+v.caret_h-1,fg);
    else for (int i=0; i<v.caret_h; ++i) d->draw_point(v.caret_x,v.caret_y+i,v.paper[i]);
    d->endFrame();
}

namespace {
void rememberPanel(CalcNaturalViewport *v, int vx,int vy,int vw,int vh,
                   int l,int t,int r,int b,bool simple,int n) {
    v->valid=true; v->simple=simple; v->plain_len=n;
    v->panel_x=vx; v->panel_y=vy; v->panel_w=vw; v->panel_h=vh;
    v->old_l=l; v->old_t=t; v->old_r=r; v->old_b=b;
}

void finish(UI_Display *d,CalcNaturalViewport *v,int cx,int cy,int h,
            int vx,int vy,int vw,int vh,uint8_t fg,bool caret) {
    v->caret_x=cx;
    v->caret_y=maxI(vy,cy);
    v->caret_h=cx>=vx && cx<vx+vw
        ? maxI(0,minI(vy+vh,cy+h)-v->caret_y) : 0;
    for (int i=0; i<v->caret_h; ++i) v->paper[i]=d->pixelAt(cx,v->caret_y+i);
    if (caret && v->caret_h)
        d->draw_vline(cx,v->caret_y,v->caret_y+v->caret_h-1,fg);
    d->resetClip();
    d->endFrame();
}

void restorePlainColumn(UI_Display *d,int x,int y,const uint8_t *paper) {
    for (int from=0;from<12;) {
        const uint8_t color=paper[from];
        int to=from+1;
        while (to<12 && paper[to]==color) ++to;
        d->draw_vline(x,y+from,y+to-1,color);
        from=to;
    }
}

void renderPlain(UI_Display *d, const char *s,int n,int cursor,int vx,int vy,int vw,int vh,
                 uint8_t fg,bool caret,CalcNaturalViewport *v,bool delta) {
    const int oldX=v->x;
    const int maxX=maxI(0,n*6+7-vw);
    const int local=cursor*6+3;
    int pan=clamp(oldX,maxX);
    if (local-pan<3) pan=clamp(local-3,maxX);
    else if (local-pan>vw-3) pan=clamp(local-vw+3,maxX);
    const int oldY=v->y;
    v->x=pan; v->y=0;
    const int x=vx+3-pan, y=vy+maxI(0,(vh-12)/2), cx=x+cursor*6;
    const int newL=maxI(vx,x), newT=y, newR=minI(vx+vw-1,x+n*6+1);
    const int newB=minI(vy+vh-1,y+11);
    int dl=vx,dt=vy,dr=vx+vw-1,db=vy+vh-1;
    if (delta && v->valid && vx==v->panel_x && vy==v->panel_y &&
                            vw==v->panel_w && vh==v->panel_h) {
        // On a stationary plain row, only the two insertion columns change.
        // The previous caret saved the underlying nibbles, including glyph ink.
        // Keep the same bounding transfer as the generic delta pass.
        if (v->simple && oldX==pan && !oldY && v->plain_len==n &&
            v->caret_h==12 && v->caret_y==y && newB==y+11 &&
            cx>=vx && cx<vx+vw && cx!=v->caret_x &&
            !memcmp(v->plain_text,s,n)) {
            d->beginFrame();
            d->setClip(minI(cx,v->caret_x),y,maxI(cx,v->caret_x),y+11);
            restorePlainColumn(d,v->caret_x,y,v->paper);
            if (!caret) {
                // Match the original delta even when the new caret is hidden.
                uint8_t paper[12];
                for (int j=0;j<12;++j) paper[j]=d->pixelAt(cx,y+j);
                restorePlainColumn(d,cx,y,paper);
            }
            finish(d,v,cx,y,12,vx,vy,vw,vh,fg,caret);
            return;
        }
        dl=minI(v->old_l,newL); dr=maxI(v->old_r,newR);
        dt=minI(v->old_t,newT); db=maxI(v->old_b,newB);
        if (v->simple && oldX==pan && !oldY) {
            int same=0;
            while (same<n && same<v->plain_len && s[same]==v->plain_text[same]) ++same;
            dl=maxI(vx,minI(x+same*6,cx));
            if (v->caret_h) dl=minI(dl,v->caret_x);
            if (same==n && same==v->plain_len)
                dr=maxI(cx,v->caret_h ? v->caret_x : cx);
        }
    }
    rememberPanel(v,vx,vy,vw,vh,newL,newT,newR,newB,true,n);
    if (n) memcpy(v->plain_text,s,n);
    d->beginFrame();
    d->setClip(dl,dt,dr,db);
    d->draw_rect(dl,dt,dr-dl+1,db-dt+1,-1,UI_COL_WHITE);
    const int first=maxI(0,(dl-x)/6), last=minI(n-1,(dr-x)/6);
    for (int j=first;j<=last;++j) {
        if (s[j]=='*' || s[j]=='-')
            drawNaturalSymbol(d,x+j*6,y,12,
                s[j]=='*' ? ui_math_ink::MATH_SYM_DOT : ui_math_ink::MATH_SYM_MINUS,fg);
        else d->draw_char_ascii(x+j*6,y,s[j],12,fg,-1);
    }
    finish(d,v,cx,y,12,vx,vy,vw,vh,fg,caret);
}
static void renderRich(UI_Display *d, const char *s, int n,int cursor, int anchor,
                       int split,int vx,int vy,int vw,int vh,uint8_t fg,bool caret,
                       CalcNaturalViewport *v,bool delta,bool strongSelection, CalcNaturalFit fit,void *fitContext) {
    Panel panel(s,n,cursor,anchor);
    if (strongSelection) panel.selectionPaper=UI_COL_FOCUS_BG;
    const int firstEnd=split<0 ? n : split, left=split<0 ? 3 : 10;
    // Measurement depends on text/split, not camera, selection or caret.
    const bool sameText=delta && v->valid && !v->simple && v->rich_split==split+1 &&
                        v->plain_len==n && !memcmp(v->plain_text,s,n);
    const auto box=[&](int i) {
        const auto &b=v->rich_boxes[i]; return Box(b[0],b[1],b[2]);
    };
    const Box first=sameText ? box(0) : panel.row(0,firstEnd,0,false);
    const Box second=sameText ? box(1) : (split<0 ? Box{} : panel.row(split+1,n,0,false));
    const int contentH=first.up+first.down+(split<0 ? 0 : second.up+second.down+3);
    if (fit) {
        const int top=fit(fitContext,contentH);
        vh+=vy-top; vy=top;
    }
    const int contentW=left+maxI(first.w,second.w)+4;
    // Keep the one-line draft on the same axis as the plain fast path.
    // Move just enough for tall structures; keep the balanced equation
    // pair and caret-following scroll for content taller than the panel.
    const int plainBase=12+maxI(0,(vh-12)/2);
    const int y1=split<0 && contentH<=vh
        ? maxI(first.up,minI(plainBase,vh-first.down))
        : first.up+maxI((vh-contentH)/2,0);
    const int y2=y1+first.down+3+second.up;
    panel.locate=true;
    // Only the row containing the cursor contributes a projection point.
    // Selection and painting still visit both rows below.
    if (split<0 || cursor<=split) panel.row(0,firstEnd,0,true,left,y1);
    else panel.row(split+1,n,0,true,left,y2);
    const auto p=panel.place;
    const int lastPanX=v->x,lastPanY=v->y;
    v->x=clamp(v->x,contentW-vw); v->y=clamp(v->y,contentH-vh);
    // A long jump must reveal the symbol beside the caret, not just
    // the caret at the screen edge. Normal in-view movement stays fixed.
    constexpr int context=6;
    if (p.x-v->x<left) v->x=clamp(p.x-left-context,contentW-vw);
    else if (p.x-v->x>vw-3) v->x=clamp(p.x-vw+3+context,contentW-vw);
    if (p.y-v->y<1) v->y=clamp(p.y-1,contentH-vh);
    else if (p.y+p.h-v->y>vh-1) v->y=clamp(p.y+p.h-vh+1,contentH-vh);
    const int oy=vy-v->y, ox=vx-v->x;
    const int newL=clamp((split>=0 ? vx+3 : ox+left)-vx,vw-1)+vx;
    const int newR=clamp(ox+contentW-3-vx,vw-1)+vx;
    const int newT=maxI(vy,minI(oy+y1-first.up,oy+p.y));
    const int newB=minI(vy+vh-1,maxI(oy+(split<0 ? y1+first.down : y2+second.down)-1,oy+p.y+p.h-1));
    const int cx=ox+p.x,cy=oy+p.y;
    const int flags=(panel.activeSlot ? 1 : 0) | (panel.lo!=panel.hi ? 2 : 0);
    const bool samePanel=delta && v->valid && vx==v->panel_x && vy==v->panel_y &&
                         vw==v->panel_w && vh==v->panel_h;
    if (samePanel && sameText && !flags && !v->rich_flags && lastPanX==v->x && lastPanY==v->y &&
        cx>=vx && cx<vx+vw && v->caret_h) {
        // With the same layout and neither selection nor slot focus, the only
        // changed pixels are the old and new carets, even across baselines.
        d->beginFrame();
        d->setClip(vx,vy,vx+vw-1,vy+vh-1);
        {
            d->setClip(v->caret_x,v->caret_y,v->caret_x,v->caret_y+v->caret_h-1);
            UI_Display::RasterBatch old(*d);
            for (int i=0;i<v->caret_h;++i) old.point(v->caret_x,v->caret_y+i,v->paper[i]);
        }
        d->setClip(vx,vy,vx+vw-1,vy+vh-1);
        rememberPanel(v,vx,vy,vw,vh,newL,newT,newR,newB,false,n);
        finish(d,v,cx,cy,p.h,vx,vy,vw,vh,fg,caret);
        return;
    }
    int dl=vx,dt=vy,dr=vx+vw-1,db=vy+vh-1;
    if (samePanel) {
        dl=minI(v->old_l,newL); dr=maxI(v->old_r,newR);
        dt=minI(v->old_t,newT); db=maxI(v->old_b,newB);
    }
    rememberPanel(v,vx,vy,vw,vh,newL,newT,newR,newB,false,n);
    v->rich_flags=flags; v->rich_split=split+1;
    if (!sameText) {
        const Box rows[]={first,second};
        for (int i=0;i<2;++i) {
            v->rich_boxes[i][0]=rows[i].w;
            v->rich_boxes[i][1]=rows[i].up;
            v->rich_boxes[i][2]=rows[i].down;
        }
        if (n) memcpy(v->plain_text,s,n);
    }
    d->beginFrame();
    d->setClip(dl,dt,dr,db);
    d->draw_rect(dl,dt,dr-dl+1,db-dt+1,-1,UI_COL_WHITE);
    if (split>=0) {
        const int top=oy+y1-first.up, bottom=oy+y2+second.down-1;
        d->draw_vline(vx+3,top+1,bottom-1,UI_COL_MUTED);
        d->draw_hline(vx+4,vx+6,top,UI_COL_MUTED);
        d->draw_hline(vx+4,vx+6,bottom,UI_COL_MUTED);
    }
    panel.locate=false;
    panel.display=d;
    panel.ink=fg;
    panel.row(0,firstEnd,0,true,ox+left,oy+y1);
    if (split>=0) panel.row(split+1,n,0,true,ox+left,oy+y2);
    finish(d,v,ox+p.x,oy+p.y,p.h,vx,vy,vw,vh,fg,caret);
}
} // namespace

int calcNaturalVerticalTarget(const char *s,int cursor,int split,int direction,int lo,int hi) {
    if (!s || (direction!=-1 && direction!=1)) return -1;
    int n=0;
    while (n<MaxBytes && s[n]) ++n;
    if (hi<0) hi=n;
    lo=maxI(lo,0);hi=minI(hi,n);
    if (lo>hi) return -1;
    cursor=CalcNaturalTokens::snap(s,n,clamp(cursor,n),false);
    if (split<0 || split>=n) split=-1;
    Panel panel(s,n,cursor,-1);
    const int first=split<0 ? n : split;
    int y2=0;
    const bool crossesRows=split>=0 && minI(lo,cursor)<=split && maxI(hi,cursor)>split;
    if (crossesRows) {
        // The panel's centering/pan adds one common translation. Only the
        // equation rows' relative separation matters to this screen query.
        const Box a=panel.row(0,first,0,false);
        const Box b=panel.row(split+1,n,0,false);
        y2=a.down+3+b.up;
    }
    panel.locate=true;
    if (split>=0 && cursor>split) panel.row(split+1,n,0,true,0,y2);
    else panel.row(0,first,0,true);
    const auto p=panel.place;
    if (!p.h) return -1;
    VerticalSearch search{p.x,caretAxis(p.y,p.h),cursor,lo,hi,direction};
    panel.locate=false;
    panel.search=&search;
    if (lo<=first) panel.row(0,first,0,true);
    if (split>=0 && hi>split) panel.row(split+1,n,0,true,0,y2);
    return search.best;
}

void calcNaturalRender(UI_Display *d,const char *s,int cursor,int anchor,int split,
                       int vx,int vy,int vw,int vh,uint8_t fg,bool caret,
                       CalcNaturalViewport *v,bool delta,bool strongSelection,CalcNaturalFit fit,void *fitContext,bool fitPlain) {
    if (vw<=0 || vh<=0) return;
    int n=0;
    bool simple=anchor<0 || anchor==cursor;
    if (simple) {
        for (;n<MaxBytes && s[n];++n) {
            const unsigned char c=s[n];
            const bool paren=c=='(' || (c==')' &&
                !(n+2<MaxBytes && s[n+1]=='/' && s[n+2]=='('));
            if ((c=='*' && n+1<MaxBytes && s[n+1]=='*') ||
                (c=='!' && n+1<MaxBytes && s[n+1]=='=') ||
                (c=='-' && n+1<MaxBytes && s[n+1]=='>') || !(paren || (c>='0' && c<='9') || c==' ' ||
                  (c>='*' && c<='/') || c=='=' || c=='e' || c=='E' || c=='x' || c=='y' || c=='z' || c=='!')) {
                simple=false;
                break;
            }
        }
    }
    if (!simple) while (n<MaxBytes && s[n]) ++n;
    simple=simple && (split<0 || split>=n);
    cursor=CalcNaturalTokens::snap(s,n,clamp(cursor,n),false);
    if (anchor>=0) anchor=CalcNaturalTokens::snap(s,n,clamp(anchor,n),true);
    if (simple) {
        if (fit && fitPlain) {
            const int top=fit(fitContext,12);
            vh+=vy-top; vy=top;
        }
        renderPlain(d,s,n,cursor,vx,vy,vw,vh,fg,caret,v,delta);
    } else {
        renderRich(d,s,n,cursor,anchor,split>=0 && split<n ? split : -1,
                   vx,vy,vw,vh,fg,caret,v,delta,strongSelection,fit,fitContext);
    }
}
