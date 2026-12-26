#include "CalcNaturalEdit.h"
#include <cstring>
#include "CalcNaturalTokens.h"
#include "CalcClosers.h"
#include "CalcNaturalSyntax.h"
#include "CalcOperatorForm.h"
#include "../../../graphics/UIMathGlyph.h"

namespace CalcNaturalEdit {
namespace {
bool spaces(char c) { return c==' ' || c=='\t'; }
bool digit(char c) { return c >= '0' && c <= '9'; }
bool ident(char c) {
    return digit(c) || (c >= 'A' && c <= 'Z') ||
           (c >= 'a' && c <= 'z') || c == '_' || static_cast<unsigned char>(c) >= 128;
}

using Shape=CalcNaturalSyntax::PairMap;

bool hiddenSyntaxAt(const char *s,const Shape &p,int from,int end,int at,int depth);
bool hiddenByProjection(const char *s,const Shape &p,int at) {
    if (at<0 || at>=p.size) return false;
    int start=at,end=at;
    while (start>0 && s[start-1]!='\n') --start;
    while (end<p.size && s[end]!='\n') ++end;
    return hiddenSyntaxAt(s,p,start,end,at,0);
}

// Calculus operators have a main operand with side fields; contrast
// binomials, fractions, and indexed roots, whose two slots are ordinary
// peers for horizontal editing. Both forms keep their original arity.
enum class SideFields : uint8_t { None, Bounds, Point, Order, Index };
SideFields sideFields(CalcNaturalSyntax::CallKind k) {
    using namespace CalcNaturalSyntax;
    switch (k) {
    case Integral: case Sum: case Product: return SideFields::Bounds;
    case Limit: return SideFields::Point;
    case Derivative: return SideFields::Order;
    case Root: case Surd: case LogBase: return SideFields::Index;
    default: return SideFields::None;
    }
}

bool projectedCall(const char *s,const CalcNaturalSyntax::Call &f) {
    using namespace CalcNaturalSyntax;
    // The Natural renderer uses these same predicates. A different
    // derivative overload is a literal call, not a hidden order slot.
    return f.kind && (f.kind!=Derivative ||
        (calc_operator_form::variableField(s,f.a[1],f.b[1]) &&
         (f.count!=3 || calc_operator_form::orderField(s,f.a[2],f.b[2]))));
}

bool beforeAtom(const char* s, int i) {
    while (i && spaces(s[i-1])) --i;
    return i && (ident(s[i-1]) || s[i-1]==')' || s[i-1]==']');
}

// Backward decimal mantissa, with an identifier boundary.  In x2e-3,
// the sign is subtraction rather than part of a standalone number.
bool afterInterval(const char* s,int at) {
    return at>=2 && s[at-1]=='.' && s[at-2]=='.';
}
int mantissaStart(const char* s,int end) {
    int i=end,digits=0,points=0;
    while (i && (digit(s[i-1]) || s[i-1]=='.') && !afterInterval(s,i)) {
        if (s[--i]=='.') ++points;
        else ++digits;
    }
    return digits && points<=1 && (!i || !ident(s[i-1])) ? i : -1;
}

bool splitsToken(const char* s,int n,int at) {
    if (at<=0 || at>=n) return false;
    const char l=s[at-1],r=s[at];
    if (ident(l) && ident(r)) return true;
    if ((digit(l) && r=='.' && !(at+1<n && s[at+1]=='.')) ||
        (l=='.' && digit(r) && !afterInterval(s,at))) return true;
    const int sign=r=='+' || r=='-' ? at : l=='+' || l=='-' ? at-1 : -1;
    if (sign>=2 && sign+1<n && digit(s[sign+1]) &&
        (s[sign-1]=='e' || s[sign-1]=='E') && mantissaStart(s,sign-1)>=0)
        return true;
    // Protect pairs of bytes that are a single grammar token.
    return (l=='*' && r=='*') || (r=='=' && (l=='!' || l=='=' || l==':' || l=='<' || l=='>')) ||
           (l=='.' && r=='.');
}

int beginAtom(const char* s, const Shape& p, int end) {
    int a=end;
    if (!a || p.quoted(a-1)) return a;
    // Calls and indexed values are one unit. Do not swallow adjacent products.
    while (a && (s[a-1]==')' || s[a-1]==']') && p.pair(a-1)>=0) {
        a=p.pair(a-1);
        if (s[a]=='(') {
            int endId=a;
            while (endId && spaces(s[endId-1])) --endId;
            int id=endId;
            while (id && ident(s[id-1])) --id;
            if (id<endId && !digit(s[id])) a=id;
            break;
        }
    }
    if (a != end) {
        if (s[a]=='[') while (a && ident(s[a-1])) --a;
        return a;
    }
    while (a && (ident(s[a-1]) || s[a-1]=='.') && !afterInterval(s,a)) --a;
    if (a>2 && digit(s[a]) && (s[a-1]=='+' || s[a-1]=='-') &&
        (s[a-2]=='e' || s[a-2]=='E')) {
        const int start=mantissaStart(s,a-2);
        if (start>=0) a=start;
    }
    return a;
}

int skipSpaces(const char* s, int pos) {
    while (pos && spaces(s[pos-1])) --pos;
    return pos;
}

// Factorial binds tighter than power in Giac. A run of bangs only
// belongs to the left operand if there is an actual base before it.
int beginPostfix(const char* s, const Shape& p, int end) {
    if (!end || s[end-1]!='!') return beginAtom(s,p,end);
    int e=end;
    do { e=skipSpaces(s,e-1); } while (e && s[e-1]=='!');
    int a=beginAtom(s,p,e);
    return a==e ? -1 : a;
}

// Giac also accepts ** in original pasted or recalled syntax. Keep
// the two spellings equivalent for operand capture without rewriting it.
int powerBefore(const char* s,int end) {
    if (end && s[end-1]=='^') return end-1;
    if (end>=2 && s[end-1]=='*' && s[end-2]=='*') return end-2;
    return -1;
}
bool powerAfter(const char* s,int i) {
    return s[i]=='^' || (s[i]=='*' && s[i+1]=='*');
}

// The left operand of a new template can already be a complete power.
// Walk its caret chain, but deliberately leave a unary sign on the base
// outside the capture (e.g. -x^2 -> -(x^2)^2, as in the plain -x case).
int beginPower(const char* s, const Shape& p, int end) {
    int a=beginPostfix(s,p,end);
    if (a<0) return -1;
    if (a==end) {
        const int op=skipSpaces(s,end);
        return powerBefore(s,op)>=0 ? -1 : a;
    }
    for (;;) {
        int op=skipSpaces(s,a);
        while (op && (s[op-1]=='+' || s[op-1]=='-')) op=skipSpaces(s,op-1);
        const int power=powerBefore(s,op);
        if (power<0) return a;
        const int baseEnd=skipSpaces(s,power);
        const int base=beginPostfix(s,p,baseEnd);
        // Incomplete power: the template must not reinterpret the draft.
        if (base<0 || base==baseEnd) return -1;
        a=base;
    }
}

// If Giac binds a following factorial/index to this exponent, the view
// shows literal ^(...) syntax. Navigate it as text, not as a raised slot.
bool raisedPower(const char *s,const Shape& p,int a) {
    if (a<=0 || a>=p.size || s[a]!='(' || powerBefore(s,a)<0 || p.pair(a)<=a) return false;
    int t=p.pair(a)+1;
    while (spaces(s[t])) ++t;
    return (s[t]!='!' || s[t+1]=='=') && s[t]!='[' && s[t]!='(' && !ident(s[t]) && !powerAfter(s,t);
}

bool wrappedFraction(const char* s,const Shape& p,int a,int d) {
    return a>0 && s[a-1]=='(' && p.pair(a-1)==d+1 && !beforeAtom(s,a-1);
}

bool frac(const char* s, const Shape& p, int a, int& b, int& c, int& d) {
    if (s[a]!='(' || beforeAtom(s,a) || p.pair(a)<=a) return false;
    b=p.pair(a); c=b+2;
    if (c>=p.size || s[b+1]!='/' || s[c]!='(' || p.pair(c)<=c) return false;
    d=p.pair(c);
    if (wrappedFraction(s,p,a,d)) return true;
    // The viewport renders an unwrapped fraction in 2D only when the
    // denominator is not bound to a postfix, power, or implicit product.
    const int prev=skipSpaces(s,a);
    int tail=d+1;
    while (spaces(s[tail])) ++tail;
    const char after=s[tail];
    return (!prev || (s[prev-1]!='/' && powerBefore(s,prev)<0)) &&
           !powerAfter(s,tail) && after!='!' && after!='[' && after!='(' && !ident(after);
}
}

bool insert(char* s, int cap, int& pos, Kind k, int select, Insertion* metadata) {
    if (cap<=0) return false;
    Shape p(s);
    if (p.size>Shape::Max || pos<0 || pos>p.size || select>p.size ||
        p.quoted(pos)) return false;
    int a=pos, b=pos, operandEnd=pos;
    if (select>=0 && select!=pos) {
        if (p.quoted(select)) return false;
        if (select<pos) a=select;
        else b=select;
        operandEnd=b;
    } else if (k==Kind::Fraction || k==Kind::Power || k==Kind::Square || k==Kind::Factorial) {
        operandEnd=skipSpaces(s,b);
        a=beginPower(s,p,operandEnd);
        if (a<0) return false;
        if (a==operandEnd) a=b;
        if (afterInterval(s,a) && a>=3 && s[a-3]=='.') return false;
    }
    // Wrap complete syntax only: no splitting identifiers or borrowing paired
    // delimiters whose other end is outside the explicitly selected operand.
    if (splitsToken(s,p.size,a) || (a!=b && splitsToken(s,p.size,b))) return false;
    // In raw input f(...) can be a call and 2(...) can be implicit
    // multiplication, including an exponent-specific Giac grammar path.
    // Never insert a structure between the two halves: explicit * or a
    // selection of the whole term disambiguates the user's intent.
    int following=b;
    while (spaces(s[following])) ++following;
    const char after=s[following];
    if ((after=='(' || ident(after)) && beforeAtom(s,b)) return false;
    // With no left operand, inserting a template ahead of an existing
    // value would splice, for example, the 2 of square into "12".
    // The user can select that value explicitly instead.
    if (a==b && (ident(after) || (after && (std::strchr(".([{",after) || after=='\"' || after=='`')))) return false;
    if (a!=b) {
        for (int i=a; i<b; ++i)
            if (!p.quoted(i) && (s[i]=='(' || s[i]==')' || s[i]=='[' ||
                                 s[i]==']' || s[i]=='{' || s[i]=='}') &&
                (p.pair(i)<a || p.pair(i)>=b)) return false;
    }
    const bool empty=a==b;
    const bool group=a!=beginPostfix(s,p,operandEnd) || empty;
    const char *left="", *right="";
    int cursor=-1;
    switch (k) {
        case Kind::Fraction: left="(("; right=")/())"; cursor=empty?a+2:b+5; break;
        case Kind::Power: left=group?"(":""; right=group?")^()":"^()"; cursor=empty?a+1:b+(group?4:2); break;
        case Kind::Square: left=group?"(":""; right=group?")^2":"^2"; if (empty) cursor=a+1; break;
        case Kind::Root: left="sqrt("; right=")"; if (empty) cursor=a+5; break;
        case Kind::Abs: left="abs("; right=")"; if (empty) cursor=a+4; break;
        case Kind::Factorial: left=group && !empty?"(":""; right=group && !empty?")!":"!"; break;
        case Kind::Parens: left="("; right=")"; if (empty) cursor=a+1; break;
    }
    // Inserting a square/raised field BEFORE an existing postfix or
    // right-associative power changes that suffix's base, not its exponent.
    // One outer group keeps the visual edit intact. Original text is not
    // normalized when it is recalled, pasted, or merely navigated.
    if (k==Kind::Power || k==Kind::Square) {
        const int next=following;
        if (powerAfter(s,next) || s[next]=='[' || (s[next]=='!' && s[next+1]!='=')) {
            left=group?"((":"(";
            right=k==Kind::Power ? (group?")^())":"^())") : (group?")^2)":"^2)");
            if (cursor>=0) ++cursor;
        }
    }
    const int l=std::strlen(left), r=std::strlen(right);
    // Refuse to create accidental juxtaposition that Giac may parse differently.
    if ((a!=b || k==Kind::Fraction) && beforeAtom(s,a)) return false;
    if (p.size+l+r>=cap || p.size+l+r>Shape::Max) return false;
    std::memmove(s+b+l+r,s+b,p.size-b+1);
    std::memmove(s+a+l,s+a,b-a);
    std::memcpy(s+a,left,l); std::memcpy(s+b+l,right,r);
    pos=cursor>=0?cursor:b+l+r;
    if (metadata) *metadata={a,b,l,r};
    return true;
}

namespace {
// Centered, single-baseline fraction fields use the same advances as the
// rich renderer. Never return the interior of a compressed constant token.
// Multilevel/quoted fields retain structural navigation rather than guessing.
int flatWidth(const char *s,int a,int b,int stop,int *at,int target,int *best) {
    int w=0, distance=32767;
    for (int i=a;;) {
        if (i==stop) *at=w;
        int dx=w-target; if (dx<0) dx=-dx;
        if (dx<distance) { distance=dx; *best=i; } // ties go left
        if (i==b) break;
        char ch=s[i];
        if (ch=='(' || ch==')' || ch=='[' || ch=='{' || ch=='^' || (ch=='*' && s[i+1]=='*') || ch=='"' || ch=='`') return -1;
        const auto t=CalcNaturalTokens::at(s,i);
        if (t.bytes && i+t.bytes<=b) {
            i+=t.bytes;
            w+=t.width();
        } else { ++i; w+=6; }
    }
    return a==b ? 8 : w;
}
int across(const char* s,int a,int b,int c,int d,int pos) {
    if (c==d) return c;
    const int simple=c+pos-a<d ? c+pos-a : d;
    // An unfilled source has no chosen column yet. Keep the established
    // first-editable-position rule; only a populated source has an anchor.
    if (a==b) return c;
    int px=-1,ignore=-1,nearest=c;
    const int w=flatWidth(s,a,b,pos,&px,0,&ignore);
    if (w<0 || px<0) return simple;
    const int v=flatWidth(s,c,d,-1,&ignore,0,&nearest);
    if (v<0) return simple;
    const int bar=(w>v?w:v)+6;
    flatWidth(s,c,d,-1,&ignore,px+(bar-w)/2-(bar-v)/2,&nearest);
    return nearest;
}
}
int move(const char* s, int pos, int dir) {
    if (!std::strchr(s,'(')) return -1;
    Shape p(s);
    if (p.size>Shape::Max || pos<0 || pos>p.size || !dir) return -1;
    for (int a=pos-1; a>=0; --a) {
        using namespace CalcNaturalSyntax;
        const Call c=call(s,p,a,p.size);
        if (!projectedCall(s,c) || c.count<2 || c.end<=pos) continue;
        static constexpr int8_t y[][4]={
            {0,0,0,0},{0,0,0,0},{0,0,0,0},
            {0,-1,0,0}, {0,-1,0,0}, {-1,1,0,0}, {0,1,0,0},
            {0,0,1,-1}, {0,1,1,-1}, {0,1,1,-1}, {0,1,1,-1}, {0,1,-1,0}
        };
        for (int i=0;i<c.count;++i) if (pos>=c.a[i] && pos<=c.b[i]) {
            int best=-1,distance=4;
            for (int j=0;j<c.count;++j) {
                const int d=(y[c.kind][j]-y[c.kind][i])*dir;
                // A bound or approach point shares the variable's
                // row. Direction from the body prefers the numeric
                // limit/point, not the prefilled variable beside it.
                if (d>0 && (d<distance || (d==distance && i==0 && j==2 &&
                    (sideFields(c.kind)==SideFields::Bounds || sideFields(c.kind)==SideFields::Point)))) {
                    distance=d;best=j;
                }
            }
            if (best>=0) return across(s,c.a[i],c.b[i],c.a[best],c.b[best],pos);
        }
    }
    for (int a=pos-1; a>=0; --a) {
        int b,c,d;
        if (frac(s,p,a,b,c,d)) {
            if (dir>0 && pos<=b) {
                return across(s,a+1,b,c+1,d,pos);
            }
            if (dir<0 && pos>c && pos<=d) {
                return across(s,c+1,d,a+1,b,pos);
            }
        }
        if (dir>0 && p.pair(a)>=pos && raisedPower(s,p,a))
            return powerBefore(s,a);
    }
    const int open=pos+(s[pos]=='^' ? 1 : 2);
    if (dir<0 && powerAfter(s,pos) && raisedPower(s,p,open))
        return open+1;
    return -1;
}

namespace {
int linkedBoundary(const char *s,const Shape &p,int pos,int dir) {
    for (int a=0; a<p.size; ++a) {
        using namespace CalcNaturalSyntax;
        const Call f=call(s,p,a,p.size);
        if (projectedCall(s,f)) {
            if (dir>0) {
                if (pos==f.start) return f.a[0];
                for (int j=0;j<f.count;++j)
                    if (pos==f.b[j]) return j+1<f.count ? f.a[j+1] : f.end;
            } else {
                if (pos==f.end) return f.b[f.count-1];
                for (int j=0;j<f.count;++j)
                    if (pos==f.a[j]) return j ? f.b[j-1] : f.start;
            }
        }
        int b,c,d;
        if (frac(s,p,a,b,c,d)) {
            const bool outer=wrappedFraction(s,p,a,d);
            const int start=a-(outer?1:0), end=d+1+(outer?1:0);
            if (dir>0) {
                if (pos==start) return a+1;
                if (pos==b) return c+1;
                if (pos==d) return end;
            } else {
                if (pos==end) return d;
                if (pos==c+1) return b;
                if (pos==a+1) return start;
            }
        }
        if (p.pair(a)<=a || s[a]!='(') continue;
        const int end=p.pair(a)+1;
        int start=-1;
        if (raisedPower(s,p,a)) start=powerBefore(s,a);
        if (start<0) continue;
        if (dir>0) {
            if (pos==start) return a+1;
            if (pos==end-1) return end;
        } else {
            if (pos==end) return end-1;
            if (pos==a+1) return start;
        }
    }
    return -1;
}
}
int horizontal(const char* s, int pos, int dir, int length) {
    if (length<0) length=std::strlen(s);
    if (length>Shape::Max || pos<0 || pos>length || !dir) return -1;
    const int target=pos+dir;
    if (target>=0 && target<=length) {
        const int snapped=CalcNaturalTokens::snap(s,length,target,dir<0);
        // For **(...) prefer structural navigation into its raised slot.
        if (snapped!=target && !(dir>0 && s[pos]=='*' && s[pos+1]=='*' && s[pos+2]=='('))
            return snapped;
    }
    if (dir>0) {
        const char ch=s[pos];
        if (ch!='(' && ch!=')' && ch!='^' && !(ch=='*' && s[pos+1]=='*') &&
            ch!='s' && ch!='a' && ch!='r' && ch!='c' && ch!='b' &&
            ch!='l' && ch!='i' && ch!='p' && ch!='d' && ch!=',') return -1;
    } else {
        if (!pos || (s[pos-1]!='(' && s[pos-1]!=')' && s[pos-1]!=',')) return -1;
    }
    const Shape p(s,length);
    const int linked=linkedBoundary(s,p,pos,dir);
    // A recognized shape can still be printed literally at the
    // renderer's depth limit. Never skip its visible spelling.
    if (linked>=0 && hiddenByProjection(s,p,dir>0 ? pos : pos-1)) return linked;
    return target>=0 && target<=length && target!=CalcNaturalTokens::snap(s,length,target,dir<0)
        ? CalcNaturalTokens::snap(s,length,target,dir<0) : -1;
}

namespace {
bool fieldRequired(const char *s,const Shape &p,int start) {
    if (!start || (s[start-1]!='(' && s[start-1]!=',')) return false;
    for (int i=start-1;i>=0;--i) {
        const auto f=CalcNaturalSyntax::call(s,p,i,p.size);
        if (!f.kind || f.end<=start) continue;
        for (int j=0;j<f.count;++j) if (f.a[j]==start) {
            int q=start;
            while (q<f.b[j] && spaces(s[q])) ++q;
            return q==f.b[j];
        }
    }
    return false;
}

bool required(const char* s, const Shape& p, int a) {
    const int end=p.pair(a);
    if (s[a]!='(' || end<=a) return false;
    for (int i=a+1; i<end; ++i)
        if (!spaces(s[i])) return false;
    if (!beforeAtom(s,a)) return true;
    // Only the built-in unary keypad commands always need an argument.
    // Do not reject user programs that intentionally take zero arguments.
    int e=a;
    while (e && spaces(s[e-1])) --e;
    int b=e;
    while (b && ident(s[b-1])) --b;
    static const char* const unary[]={
        "sqrt","abs","sin","cos","tan","asin","acos","atan","exp","ln","log10"
    };
    for (const char* name : unary)
        if (static_cast<int>(std::strlen(name))==e-b &&
            !std::memcmp(s+b,name,e-b)) return true;
    return false;
}
}

bool operatorTemplate(const char *s,int length) {
    if (length<7 || length>Shape::Max ||
        (s[0]!='i' && s[0]!='s' && s[0]!='p' && s[0]!='l' && s[0]!='d' && s[0]!='r')) return false;
    const Shape p(s,length);
    const auto f=CalcNaturalSyntax::call(s,p,0,length);
    return f.end==length && sideFields(f.kind)!=SideFields::None;
}

VerticalScope navigationScope(const char *s,int length,int cursor,int dir,const EntryMarks &entry,
                              int &lo,int &hi,int &initial,bool allowInnerEdge) {
    using namespace CalcNaturalSyntax;
    using Scope=VerticalScope;
    initial=-1;
    if (length>Shape::Max || cursor<0 || cursor>length || !dir) return Scope::None;
    const char ch=s[cursor];
    const bool aheadPower=dir<0 && powerAfter(s,cursor);
    const bool follows=aheadPower || ch=='(' || ch=='a' || ch=='b' || ch=='c' || ch=='d' ||
        ch=='i' || ch=='l' || ch=='p' || ch=='r' || ch=='s';
    if (!std::memchr(s,'(',follows ? length : cursor)) return Scope::None;
    const Shape p(s,length);
    if (p.quoted(cursor)) return Scope::None;
    struct Range { int a,b; } preceding{-1,-1}, following{-1,-1};
    if (aheadPower) {
        const int open=cursor+(ch=='^' ? 1 : 2);
        if (raisedPower(s,p,open)) following={open+1,p.pair(open)};
    } else if (ch=='(') {
        int b,c,d;
        if (frac(s,p,cursor+1,b,c,d) && wrappedFraction(s,p,cursor+1,d))
            following={dir<0 ? cursor+2 : c+1,dir<0 ? b : d};
    }
    const auto nearestEdge=[&]() {return preceding.a>=0 ? preceding : following;};
    const auto applyEdge=[&](Range edge) {lo=edge.a;hi=edge.b;};
    const auto remember=[&](int start,int end,int a,int b) {
        if (end==cursor && preceding.a<0) preceding={a,b};
        if (start==cursor && following.a<0) following={a,b};
    };
    for (int i=follows ? cursor : cursor-1;i>=0;--i) {
        const auto f=call(s,p,i,length);
        if (projectedCall(s,f)) {
            const auto side=sideFields(f.kind);
            if (cursor>=f.a[0] && cursor<f.end) {
                int field=-1;
                for (unsigned j=0;j<f.count;++j)
                    if (cursor>=f.a[j] && cursor<=f.b[j]) {field=int(j);break;}
                if (field>=0) {
                    const auto edge=nearestEdge();
                    if (allowInnerEdge && edge.a>=0) {applyEdge(edge);return Scope::InnerEdge;}
                    lo=f.a[0]; hi=f.end-1;
                    // Aligned bounds form one column, including round trips.
                    if (f.count==4 && side==SideFields::Bounds &&
                        ((field==2 && dir<0) || (field==3 && dir>0))) {
                        const int sibling=5-field;
                        lo=f.a[sibling]; hi=f.b[sibling];
                    } else if (entry.has(f.start)) initial=move(s,cursor,dir);
                    return Scope::Field;
                }
            }
            if (cursor==f.start || cursor==f.end) {
                // Use the displayed semantic lane, not a superscript nested
                // in the body or the first argument in serialization order.
                int slot=-1;
                if (side==SideFields::Bounds && f.count==4) slot=dir<0 ? 3 : 2;
                else if (side==SideFields::Point) slot=dir<0 ? (f.count==4 ? 3 : -1) : 2;
                else if (side==SideFields::Order) slot=dir<0 ? (f.count==3 ? 2 : -1) : 1;
                else if (side==SideFields::Index && (dir<0)!=(f.kind==LogBase)) slot=1;
                else if (f.kind==Binomial) slot=dir<0 ? 0 : 1;
                if (slot>=0) remember(f.start,f.end,f.a[slot],f.b[slot]);
            }
        }
        int b,c,d;
        // A wrapped fraction begins one byte before its internal opener.
        if (frac(s,p,i,b,c,d)) {
            if ((cursor>i && cursor<=b) || (cursor>c && cursor<=d)) {
                const auto edge=nearestEdge();
                if (allowInnerEdge && edge.a>=0) {applyEdge(edge);return Scope::InnerEdge;}
                lo=i+1; hi=d;
                return Scope::Field;
            }
            if (i==cursor || d+1==cursor || d+2==cursor) {
                const int extra=wrappedFraction(s,p,i,d) ? 1 : 0;
                remember(i-extra,d+1+extra,dir<0 ? i+1 : c+1,dir<0 ? b : d);
            }
        }
        if (s[i]=='(' && p.pair(i)>=cursor-1 && raisedPower(s,p,i)) {
            const int close=p.pair(i);
            if (i<cursor && close>=cursor) {
                const auto edge=nearestEdge();
                if (allowInnerEdge && edge.a>=0) {applyEdge(edge);return Scope::InnerEdge;}
                lo=powerBefore(s,i); hi=close+1;
                return Scope::Field;
            }
            if (dir<0) remember(powerBefore(s,i),close+1,i+1,close);
        }
    }
    // Same boundary may end one term and start another. Follow the term
    // just exited before considering a new one: no skipped whole term.
    const auto edge=nearestEdge();
    if (edge.a>=0) {applyEdge(edge);return Scope::Edge;}
    return Scope::None;
}

int operatorBoundary(const char* s,int length,int cursor,int dir,bool visual,
                     const EditorClosers *generated,EntryMarks *entry) {
    if (length>Shape::Max || cursor<1 || cursor>length || !dir ||
        (dir>0 ? s[cursor]!=',' && !(visual && s[cursor]==')') : s[cursor-1]!=')' &&
         !(visual && (s[cursor]==',' || s[cursor-1]==',' || s[cursor-1]=='('))) ||
        !std::memchr(s,'(',cursor)) return -1;
    Shape pairs(s,length);
    using namespace CalcNaturalSyntax;
    if (pairs.quoted(dir>0 ? cursor : cursor-1)) return -1;
    const auto populated=[&](const Call &f,int n) {
        int a=f.a[n], b=f.b[n];
        while (a<b && spaces(s[a])) ++a;
        return a<b;
    };
    // Find the nearest real owner of the particular boundary, rather
    // than make the inner call hide an outer one ending at the same byte.
    for (int i=cursor-4;i>=0;--i) {
        const char lead=s[i];
        if ((lead!='i' && lead!='s' && lead!='p' && lead!='l' && lead!='d' && lead!='r') ||
            (i && s[i-1]=='.')) continue;
        const Call f=call(s,pairs,i,length);
        if (!projectedCall(s,f)) continue;
        const auto side=sideFields(f.kind);
        if (side==SideFields::None) continue;
        if (visual && !hiddenByProjection(s,pairs,f.start)) continue;
        // Linear hand-typed and recalled calls use ordinary byte motion.
        // Only a proven generated optional comma opts in a Linear
        // template; an auto-matched closing parenthesis alone is not proof.
        if (!visual) {
            const int optional=f.kind==Derivative && f.count==3 ? f.b[1] :
                f.kind==Integral && f.count==4 ? f.b[1] :
                f.kind==Limit && f.count==4 ? f.b[2] : -1;
            if (optional<0 || !generated || !generated->has(optional)) continue;
        }
        const bool revisit=visual && entry && !entry->has(f.start);
        const int body=0, variable=1, firstSide=2;
        const bool differential=f.kind==Integral;
        const auto exterior=[&]() {
            if (entry) entry->leave(f.start);
            return int(f.end);
        };
        if (dir<0) {
            if (cursor==f.end) {
                if (visual && entry) {
                    entry->leave(f.start);
                    const bool neededIndex=side==SideFields::Index && !populated(f,variable);
                    return f.b[differential || neededIndex ? variable : body];
                }
                if (f.count<=2) return f.b[variable];
                if (side==SideFields::Bounds && populated(f,firstSide) && !populated(f,3))
                    return f.b[3];
                return f.b[firstSide];
            }
            if (revisit) {
                if (differential && cursor==f.a[variable]) return f.b[body];
                if (cursor==f.a[body]) return side==SideFields::Index ? f.b[variable] :
                                                     f.count>2 ? f.b[firstSide] : f.start;
                if (side==SideFields::Index && cursor==f.a[variable]) return f.start;
                if (f.count>2 && cursor==f.a[firstSide])
                    return differential || side==SideFields::Order ? f.start : f.b[variable];
                continue;
            }
            // First pass: one Left from the completed body starts its
            // optional side-field entry. Within the body Left still edits.
            if (visual && f.count>2) {
                if (cursor==f.b[body] && populated(f,body)) return f.b[firstSide];
                if (cursor==f.a[firstSide]) return f.a[body];
            }
            continue;
        }
        if (cursor==f.b[body]) {
            if (revisit && differential) return f.a[variable];
            return populated(f,body) && populated(f,variable) ? exterior() : f.a[variable];
        }
        if (revisit && side==SideFields::Index && cursor==f.b[variable])
            return f.a[body];
        if (cursor==f.b[variable] && populated(f,variable) && f.count>2)
            return revisit && !differential ? f.a[firstSide] : exterior();
        if (revisit && f.count>2 && cursor==f.b[firstSide])
            return side==SideFields::Point && f.count==4 ? f.a[3] : f.a[body];
        if (side==SideFields::Bounds && f.count==4 && cursor==f.b[firstSide])
            return f.a[3];
        if (visual && cursor==f.b[f.count-1])
            return revisit && f.count>2 ? f.a[body] : exterior();
    }
    return -1;
}

int firstRequired(const char* s,const EditorClosers *omit) {
    if (!std::strchr(s,'(')) return -1;
    Shape p(s);
    if (p.size>Shape::Max) return -1;
    for (int a=0; a<p.size; ++a)
        if ((!omit || !omit->has(a)) && (required(s,p,a) || fieldRequired(s,p,a+1))) return a+1;
    return -1;
}

int nextSlot(const char* s, int pos) {
    if (!std::strchr(s,'(')) return -1;
    Shape p(s);
    if (p.size>Shape::Max || pos<0 || pos>p.size) return -1;
    for (int a=pos; a<p.size; ++a)
        if (required(s,p,a) || fieldRequired(s,p,a+1)) return a+1;
    for (int a=0; a<pos; ++a)
        if (required(s,p,a) || fieldRequired(s,p,a+1)) return a+1;
    return -1;
}

int completeAtomStart(const char *s,int pos,int length) {
    if (length>Shape::Max || pos<=0 || pos>length || splitsToken(s,length,pos)) return -1;
    const char last=s[pos-1];
    const bool closed=last==')' || last==']' || last=='}';
    const bool postfix=last=='!' && s[pos]!='=';
    // A plain digit/identifier should not allocate and scan a pair map.
    // Only a possible exponent on this line can make it a complete shape.
    if (!closed && !postfix) {
        int i=pos;
        while (i && (ident(s[i-1]) || s[i-1]=='.') && !afterInterval(s,i)) --i;
        if (i==pos) return -1;
        if (i>2 && digit(s[i]) && (s[i-1]=='+' || s[i-1]=='-') &&
            (s[i-2]=='e' || s[i-2]=='E')) {
            const int mantissa=mantissaStart(s,i-2);
            if (mantissa>=0) i=mantissa;
        }
        int op=skipSpaces(s,i);
        while (op && (s[op-1]=='+' || s[op-1]=='-')) op=skipSpaces(s,op-1);
        if (powerBefore(s,op)<0) return -1;
    }
    const int following=[&]() {
        int i=pos;
        while (i<length && spaces(s[i])) ++i;
        return i;
    }();
    if (powerAfter(s,following) || s[following]=='[' || s[following]=='(' ||
        (s[following]=='!' && s[following+1]!='=')) return -1;
    const Shape pairs(s,length);
    if (pairs.quoted(pos-1)) return -1;

    int start=beginPower(s,pairs,pos);
    if (closed) {
        const int open=pairs.pair(pos-1);
        if (open<0) return -1;
        if (last=='}') start=open;
        // An unwrapped natural fraction begins at the numerator, not
        // the denominator. The keypad usually emits an outer group.
        if (last==')' && open>=2 && s[open-1]=='/' && s[open-2]==')') {
            const int a=pairs.pair(open-2);
            int b,c,d;
            if (a>=0 && frac(s,pairs,a,b,c,d) && d==pos-1)
                start=a-(wrappedFraction(s,pairs,a,d) ? 1 : 0);
        }
    } else if (!postfix && start>=beginPostfix(s,pairs,pos)) return -1;
    if (start<0 || start>=pos || splitsToken(s,length,start) ||
        std::memchr(s+start,'\n',pos-start)) return -1;
    return start;
}

int backspaceTarget(const char *s,int pos,int length) {
    if (pos<=0 || pos>length || length>Shape::Max ||
        (s[pos-1]!=')' && s[pos-1]!=',')) return pos;
    const Shape pairs(s,length);
    // Structural wrappers are transparent to DEL. A comma only crosses
    // one field; don't skip another empty field or lose its delimiter.
    do {
        const int next=linkedBoundary(s,pairs,pos,-1);
        if (next<0 || next>=pos || std::memchr(s+next,'\n',pos-next)) break;
        pos=next;
    } while (pos>0 && s[pos-1]==')');
    return pos;
}

namespace {
// Mirror CalcNaturalView::Panel::shape() and MaxDepth so backspace protects
// only delimiters/names that are actually hidden by a 2D projection.
bool hiddenSyntaxAt(const char *s,const Shape &p,int from,int end,int at,int depth) {
    if (depth>=5) return false;
    for (int i=from;i<end;) {
        if (p.quoted(i)) {
            if (i==at) return false;
            ++i;
            continue;
        }
        const char ch=s[i];
        const int close=p.pair(i);
        if ((ch=='[' || ch=='{') && close>i+1 && close<end) {
            if (at==i || at==close) return false;
            if (at>i && at<close) return hiddenSyntaxAt(s,p,i+1,close,at,depth+1);
            i=close+1;
            continue;
        }
        if (ch=='(') {
            int prev=i-1;
            while (prev>=0 && spaces(s[prev])) --prev;
            const bool isCall=prev>=0 && (calcSymbolByte(s[prev]) || s[prev]==')' || s[prev]==']');
            if (!isCall && i+1<end && s[i+1]=='(' && close>i && close<end) {
                const int a=p.pair(i+1), open=a+2;
                if (a>i+1 && open<close && s[a+1]=='/' && s[open]=='(') {
                    const int d=p.pair(open);
                    if (d>open && d+1==close) {
                        if (at>=i && at<=close) {
                            if (at>=i+2 && at<a) return hiddenSyntaxAt(s,p,i+2,a,at,depth+1);
                            if (at>=open+1 && at<d) return hiddenSyntaxAt(s,p,open+1,d,at,depth+1);
                            return true;
                        }
                        i=close+1;
                        continue;
                    }
                }
            }
            if (!isCall && close>i && close<end &&
                !(prev>=0 && (s[prev]=='/' || s[prev]=='^' ||
                  (prev>0 && s[prev]=='*' && s[prev-1]=='*')))) {
                const int open=close+2;
                if (open<end && s[close+1]=='/' && s[open]=='(') {
                    const int d=p.pair(open);
                    if (d>open && d<end) {
                        int postfix=d+1;
                        while (postfix<end && spaces(s[postfix])) ++postfix;
                        if (postfix==end || (s[postfix]!='^' && s[postfix]!='!' &&
                            s[postfix]!='[' && s[postfix]!='(' &&
                            !(s[postfix]=='*' && postfix+1<end && s[postfix+1]=='*') &&
                            !calcSymbolByte(s[postfix]))) {
                            if (at>=i && at<=d) {
                                if (at>=i+1 && at<close) return hiddenSyntaxAt(s,p,i+1,close,at,depth+1);
                                if (at>=open+1 && at<d) return hiddenSyntaxAt(s,p,open+1,d,at,depth+1);
                                return true;
                            }
                            i=d+1;
                            continue;
                        }
                    }
                }
            }
            if (close>i+1 && close<end) {
                if (at==i || at==close) return false;
                if (at>i && at<close) return hiddenSyntaxAt(s,p,i+1,close,at,depth+1);
                i=close+1;
                continue;
            }
            if (i==at) return false;
            ++i;
            continue;
        }
        if (ch=='^' || (ch=='*' && i+1<end && s[i+1]=='*')) {
            const int operand=i+(ch=='^' ? 1 : 2);
            if (operand<end && s[operand]=='(') {
                const int pclose=p.pair(operand);
                if (pclose>operand && pclose<end) {
                    int tail=pclose+1;
                    while (tail<end && spaces(s[tail])) ++tail;
                    if (tail==end || ((s[tail]!='!' || (tail+1<end && s[tail+1]=='=')) &&
                        s[tail]!='[' && s[tail]!='^' && s[tail]!='(' && !calcSymbolByte(s[tail]) &&
                        !(s[tail]=='*' && tail+1<end && s[tail+1]=='*'))) {
                        if (at>=i && at<=pclose) {
                            if (at>=operand+1 && at<pclose)
                                return hiddenSyntaxAt(s,p,operand+1,pclose,at,depth+1);
                            return true;
                        }
                        i=pclose+1;
                        continue;
                    }
                }
            }
            if (i==at) return false;
            ++i;
            continue;
        }
        if (ch=='s' || ch=='a' || ch=='r' || ch=='c' || ch=='b' ||
            ch=='l' || ch=='p' || ch=='i' || ch=='d') {
            const auto f=CalcNaturalSyntax::call(s,p,i,end);
            if (projectedCall(s,f)) {
                if (at>=f.start && at<f.end) {
                    for (unsigned j=0;j<f.count;++j)
                        if (at>=f.a[j] && at<f.b[j])
                            return hiddenSyntaxAt(s,p,f.a[j],f.b[j],at,depth+1);
                    return true;
                }
                i=f.end;
                continue;
            }
        }
        if (i==at) return false;
        ++i;
    }
    return false;
}
}

bool protectedBackspace(const char *s,int pos,int length) {
    if (pos<=0 || pos>length || length>Shape::Max) return false;
    const int at=pos-1;
    // All hidden named forms consist exclusively of lowercase letters;
    // fraction/power scaffolding adds only (, ), comma, /, ^ and *.
    // Don't rebuild the pair map for a number or another visible glyph.
    const char ch=s[at];
    if (!((ch>='a' && ch<='z') || ch=='(' || ch==')' || ch==',' ||
          ch=='/' || ch=='^' || ch=='*')) return false;
    if (!std::memchr(s,'(',length)) return false;
    int rowStart=at;
    while (rowStart>0 && s[rowStart-1]!='\n') --rowStart;
    int rowEnd=at;
    while (rowEnd<length && s[rowEnd]!='\n') ++rowEnd;
    const int rowLen=rowEnd-rowStart;
    if (!std::memchr(s+rowStart,'(',rowLen)) return false;
    const Shape p(s+rowStart,rowLen);
    return hiddenSyntaxAt(s+rowStart,p,0,rowLen,at-rowStart,0);
}

int backspaceBytes(const char *s,int pos) {
    if (pos<1) return 0;
    const int atom=CalcNaturalTokens::before(s,pos);
    const int off=pos-(atom ? atom : 1);
    const int op=powerBefore(s,off);
    if (op>=0 && ident(s[off]) && static_cast<unsigned char>(s[off])<128 &&
        s[off]!='_' && !ident(s[pos]) && s[pos]!='.' &&
        (s[pos]!='!' || s[pos+1]=='=') && s[pos]!='[' && s[pos]!='(' &&
        !powerAfter(s,pos) && !calcConstQuoteBefore(s,op))
        return pos-op;  // do not leave ^ or ** with no exponent
    return atom;
}

bool unwrap(char* s,int& pos,Unwrap *edit) {
    Shape p(s);
    if (p.size>Shape::Max || pos<=0 || pos>p.size) return false;
    for (int a=pos-1; a>=0; --a) {
        int b,c,d;
        // Backspace at a fresh denominator restores the numerator. Populated
        // denominators aren't discarded by this shortcut.
        if (frac(s,p,a,b,c,d) && c+1==d && (pos==d || (a+1==b && pos==b))) {
            const bool outer=wrappedFraction(s,p,a,d);
            const int start=a-(outer?1:0), end=d+1+(outer?1:0);
            if (std::memchr(s+start,'\n',end-start)) return false;
            const int length=b-a-1;
            // Outside a stand-alone fraction the numerator occupies one
            // operand position. Keep parentheses around compound content.
            const bool group=length && (start || end<p.size) &&
                             beginAtom(s,p,b)!=a+1;
            const int gap=group ? 1 : 0;
            if (edit) *edit={start,a+1,b,end,gap};
            std::memmove(s+start+gap,s+a+1,length);
            if (group) {s[start]='(';s[start+length+1]=')';}
            pos=start+length+2*gap;
            std::memmove(s+pos,s+end,p.size-end+1);
            return true;
        }
    }
    if (pos<p.size && s[pos-1]=='(' && p.pair(pos-1)==pos) {
        int a=pos-1;
        const int op=powerBefore(s,a);
        const bool power=op>=0;
        if (power) a=op;
        else if (a>=4 && !std::memcmp(s+a-4,"sqrt",4) && !beforeAtom(s,a-4)) a-=4;
        else if (a>=3 && !std::memcmp(s+a-3,"abs",3) && !beforeAtom(s,a-3)) a-=3;
        // Other function calls and built-in templates keep native backspace.
        else if (beforeAtom(s,a)) return false;
        if (power && a>=2 && s[a-1]==')' && p.pair(a-1)==a-2 && !beforeAtom(s,a-2)) a-=2;
        if (edit) *edit={a,a,a,pos+1,0};
        std::memmove(s+a,s+pos+1,p.size-pos);
        pos=a;
        return true;
    }
    return false;
}
}
