#pragma once
#include "DeskPaint.h"
#include "CurveKeys.h"

// One independent chart alongside the existing 12-function and implicit plot.
// Reuse its RPN bytecode and angle convention, never its mutable function slots.
namespace study {
struct Route {
    const char *name,*a,*b;
};
static constexpr Route examples[2][4]={
    {{"Circle","cos(t)","sin(t)"},{"Ellipse","3*cos(t)","2*sin(t)"},
     {"Lissajous","sin(3*t)","sin(2*t)"},{"Astroid","cos(t)^3","sin(t)^3"}},
    {{"Cardioid","1-cos(t)",nullptr},{"Rose","cos(4*t)",nullptr},
     {"Spiral","t",nullptr},{"Limacon","1+2*sin(t)",nullptr}}
};
struct PathPanel {
    // All scratch memory belongs to the existing modal union. No allocation
    // from the general heap, and no calculator task or FAT write per sample.
    track::Navigator nav;
    EquationProgram code[2];
    char raw[3][64],range[2][24];
    uint8_t field,cursor,id[2];
    bool alpha,fresh,polar,degrees,show,help,replace,backward,dirty[2],custom,from_plot;
    enum class Notice:uint32_t { None, Stopped, Domain, Unresolved, Formula, DecimalBound, TurnLimit, Range, Point, Copied, DraftSize, DraftAscii, FormulaFull, Decimal };
    Notice notice;
    // The first box point is a 13-pixel mouse cursor on a settled graph.
    // Hold only pixels underneath that cross; no extra framebuffer.
    uint8_t boxUnder[13], boxX, boxY;
    bool boxValid;

    static constexpr unsigned width=256,height=98;
    static constexpr int xbase=0,ybase=14;
    unsigned formulaCount() const {return polar?1:2;}
    const Route &model() const {return examples[polar][id[polar]];}
    unsigned selected() const {return polar?2:field;}
    char (&expression())[64] {return raw[selected()];}
    bool formula() const {return field<formulaCount();}
    void focus(unsigned i) {
        field=uint8_t(i);
        fresh=true;alpha=false;cursor=formula()?uint8_t(strlen(expression())):0;
    }
    void load() {
        const auto &z=model();
        strcpy(raw[polar?2:0],z.a);
        if (!polar) strcpy(raw[1],z.b);
        dirty[polar]=false;focus(0);
    }
    void init(bool deg) {
        degrees=deg;
        strcpy(range[0],"0");strcpy(range[1],deg?"360":"6.283185307179586");
        polar=true;load();polar=false;load();
    }
    static bool letter(char a) {
        return (a>='a' && a<='z') || (a>='A' && a<='Z') || a=='_';
    }
    // Only rewrite a complete parameter name. Never turn tan, sqrt or
    // unrelated identifiers into new spellings. Imported x is also legal.
    static bool compile(EquationProgram &c,const char *src) {
        c.n=0;
        if (!*src || strlen(src)>=64) return false;
        char text[64];strcpy(text,src);
        for (char *p=text;*p;) {
            if (!letter(*p)) {++p;continue;}
            char *begin=p++;
            while (letter(*p) || (*p>='0' && *p<='9')) ++p;
            if (p==begin+1 && (*begin=='t'|| *begin=='T')) *begin='x';
        }
        RpnCompiler r{};
        r.p=text;r.out_op=c.op;r.out_arg=c.arg;r.out_consts=c.constant;
        r.max_ops=48;r.max_consts=10;r.allow_y=false;
        if (!r.parseAll(14)) return false;
        // A constant radius or coordinate is valid. Discontinuous integer
        // steps, arbitrary equations and assignments do not belong here.
        for (int i=0;i<r.len;++i)
            if (c.op[i]==OP_FLOOR || c.op[i]==OP_CEIL || c.op[i]==OP_SIGN) return false;
        c.n=unsigned(r.len);return c.n!=0;
    }
    bool value(unsigned i,double t,double &out) const {
        const auto &r=code[i];
        return r.n && evalRpnProgram(r.op,r.arg,r.constant,int(r.n),t,0.,degrees,&out) &&
               isfinite(out);
    }
    double angleBound() const {return degrees?360000.:2000.*plane::pi;}
    bool eval(double t,track::Point &p) const {
        double a=0,b=0;
        if (!value(0,t,a)) return false;
        if (polar) {
            if (!(fabs(t)<=angleBound())) return false;
            // Unlike a complex magnitude, a polar radius can be negative.
            const auto z=plane::polar(a,t,degrees);
            p={z.x,z.y};
        } else {
            if (!value(1,t,b)) return false;
            p={a,b};
        }
        return track::validPosition(p);
    }
    struct Source {
        const PathPanel &panel;
        UI_Display::RasterBatch *ink;
        bool (*cancel)();
        bool eval(double t,track::Point &p) const {return panel.eval(t,p);}
        bool stop() const {return cancel && cancel();}
        void line(track::Segment s) const {
            if (ink) ink->edge(xbase+s.x,ybase+s.y,xbase+s.u,ybase+s.v,UI_COL_BLACK);
        }
    };
    static Notice message(track::Status why) {
        switch(why) {
        case track::Status::Stopped:return Notice::Stopped;
        case track::Status::Domain:return Notice::Domain;
        case track::Status::Unresolved:return Notice::Unresolved;
        default:return Notice::None;
        }
    }
    void plot(Source &source) {
        help=replace=false;focus(field);show=false;
        for (unsigned i=0;i<formulaCount();++i)
            if (!compile(code[i],raw[polar?2:i])) {
                focus(i);notice=Notice::Formula;return;
            }
        track::Span span{};
        for (unsigned i=0;i<2;++i) {
            double z=0;
            if (!DecimalText::parse(range[i],z)) {
                focus(formulaCount()+i);notice=Notice::DecimalBound;return;
            }
            if (polar && !(fabs(z)<=angleBound())) {
                focus(formulaCount()+i);notice=Notice::TurnLimit;return;
            }
            (i?span.hi:span.lo)=z;
        }
        if (!span.good()) {focus(formulaCount());notice=Notice::Range;return;}
        nav.init(width,height,span);
        nav.status=nav.plot.fit(source);
        show=nav.status==track::Status::OK;
        notice=message(nav.status);
    }
    template<size_t N> void copyOut(char (&clipboard)[N]) {
        static_assert(N>=68,"Room for both coordinates");
        const auto &w=nav.plot;
        char a[32],b[32];
        if (w.page==track::Page::Info) {
            DecimalText::format(a,nav.area?w.totals.area:w.totals.length);
            strcpy(clipboard,a);
        } else {
            if (!w.hasPoint) {notice=Notice::Point;return;}
            DecimalText::format(a,w.point.x==0.?0.:w.point.x);
            DecimalText::format(b,w.point.y==0.?0.:w.point.y);
            snprintf(clipboard,N,"[%s,%s]",a,b);
        }
        notice=Notice::Copied;
    }
    void next(bool prior) {
        id[polar]=cycle(id[polar],prior?-1:1,4);
        replace=false;load();
    }
    // 0 = stay, 1 = Func SYMB, 2 = resume Calc (APPS), 3 = Func PLOT.
    template<size_t N> int key(uint32_t k,bool shift,bool repeat,const char *draft,
                               char (&clipboard)[N],bool (*cancel)()) {
        using workbook::Task;
        if (repeat && k!=KEY_LEFT && k!=KEY_RIGHT && k!=KEY_UP &&
            k!=KEY_DOWN && k!=KEY_BACKSPACE) return 0;
        notice=Notice::None;
        if (k==KEY_APPS) return 2;
        const bool back=k==KEY_ON || k==KEY_F6;
        if (replace) {
            if (back) replace=false;
            else if (k==KEY_F5 && !repeat) next(backward);
            return 0;
        }
        if (help) {
            if (back || k==KEY_F4 || k==KEY_ENTER || k==KEY_F5) help=false;
            return 0;
        }
        Source s{*this,nullptr,cancel};
        if (show) {
            if (k==KEY_SYMB && !shift) {show=false;focus(field);return 0;}
            if (k==KEY_PLOT && !shift && !repeat && nav.plot.page==track::Page::Chart) {
                if (!polar) {polar=true;focus(0);plot(s);return 0;}
                return 3;
            }
            if (back && nav.plot.page==track::Page::Chart && from_plot) return 3;
            const auto action=nav.press(s,workKey(k),shift);
            notice=message(nav.status);
            if (action==Task::Input) {show=false;focus(field);}
            else if (action==Task::Copy) copyOut(clipboard);
            else if (action==Task::Refused) notice=Notice::Point;
            return 0;
        }
        if (back) {if(alpha) {alpha=false;return 0;}return from_plot?3:1;}
        if (k==KEY_F1 || k==KEY_SYMB) {
            if (shift) {
                if (polar) {polar=false;focus(0);}
                else return 1;
            } else {
                if (!polar) {polar=true;focus(0);}
                else return 1;
            }
        } else if (k==KEY_F2) {
            alpha=false;
            if (dirty[polar]) {replace=true;backward=shift;}
            else next(shift);
        } else if (k==KEY_F3) {
            if (formula()) {
                if (shift) {
                    if (!*draft || strlen(draft)>=sizeof(expression())) {
                        notice=Notice::DraftSize;return 0;
                    }
                    for (const char *p=draft;*p;++p) if (*p<' ' || *p>'~') {
                        notice=Notice::DraftAscii;return 0;
                    }
                    strcpy(expression(),draft);
                } else expression()[0]=0;
                dirty[polar]=true;
            } else {range[field-formulaCount()][0]=0;custom=true;}
            focus(field);
        } else if (k==KEY_F4) {help=true;alpha=false;}
        else if (k==KEY_F5 || k==KEY_PLOT ||
                 (k==KEY_ENTER && (shift || field==formulaCount()+1))) plot(s);
        else if (k==KEY_UP || k==KEY_DOWN || k==KEY_ENTER ||
                 (!formula() && (k==KEY_LEFT || k==KEY_RIGHT))) {
            focus(cycle(field,k==KEY_UP || k==KEY_LEFT?-1:1,formulaCount()+2));
        } else if (formula()) {
            char before[64];strcpy(before,expression());
            const Error e=typeExpr(*this,k,shift,"t");
            if (e!=Error::None) notice=Notice::FormulaFull;
            if (strcmp(before,expression())) dirty[polar]=true;
        } else {
            auto &z=range[field-formulaCount()];
            char before[sizeof(z)];strcpy(before,z);
            if (decimal(z,fresh,k)!=Error::None) notice=Notice::Decimal;
            if (strcmp(before,z)) custom=true;
        }
        return 0;
    }
};
} // namespace study
