#pragma once
#include "Programmer.h"
#include "../calc/CalcGrid.h"
#include "EquationSheet.h"
#include "../calc/CalcDecimal.h"
#include "../KeyChars.h"

namespace study {
enum Page : uint8_t { Home, Units, Constants, Bits, Forms, Keys, Solver, Probability, Algebra };
enum Act : uint8_t { Wait, Leave, Paste, Matrix, List, ToClipboard, Adjust, PlotLaw, AlgebraTap };
struct Formula { const char *name, *example, *body; uint8_t back; };
static constexpr Formula forms[]={
    {"Equation", "solve(x^2-9,x)", "solve(,x)",3},
    {"Two equations", "solve([x+y=3,x-y=1],[x,y])", "solve([,],[x,y])",9},
    {"Approx. root", "fsolve(x^3-x-1,x=1)", "fsolve(,x=1)",5},
    {"Determinant", "det(M1)", "det()",1},
    {"Row reduction", "rref(M1)", "rref()",1},
    {"Eigenvalues", "eigenvals(M1)", "eigenvals()",1},
    {"Magnitude", "abs(3+4*i)", "abs()",1},
    {"Phase", "arg(3+4*i)", "arg()",1},
    {"Complex conjugate", "conj(3+4*i)", "conj()",1},
    {"Derivative", "diff(x^3,x)", "diff(,x)",3},
    {"Integral", "int(x^2,x,0,1)", "int(,x,0,1)",7},
    {"Polynomial factors", "factor(x^2-9)", "factor()",1}
};
struct Quantity {
    char raw[25];
    uint8_t group, src, dst, focus;
    bool fresh;
    Error answer(char (&out)[32]) const {
        double x,y;
        if (!parseDecimal(raw,x)) return Error::Input;
        const Error e=convert(group,src,dst,x,y);
        if (e==Error::None) calc_decimal::format(out,y,14);
        return e;
    }
};
// Plain, non-owning state, shared with the inactive VARS and grid mailboxes.
struct Desk {
    Page page;
    Error error;
    uint8_t sel, constant, formula;
    bool const_units;
    Quantity q;
    Word reg;
    char result[192];
    Sheet sheet;
    chance::Fields stats;
    uint8_t back;
    void init(bool deg=false) {
        sheet.init(deg);stats.init();
        const_units=true;
        q.dst=1; q.raw[0]='1'; q.fresh=true;
        reg.width=16; reg.fresh=true;
    }
};
inline int soft(uint32_t key) {
    static constexpr uint8_t keys[]={KEY_F1,KEY_F2,KEY_F3,KEY_F4,KEY_F5,KEY_F6};
    for (int i=0;i<6;++i) if (keys[i]==key) return i+1;
    return 0;
}
inline int digit(uint32_t key) {
    static constexpr uint8_t keys[]={KEY_0,KEY_1,KEY_2,KEY_3,KEY_4,KEY_5,KEY_6,KEY_7,KEY_8,KEY_9};
    for (int i=0;i<10;++i) if (keys[i]==key) return i;
    return -1;
}
template<size_t N> inline Error decimal(char (&buf)[N],bool &fresh,uint32_t key) {
    if (key==KEY_BACKSPACE) {
        if (*buf) buf[fresh ? 0 : strlen(buf)-1]=0;
        fresh=false; return Error::None;
    }
    const int d=digit(key);
    if (key==KEY_NEGATIVE || key==KEY_SUBTRACTION) {
        if (fresh) { buf[0]='-';buf[1]=0;fresh=false;return Error::None; }
        char *p=strchr(buf,'e');
        if (p) ++p;
        else p=buf;
        if (*p=='-') memmove(p,p+1,strlen(p));
        else {
            if (strlen(buf)+1>=N) return Error::Full;
            memmove(p+1,p,strlen(p)+1); *p='-';
        }
        return Error::None;
    }
    if (d<0 && key!=KEY_DOT && key!=KEY_XY) return Error::None;
    if (fresh && key!=KEY_XY) buf[0]=0;
    fresh=false;
    size_t n=strlen(buf);
    if (n+1>=N) return Error::Full;
    if (key==KEY_DOT) {
        if (strchr(buf,'.') || strchr(buf,'e')) return Error::Input;
        buf[n]='.';
    } else if (key==KEY_XY) {
        if (strchr(buf,'e') || !n) return Error::Input;
        buf[n]='e';
    } else buf[n]=char('0'+d);
    buf[n+1]=0;
    return Error::None;
}
inline Act copy(Desk &s,const char *value,uint8_t back=0) {
    if (strlen(value)>=sizeof(s.result)) { s.error=Error::Full; return Wait; }
    strcpy(s.result,value);s.back=back;
    return Paste;
}
inline Act unitsKey(Desk &s,uint32_t key) {
    Quantity &q=s.q;
    if (key==KEY_F1 || key==KEY_F2) {
        q.group=cycle(q.group,key==KEY_F1 ? -1 : 1,countOf(families));
        q.src=0; q.dst=1; q.focus=0; q.fresh=true;
    } else if (key==KEY_UP || key==KEY_DOWN) {
        q.focus^=1; q.fresh=true;
    } else if (key==KEY_LEFT || key==KEY_RIGHT) {
        uint8_t &v=q.focus ? q.dst : q.src;
        v=cycle(v,key==KEY_LEFT ? -1 : 1,families[q.group].n);
        q.fresh=true;
    } else if (key==KEY_F3) {
        const uint8_t old=q.src; q.src=q.dst; q.dst=old;
        q.fresh=true;
    } else if (key==KEY_F4 || key==KEY_F5 || key==KEY_ENTER) {
        char x[32];
        s.error=q.answer(x);
        if (s.error!=Error::None) return Wait;
        if (key!=KEY_F4) return copy(s,x);
        if (strlen(x)>=sizeof(q.raw)) {s.error=Error::Full;return Wait;}
        strcpy(q.raw,x);q.src=q.dst;q.focus=1;q.fresh=true;
    } else s.error=decimal(q.raw,q.fresh,key);
    return Wait;
}
inline Act wordKey(Desk &s,uint32_t key) {
    Word &w=s.reg;
    int d=digit(key);
    const int f=soft(key);
    if (w.pad==Pad::Hex && f) {
        w.pad=Pad::Main; d=f+9;
    } else if (w.pad==Pad::Ops && f) {
        w.pad=Pad::Main;
        if (f<=3) s.error=w.queue(f==1 ? Op::And : f==2 ? Op::Or : Op::Xor);
        else if (f==4) s.error=w.unary('~');
        else if (f==5) s.error=w.unary('-');
        return Wait;
    } else if (w.row==1) {
        const char hex=mapAlphaChar(key,true);
        if (hex>='A' && hex<='F') d=10+(hex-'A');
    }
    w.pad=Pad::Main;
    if (d>=0) s.error=w.digit(unsigned(d));
    else if (key==KEY_UP || key==KEY_DOWN) {
        w.row=cycle(w.row,key==KEY_UP ? -1 : 1,4);
        w.fresh=true; w.negZero=false;
    } else if (key==KEY_LEFT || key==KEY_RIGHT) s.error=w.unary(key==KEY_LEFT ? '<' : '>');
    else if (key==KEY_NEGATIVE) s.error=w.unary('-');
    else if (key==KEY_BACKSPACE) w.erase();
    else if (key==KEY_PLUS) s.error=w.queue(Op::Add);
    else if (key==KEY_SUBTRACTION) s.error=w.queue(Op::Sub);
    else if (key==KEY_MULTIPLICATION) s.error=w.queue(Op::Mul);
    else if (key==KEY_DIVISION) s.error=w.queue(Op::Div);
    else if (f==1 || f==2) {
        if (w.pending!=Op::None) s.error=Error::Operand;
        else if (f==1) w.widthNext();
        else { w.signedView=!w.signedView; w.fresh=true; w.negZero=false; }
    } else if (f==3) w.pad=Pad::Ops;
    else if (f==4 || key==KEY_ALPHA) {
        if (w.row!=1) { w.row=1; w.fresh=true; w.negZero=false; }
        w.pad=Pad::Hex;
    } else if (f==5 || key==KEY_ENTER) {
        if (w.pending!=Op::None) s.error=w.finish();
        else {
            char value[65];
            w.text(0,value);
            return copy(s,value);
        }
    }
    return Wait;
}


template<class Panel>
inline Error typeExpr(Panel &e,uint32_t key,bool shifted,const char *variable="x") {
    auto &text=e.expression();
    const size_t n=strlen(text);
    if (key==KEY_ALPHA) { e.alpha=!e.alpha;return Error::None; }
    bool alpha=e.alpha;e.alpha=false;
    if (key==KEY_LEFT || key==KEY_RIGHT || key==KEY_BACKSPACE) {
        e.fresh=false;
        if (key==KEY_RIGHT) { if (e.cursor<n) ++e.cursor; }
        else if (e.cursor) {
            --e.cursor;
            if (key==KEY_BACKSPACE) memmove(text+e.cursor,text+e.cursor+1,n-e.cursor);
        }
        return Error::None;
    }
    char buf[2]={0};
    const char *ins=nullptr;
    const int d=digit(key);
    if (alpha) {
        buf[0]=mapAlphaChar(key,false);
        if (buf[0]>='a' && buf[0]<='z') ins=buf;
    } else if (d>=0) {
        buf[0]=char('0'+d);ins=buf;
    } else switch(key) {
    case KEY_DOT:ins=".";break;
    case KEY_PLUS:ins="+";break;
    case KEY_NEGATIVE:case KEY_SUBTRACTION:ins="-";break;
    case KEY_MULTIPLICATION:ins="*";break;
    case KEY_DIVISION:case KEY_ABC:ins="/";break;
    case KEY_X2:ins=shifted?"sqrt(":"^2";break;
    case KEY_XY:ins="^";break;
    case KEY_XTPHIN:ins=shifted?"y":variable;break;
    case KEY_VARS:ins="y";break;
    case KEY_MATH:ins="pi";break;
    case KEY_COMMA:ins="=";break;
    case KEY_SIN:ins=shifted?"asin(":"sin(";break;
    case KEY_COS:ins=shifted?"acos(":"cos(";break;
    case KEY_TAN:ins=shifted?"atan(":"tan(";break;
    case KEY_LN:ins=shifted?"exp(":"ln(";break;
    case KEY_LOG:ins=shifted?"10^(":"log10(";break;
    case KEY_LEFTBRACKET:ins="(";break;
    case KEY_RIGHTBRACKET:ins=")";break;
    default:break;
    }
    if (ins) {
        size_t k=strlen(ins);
        if (e.fresh) {
            strcpy(text,ins);e.cursor=uint8_t(k);
        } else {
            if (n+k>=sizeof(text)) return Error::Full;
            memmove(text+e.cursor+k,text+e.cursor,n-e.cursor+1);
            memcpy(text+e.cursor,ins,k);e.cursor+=uint8_t(k);
        }
        e.fresh=false;
    }
    return Error::None;
}
inline Act solverKey(Desk &s,uint32_t key,bool shifted,const char *draft,bool (*stop)()) {
    auto &e=s.sheet;
    e.why=Issue::OK;
    const bool up=key==KEY_UP || key==KEY_LEFT;
    const bool down=key==KEY_DOWN || key==KEY_RIGHT;
    if (e.display) {
        if (up || down || key==KEY_F2 || key==KEY_F3)
            e.pick=cycle(e.pick,(up || key==KEY_F2)?-1:1,e.out.n);
        else if (key==KEY_F1) e.edit();
        else if (key==KEY_F4 || key==KEY_F5 || key==KEY_ENTER) {
            char value[68];
            e.component(value,e.pick);
            copy(s,value);
            return key==KEY_F4 ? ToClipboard : Paste;
        }
        return Wait;
    }
    if (key!=KEY_ALPHA && (!e.editingExpr() || soft(key) || key==KEY_ENTER)) e.alpha=false;
    if (key==KEY_F1) {
        e.mode=Mode(cycle(unsigned(e.mode),shifted?-1:1,4));e.move(0);
    } else if (key==KEY_F2) {
        int k=shifted?-1:1;
        if (e.mode==Mode::Poly) { e.degree=uint8_t(2+cycle(e.degree-2,k,5));e.move(0); }
        else if (e.mode==Mode::Lines) { e.dim=uint8_t(2+cycle(e.dim-2,k,3));e.move(0); }
        else if (e.editingExpr()) e.fromDraft(draft);
        else e.move(0);
    } else if (key==KEY_F3) {
        if (e.editingExpr()) e.expression()[0]=0;
        else e.number()[0]=0;
        e.move(e.field);
    } else if (key==KEY_F4) {
        e.why=e.symbolic(s.result,sizeof(s.result));
        if (e.why==Issue::OK) { s.back=0;return ToClipboard; }
    } else if (key==KEY_F5 || (key==KEY_ENTER && (shifted || e.field+1u==e.count()))) {
        e.solve(stop);
    } else if (key==KEY_ENTER) e.move(e.field+1);
    else if (key==KEY_UP || key==KEY_DOWN ||
            (!e.editingExpr() && (key==KEY_LEFT || key==KEY_RIGHT))) {
        int step=e.mode==Mode::Lines && (key==KEY_UP || key==KEY_DOWN) ? e.dim+1 : 1;
        e.move(int(e.field)+(up?-step:step));
    } else if (e.editingExpr()) s.error=typeExpr(e,key,shifted);
    else s.error=decimal(e.number(),e.fresh,key);
    return Wait;
}


inline Act chanceKey(Desk &s,uint32_t key,bool shifted,bool (*stop)()) {
    auto &f=s.stats;
    if (f.help) {
        if (key==KEY_F4 || key==KEY_ENTER || key==KEY_F5) f.help=false;
        return Wait;
    }
    if (f.result) {
        if (key==KEY_F1) f.result=f.details=false;
        else if (key==KEY_F2) {
            if (f.query==chance::Query::Left || f.query==chance::Query::Right) {
                f.query=f.query==chance::Query::Left?chance::Query::Right:chance::Query::Left;
                f.calculate(s.sheet.chart,stop);
            } else {
                f.query=chance::Query::Left;f.reset();
            }
        } else if (key==KEY_F3 || key==KEY_UP || key==KEY_DOWN) f.details=!f.details;
        else if (key==KEY_F4 || key==KEY_F5 || key==KEY_ENTER) {
            char value[32];
            calc_decimal::format(value,s.sheet.chart.value,10);
            copy(s,value);
            return key==KEY_F4?ToClipboard:Paste;
        }
        return Wait;
    }
    if (key==KEY_F1) {
        f.law=chance::Law(cycle(unsigned(f.law),shifted?-1:1,6));f.reset();
    } else if (key==KEY_F2 || key==KEY_LEFT || key==KEY_RIGHT) {
        f.query=chance::Query(cycle(unsigned(f.query),key==KEY_LEFT ||
            (shifted && key==KEY_F2)?-1:1,5));
        f.reset();
    } else if (key==KEY_F3) {
        f.field(f.focus)[0]=0;f.fresh=true;
    } else if (key==KEY_F4) f.help=true;
    else if (key==KEY_F5 || (key==KEY_ENTER && (shifted || f.focus+1u==f.fields()))) {
        // This union holds transient computation only. Drafted equations
        // survive, but no user can see the inactive solver scratch here.
        new (&s.sheet.chart) chance::Chart{};
        f.calculate(s.sheet.chart,stop);
    } else if (key==KEY_UP || key==KEY_DOWN || key==KEY_ENTER) f.step(key==KEY_UP?-1:1);
    else s.error=decimal(f.field(f.focus),f.fresh,key);
    return Wait;
}

inline workbook::Key workKey(uint32_t key) {
    using workbook::Key;
    switch(key) {
    case KEY_LEFT:return Key::Left;
    case KEY_RIGHT:return Key::Right;
    case KEY_UP:return Key::Up;
    case KEY_DOWN:return Key::Down;
    case KEY_F1:return Key::First;
    case KEY_F2:return Key::Second;
    case KEY_F3:return Key::Third;
    case KEY_F4:return Key::Fourth;
    case KEY_F5:return Key::Fifth;
    case KEY_F6:case KEY_ON:case KEY_VIEWS:return Key::Back;
    case KEY_ENTER:return Key::Enter;
    case KEY_PLUS:return Key::Plus;
    case KEY_SUBTRACTION:return Key::Minus;
    case KEY_MULTIPLICATION:return Key::Times;
    case KEY_DIVISION:return Key::Divide;
    case KEY_MATH:return Key::Ops;
    default:return digit(key)>=0 ? Key::Digit:Key::Other;
    }
}
inline workbook::Shape shape(const CalcGrid &g,unsigned i) {
    const unsigned n=g.sizes[i];
    if (!n || n==255) return {n,0};
    return g.matrix ? workbook::Shape{n/8,n%8}:workbook::Shape{n,1};
}
inline const char *slotIssue(const CalcGrid &g,const workbook::Picker &p) {
    return p.choice(g.matrix).issue(shape(g,p.a(g.slot)),shape(g,p.b(g.slot)),g.matrix);
}
inline Act algebraKey(Desk &s,uint32_t key,bool shifted) {
    using workbook::Task;
    auto &f=s.sheet.cpx;
    const auto task=workbook::algebra(f,workKey(key),shifted);
    if (task==Task::Text) {
        auto &text=f.raw[f.focus];
        char old[sizeof(text)];
        strcpy(old,text);
        s.error=decimal(text,f.fresh,key);
        if (strcmp(old,text)) f.changed();
    } else if (task==Task::Copy || task==Task::Insert) {
        if (!f.write(s.result)) return Wait;
        s.back=0;
        return task==Task::Copy?ToClipboard:Paste;
    } else if (task==Task::Close) s.page=Home;
    return Wait;
}
inline Act handle(Desk &s,uint32_t key,bool repeat) {
    s.error=Error::None;
    if (s.page==Solver) s.sheet.why=Issue::OK;
    if (s.page==Probability) s.stats.why=chance::Status::OK;
    if (repeat && key!=KEY_LEFT && key!=KEY_RIGHT && key!=KEY_UP &&
        key!=KEY_DOWN && key!=KEY_BACKSPACE) return Wait;
    if (key==KEY_APPS) return Leave;
    if (s.page==Algebra) return AlgebraTap;
    const bool digitF=s.page==Bits && s.reg.pad!=Pad::Main;
    if (key==KEY_ON || key==KEY_VIEWS || (key==KEY_F6 && !digitF)) {
        if (s.page==Bits && s.reg.pad!=Pad::Main) s.reg.pad=Pad::Main;
        else if (s.page==Bits && s.reg.pending!=Op::None) s.reg.cancel();
        else if (s.page==Solver && s.sheet.display) s.sheet.edit();
        else if (s.page==Solver && s.sheet.alpha) s.sheet.alpha=false;
        else if (s.page==Probability && s.stats.help) s.stats.help=false;
        else if (s.page==Probability && s.stats.result) s.stats.result=s.stats.details=false;
        else if (s.page==Home) return Leave;
        else s.page=Home;
        return Wait;
    }
    const int n=digit(key);
    if (s.page==Solver) return Adjust;
    if (s.page==Probability) return PlotLaw;
    if (s.page==Keys) {
        if (key==KEY_F1 || key==KEY_LEFT || key==KEY_UP) s.sel=cycle(s.sel,-1,9);
        if (key==KEY_F2 || key==KEY_RIGHT || key==KEY_DOWN) s.sel=cycle(s.sel,1,9);
        if (key==KEY_F5 || key==KEY_ENTER) s.page=Home;
    } else if (s.page==Home) {
        if (key==KEY_F1 || key==KEY_F2) s.sel=cycle(s.sel,key==KEY_F1?-1:1,9);
        else if (key==KEY_F3) { s.sel=6;s.page=Solver; }
        else if (key==KEY_F4) s.page=Keys;
        else if (key==KEY_UP) s.sel=cycle(s.sel,-3,9);
        else if (key==KEY_DOWN) s.sel=cycle(s.sel,3,9);
        else if (key==KEY_LEFT || key==KEY_RIGHT) s.sel=cycle(s.sel,key==KEY_LEFT ? -1 : 1,9);
        else if ((n>=1 && n<=9) || key==KEY_ENTER || key==KEY_F5) {
            if (n>0) s.sel=n-1;
            switch(s.sel) {
            case 0:s.page=Units; break;
            case 1:s.page=Constants; break;
            case 2:s.page=Bits; break;
            case 3:return Matrix;
            case 4:return List;
            case 5:s.page=Forms; break;
            case 6:s.page=Solver;break;
            case 7:s.page=Probability;break;
            case 8:
                new (&s.sheet.cpx) ComplexPage{};
                s.sheet.cpx.init(s.sheet.degrees);
                s.page=Algebra;break;
            }
        }
    } else if (s.page==Units) return unitsKey(s,key);
    else if (s.page==Bits) return wordKey(s,key);
    else {
        const bool c=s.page==Constants;
        uint8_t &i=c ? s.constant : s.formula;
        const int total=c ? countOf(constants) : countOf(forms);
        int step=0;
        if (key==KEY_UP || key==KEY_F1) step=-1;
        else if (key==KEY_DOWN || key==KEY_F2) step=1;
        else if (key==KEY_LEFT) step=-4;
        else if (key==KEY_RIGHT) step=4;
        else if (key==KEY_F3) {
            if (c) s.const_units=!s.const_units;
            else i=0;
        } else if (key==KEY_F4 && c) {
            char buf[64];
            if (!formatConstant(constants[i],false,s.const_units,buf,sizeof(buf))) {
                s.error=Error::Full; return Wait;
            }
            return copy(s,buf);
        } else if (key==KEY_ENTER || key==KEY_F5) {
            if (c) {
                char buf[64];
                if (!formatConstant(constants[i],true,s.const_units,buf,sizeof(buf))) {
                    s.error=Error::Full; return Wait;
                }
                return copy(s,buf);
            }
            return copy(s,forms[i].body,forms[i].back);
        }
        if (step) i=cycle(i,step,total);
    }
    return Wait;
}
} // namespace study

