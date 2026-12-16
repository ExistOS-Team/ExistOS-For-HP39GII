#pragma once
#include "Numeric.h"
#include "AlgebraKeys.h"
#include "ChanceFields.h"
#include "Measures.h"
#include "../calc/CalcDecimal.h"
#include "../calc/CalcPlotRpn.h"
#include <new>

namespace study {
struct DecimalText {
    static bool parse(const char *text,double &v) {return parseDecimal(text,v);}
    static void format(char (&text)[32],double value) {calc_decimal::format(text,value,14);}
};
using ComplexPage=plane::Sheet<DecimalText>;
// Keep bytecode separate from stored graph functions. Never inject a formula
// into the worker. Only the user's explicit Copy operation touches a clipboard.
struct EquationProgram {
    uint8_t op[48],arg[48];
    double constant[10];
    unsigned n;
    bool parse(const char *text,bool pair) {
        n=0;
        if (!text || !*text || strlen(text)>=64) return false;
        char tmp[72];
        const char *sep=strchr(text,'=');
        if (sep) {
            if (sep==text || !sep[1] || strchr(sep+1,'=')) return false;
            const int k=int(sep-text);
            tmp[0]='(';memcpy(tmp+1,text,k);memcpy(tmp+k+1,")-(",3);
            strcpy(tmp+k+4,sep+1);strcat(tmp,")");
            text=tmp;
        }
        RpnCompiler c{};
        c.p=text;c.out_op=op;c.out_arg=arg;c.out_consts=constant;
        c.max_ops=48;c.max_consts=10;c.allow_y=pair;
        if (!c.parseAll(14)) return false;
        bool var=false;
        for (int i=0;i<c.len;++i) {
            switch (op[i]) {
            case OP_FLOOR:case OP_CEIL:case OP_SIGN:return false;
            case OP_VAR_X:case OP_VAR_Y:var=true;break;
            }
        }
        if (!var) return false;
        n=unsigned(c.len);
        return true;
    }
};
struct PairPrograms {
    EquationProgram rows[2];
    bool degrees;
    CALC_PLOT_ARM_O2 bool operator()(int i,double x,double y,double &z) const {
        const EquationProgram &c=rows[i];
        // The stricter plot check rejects swallowed addends and underflow
        // masquerading as zero. Prefer no result to a spurious root.
        return c.n && evalRpnBody<true>(c.op,c.arg,c.constant,int(c.n),x,y,degrees,&z) &&
               isfinite(z);
    }
};
struct Expression {
    char *p;
    size_t left;
    bool put(const char *s) {
        size_t n=strlen(s);
        if (n>=left) {left=0;return false;}
        memcpy(p,s,n+1);p+=n;left-=n;return true;
    }
    void coeff(const char *s) {
        put("(");put(s);put(")");
    }
};
enum class Mode : uint8_t { Poly, Lines, Single, Pair };

struct Sheet {
    char poly[7][16];             // index = exponent; degree changes preserve terms
    char system[4][5][16];        // b is always column 4
    char raw[3][64];              // separate single and pair drafts
    char parm[4][16];             // common interval, initial x and y
    union {
        EquationWork math;
        PairPrograms prog;
        chance::Chart chart;
        ComplexPage cpx;
    };
    Answers out;
    Mode mode;
    Issue why;
    uint8_t dim,degree,field,pick,cursor;
    bool fresh,display,degrees,alpha;
    void init(bool deg) {
        degree=dim=2;fresh=true;degrees=deg;
        for (int k=0;k<7;++k) strcpy(poly[k],k==2 ? "1" : k==0 ? "-9":"0");
        for (int i=0;i<4;++i) for (int j=0;j<5;++j)
            strcpy(system[i][j],i==j ? "1" : "0");
        strcpy(system[0][1],"1");strcpy(system[0][4],"3");
        strcpy(system[1][0],"1");strcpy(system[1][1],"-1");strcpy(system[1][4],"1");
        strcpy(raw[0],"x^3-x-1");strcpy(raw[1],"x^2+y^2=5");strcpy(raw[2],"x+y=3");
        strcpy(parm[0],"-10");strcpy(parm[1],"10");strcpy(parm[2],"2");strcpy(parm[3],"1");
    }
    bool two() const { return mode==Mode::Pair; }
    bool num() const { return two()||mode==Mode::Single; }
    bool editingExpr() const { return num() && field<=unsigned(two()); }
    bool rowAnswers() const { return two() || mode==Mode::Lines; }
    unsigned count() const {
        return mode==Mode::Poly ? degree+1 : mode==Mode::Lines ? dim*(dim+1) : two()?6:4;
    }
    auto number() -> char (&)[16] {
        if (mode==Mode::Poly) return poly[degree-field];
        if (mode==Mode::Lines) return at(field/(dim+1),field%(dim+1));
        return parm[field-1-two()];
    }
    auto at(unsigned row,unsigned col) -> char (&)[16] {
        return system[row][col==dim?4:col];
    }
    auto expression() -> char (&)[64] { return raw[field+two()]; }
    const char *modeName() const {
        return mode==Mode::Poly ? "Polynomial" : mode==Mode::Lines ? "Linear system" :
               two() ? "Find x,y" : "Find x";
    }
    void move(int index) {
        field=uint8_t(cycle(0,index,count()));fresh=true;alpha=false;
        cursor=editingExpr() ? uint8_t(strlen(expression())) : 0;
    }
    void edit() { display=false;out.reset();fresh=true; }
    void fromDraft(const char *draft) {
        if (!draft || !*draft) { why=Issue::NoDraft;return; }
        if (strlen(draft)>=sizeof(raw[0])) { why=Issue::TooLong;return; }
        new (&prog) PairPrograms;
        if (!prog.rows[0].parse(draft,two())) { why=Issue::Parse;return; }
        strcpy(expression(),draft);move(field);
    }
    Issue prepare() {
        new (&prog) PairPrograms;
        prog.degrees=degrees;
        for (unsigned i=0;i<1u+two();++i) {
            if (!prog.rows[i].parse(raw[i+two()],two())) {move(i);return Issue::Parse;}
        }
        return Issue::OK;
    }
    Issue evaluate(bool (*stop)()) {
        if (stop()) return Issue::Stopped;
        if (num()) {
            Issue issue=prepare();
            if (issue!=Issue::OK) return issue;
            double q[4];
            for (unsigned i=0;i<3u+two();++i) {
                if (!parseDecimal(parm[i],q[i])) {move(i+1+two());return Issue::Number;}
            }
            return two()?searchPair(prog,q[0],q[1],q[2],q[3],out,stop):
                         searchX(prog,q[0],q[1],q[2],out,stop);
        }
        new (&math) EquationWork;
        if (mode==Mode::Poly) {
            double c[7];
            for (unsigned j=0;j<=degree;++j)
                if (!parseDecimal(poly[degree-j],c[j])) {move(j);return Issue::Number;}
            if (!c[0]) {move(0);return Issue::Lead;}
            return polynomial(c,degree,math,out,stop);
        }
        double matrix[4][5];
        for (unsigned i=0;i<dim;++i)
            for (unsigned j=0;j<=dim;++j) {
                if (!parseDecimal(at(i,j),matrix[i][j])) {move(i*(dim+1)+j);return Issue::Number;}
            }
        return linear(matrix,dim,math,out);
    }
    void solve(bool (*stop)()) {
        edit();pick=0;
        why=evaluate(stop);
        if (why==Issue::OK && stop()) why=Issue::Stopped;
        display=why==Issue::OK && out.n;
        if (!display) out.reset();
    }
    void component(char (&outText)[68],unsigned i) const {
        char re[32],im[32];
        calc_decimal::format(re,out.x[i],14);
        if (out.im[i]==0) { strcpy(outText,re);return; }
        calc_decimal::format(im,fabs(out.im[i]),14);
        snprintf(outText,sizeof(outText),"%s%c%s*i",re,out.im[i]<0?'-':'+',im);
    }
    // Build the exact-entry route only on request, never to evaluate here.
    // Use the spelled coefficients rather than formatting binary64 values.
    Issue symbolic(char *text,size_t cap) {
        Expression w{text,cap};
        w.put("solve(");
        double v;
        if (mode==Mode::Poly) {
            bool term=false;
            for (int k=degree;k>=0;--k) {
                if (!parseDecimal(poly[k],v)) {move(degree-k);return Issue::Number;}
                if (v==0 && k==degree) {move(0);return Issue::Lead;}
                if (v==0) continue;
                if (term) w.put("+");
                w.coeff(poly[k]);term=true;
                if (k) w.put("*x");
                if (k>=2) {char power[]={'^',char('0'+k),0};w.put(power);}
            }
            w.put(",x)");
        } else if (mode==Mode::Lines) {
            w.put("[");
            static const char *const vars[]={"*x","*y","*z","*t"};
            for (unsigned i=0;i<dim;++i) {
                if (i) w.put(",");
                bool term=false;
                for (unsigned j=0;j<=dim;++j) {
                    const char *rawCell=at(i,j);
                    if (!parseDecimal(rawCell,v)) { move(i*(dim+1)+j);return Issue::Number;}
                    if (j==dim) {
                        if (!term) w.put("0");
                        w.put("=");w.coeff(rawCell);continue;
                    }
                    if (v==0) continue;
                    if (term) w.put("+");
                    w.coeff(rawCell);w.put(vars[j]);term=true;
                }
            }
            w.put(dim==2?"],[x,y])":dim==3?"],[x,y,z])":"],[x,y,z,t])");
        } else {
            const Issue check=prepare();
            if (check!=Issue::OK) return check;
            if (two()) {
                w.put("[");w.put(raw[1]);w.put(",");w.put(raw[2]);w.put("],[x,y])");
            } else { w.put(raw[0]);w.put(",x)"); }
        }
        return w.left ? Issue::OK : Issue::TooLong;
    }
};
} // namespace study

