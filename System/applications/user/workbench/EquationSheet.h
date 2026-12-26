#pragma once
#include "Numeric.h"
#include "SlotPicker.h"
#include "ComplexInspect.h"
#include "ChanceFields.h"
#include "EngineeringDesk.h"
#include "Measures.h"
#include "../calc/CalcDecimal.h"
#include "../calc/CalcPlotRpn.h"
#include <new>
#include "ExtendedSolver.h"
#include "ComplexRoots.h"
#include "FormulaSheet.h"

namespace study {
using ComplexPage=plane::Inspection;
static_assert(sizeof(eng::State)<=sizeof(chance::Chart),"Engineering retains the original modal scratch bound");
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
        return c.n && auditedRpn(c.op,c.arg,c.constant,int(c.n),x,y,degrees,&z) &&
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
enum class Mode : uint8_t { Poly, Lines, Single, Pair, Formula, Triple, Ode };
// Read-only augmented matrix import and compact session draft. Source low
// bits: 0 manual, 1..9 M1..M9, 10 last result, 11 clipboard; high bits
// flag rounding at import and subsequent local edits. No CAS assignments.
struct LineDraft {
    char system[4][5][16];
    uint8_t dim,source,field;
    void init(unsigned n,unsigned from) {
        dim=uint8_t(n);source=uint8_t(from);field=0;
        for(unsigned i=0;i<4;++i)for(unsigned j=0;j<5;++j)strcpy(system[i][j],i==j?"1":"0");
    }
    bool cell(unsigned i,unsigned j,const char *p,size_t len) {
        char token[26];double v;
        if(!transfer::scalar(p,len,token,v)||!isfinite(v)||(!v&&strchr(token,'/')&&strspn(token,"+-0")<size_t(strchr(token,'/')-token)))return false;
        auto &dest=system[i][j==dim?4:j];
        auto status=transfer::field(token,dest);
        if(status<transfer::Read::ExactText)return false;
        if(status==transfer::Read::Approx)source|=64;
        return true;
    }
    bool fromGrid(const CalcGrid &g,unsigned from) {
        if(!g.matrix||g.rows<2||g.rows>4||g.cols!=g.rows+1)return false;
        init(g.rows,from);
        for(unsigned i=0;i<g.rows;++i)for(unsigned j=0;j<g.cols;++j)
            if(!cell(i,j,g.cells[i*5+j],strlen(g.cells[i*5+j])))return false;
        return true;
    }
    bool fromText(const char *p,unsigned from) {
        if(!p||strlen(p)>255)return false;
        auto space=[&](){while(*p==' ')++p;};
        space();if(!strncmp(p,"matrix",6))p+=6;space();
        if(*p++!='[')return false;
        unsigned rows=0,cols=0;
        // First pass records bounded row/column token offsets and validates
        // shape; second parses each token transactionally into this staging.
        const char *starts[20];uint8_t lengths[20];
        for(;;) {
            space();if(*p++!='['||rows>=4)return false;
            unsigned width=0;
            for(;;) {
                space();const char *start=p;
                while(*p&&*p!=','&&*p!=']')++p;
                if(width>=5||p-start>=26||p==start)return false;
                starts[rows*5+width]=start;lengths[rows*5+width++]=uint8_t(p-start);
                if(*p!=',')break;
                ++p;
            }
            if(*p++!=']'||(cols&&cols!=width))return false;
            cols=width;++rows;space();
            if(*p!=',')break;
            ++p;
        }
        if(*p++!=']'||rows<2||cols!=rows+1)return false;
        space();if(*p)return false;
        init(rows,from);
        for(unsigned i=0;i<rows;++i)for(unsigned j=0;j<cols;++j)
            if(!cell(i,j,starts[i*5+j],lengths[i*5+j]))return false;
        return true;
    }
};
static_assert(sizeof(LineDraft)<=sizeof(PairPrograms),"line staging must fit existing two-expression scratch");


// User-authored drafts share one optional session allocation, never the math cache.
struct SolverDraft : LineDraft {
    char poly[7][16],raw[3][64],parm[4][16];
    Mode mode=Mode::Lines;
    uint8_t degree=2,focus=0;
    FormulaDraft formula;
};
static_assert(sizeof(SolverDraft)<=2048,"one bounded solver session draft");
struct Sheet {
    char poly[7][16];             // index = exponent; degree changes preserve terms
    char system[4][5][16];        // b is always column 4
    char raw[3][64];              // separate single and pair drafts
    char parm[4][16];             // common interval, initial x and y
    union {
        EquationWork math;
        PairPrograms prog;
        chance::Chart chart;
        chance::MeanInference inference;
        ComplexPage cpx;
        eng::State engineering;
        LineDraft lineImport;
    };
    Answers out;
    Mode mode;
    Issue why;
    uint8_t dim,degree,field,pick,cursor,lineSource;
    bool fresh;
    bool display:1,degrees:1,alpha:1,writing:1,modeMenu:1,alphaLock:1;
    FormulaDraft *formula=nullptr;
    void init(bool deg) {
        degree=dim=2;fresh=true;degrees=deg;modeMenu=alphaLock=false;
        for (int k=0;k<7;++k) strcpy(poly[k],k==2 ? "1" : k==0 ? "-9":"0");
        for (int i=0;i<4;++i) for (int j=0;j<5;++j)
            strcpy(system[i][j],i==j ? "1" : "0");
        strcpy(system[0][1],"1");strcpy(system[0][4],"3");
        strcpy(system[1][0],"1");strcpy(system[1][1],"-1");strcpy(system[1][4],"1");
        strcpy(raw[0],"x^3-x-1");strcpy(raw[1],"x^2+y^2=5");strcpy(raw[2],"x+y=3");
        strcpy(parm[0],"-10");strcpy(parm[1],"10");strcpy(parm[2],"2");strcpy(parm[3],"1");
    }
    bool extended() const{return mode==Mode::Triple||mode==Mode::Ode;}
    bool two() const { return mode==Mode::Pair; }
    bool num() const { return two()||mode==Mode::Single; }
    bool editingExpr() const { return extended() ? field<(mode==Mode::Triple?3:1) : mode==Mode::Formula ? field==0 : num() && field<=unsigned(two()); }
    bool rowAnswers() const { return two() || mode==Mode::Lines || extended(); }
    unsigned count() const {
        return extended()?6 : mode==Mode::Formula ? (formula?formula->n+1:1) : mode==Mode::Poly ? degree+1 : mode==Mode::Lines ? dim*(dim+1) : two()?6:4;
    }
    auto number() -> char (&)[16] {
        if(extended())return mode==Mode::Triple?formula->extra.seed[field>=3?field-3:0]:formula->extra.param[field?field-1:0];
        if(mode==Mode::Formula)return field<=formula->n?formula->values[field?field-1:0]:formula->limits[field-formula->n-1];
        if (mode==Mode::Poly) return poly[degree-field];
        if (mode==Mode::Lines) return at(field/(dim+1),field%(dim+1));
        return parm[field-1-two()];
    }
    auto at(unsigned row,unsigned col) -> char (&)[16] {
        return system[row][col==dim?4:col];
    }
    auto expression() -> char (&)[64] { return mode==Mode::Triple?formula->extra.triple[field]:mode==Mode::Ode?formula->extra.ode:mode==Mode::Formula ? formula->raw : raw[field+two()]; }
    const char *modeName() const {
        return mode==Mode::Triple?"Find xyz":mode==Mode::Ode?"RK4":mode==Mode::Formula ? "Formula" : mode==Mode::Poly ? "Polynomial" : mode==Mode::Lines ? "Linear system" :
               two() ? "Find x,y" : "Find x";
    }
    void move(int index) {
        const unsigned next=cycle(0,index,count());
        field=uint8_t(mode==Mode::Ode&&formula&&!formula->extra.second&&next==3?(index<int(field)?2:4):next);fresh=true;alpha=alphaLock=false;
        cursor=editingExpr() ? uint8_t(strlen(expression())) : 0;
    }
    void edit() { if(mode==Mode::Ode&&formula){formula->extra.savedDisplay=false;formula->extra.tableMode=false;}display=false;out.reset();fresh=true; }
    void fromDraft(const char *draft) {
        if (!draft || !*draft) { why=Issue::NoDraft;return; }
        if (strlen(draft)>=sizeof(raw[0])) { why=Issue::TooLong;return; }
        if(mode==Mode::Formula&&formula){
            if(!formula->importExpression(draft)){why=Issue::Parse;return;}
            move(field);return;
        }
        if(!symbolicEquation(draft)){why=Issue::Parse;return;}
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
    Issue evaluate(bool (*stop)());
    bool importingLines() const {return mode==Mode::Lines&&!display&&cursor;}
    void snapshot(LineDraft &d) const {
        memcpy(d.system,system,sizeof(system));d.dim=dim;d.source=lineSource;if(mode==Mode::Lines)d.field=field;
    }
    void restore(const LineDraft &d) {
        memcpy(system,d.system,sizeof(system));dim=d.dim;lineSource=d.source;
        mode=Mode::Lines;edit();move(d.field<count()?d.field:0);
    }
    void snapshot(SolverDraft &d) {
        formula=&d.formula;
        if(mode==Mode::Ode){formula->extra.savedDisplay=display;formula->extra.resultFocus=pick;}
        snapshot(static_cast<LineDraft&>(d));
        memcpy(d.poly,poly,sizeof(poly));memcpy(d.raw,raw,sizeof(raw));memcpy(d.parm,parm,sizeof(parm));
        d.mode=mode;d.degree=degree;d.focus=field;
    }
    void restore(SolverDraft &d) {
        formula=&d.formula;
        restore(static_cast<const LineDraft&>(d));
        memcpy(poly,d.poly,sizeof(poly));memcpy(raw,d.raw,sizeof(raw));memcpy(parm,d.parm,sizeof(parm));
        mode=d.mode;degree=d.degree;move(d.focus<count()?d.focus:0);
        if(mode==Mode::Ode&&formula->extra.savedDisplay&&formula->extra.resultCount){
            formula->extra.restoreEndpoint(out);display=true;pick=formula->extra.resultFocus<out.n?formula->extra.resultFocus:0;
        }
    }
    bool vector(char (&text)[192]) const {
        if(mode!=Mode::Lines||!display||out.limited||out.n!=dim)return false;
        char *p=text;*p++='[';
        double shown[4];
        for(unsigned i=0;i<out.n;++i) {
            char tmp[32];calc_decimal::format(tmp,out.x[i],14);
            if(!parseDecimal(tmp,shown[i]))return false;
            if(i)*p++=',';
            const size_t n=strlen(tmp);memcpy(p,tmp,n);p+=n;
            if(!strchr(tmp,'.')&&!strchr(tmp,'e')){*p++='.';*p++='0';}
        }
        *p++=']';*p=0;
        return transfer::resolved(shown,out.n);
    }
    bool checkingLines() const {return mode==Mode::Lines&&display&&cursor!=0;}
    bool lineCheck(unsigned row,LineCheck &check) const {
        if(mode!=Mode::Lines||row>=dim||out.n!=dim)return false;
        double coefficients[5],shown[4];char text[32];
        for(unsigned j=0;j<dim;++j) {
            if(!parseDecimal(system[row][j],coefficients[j]))return false;
            calc_decimal::format(text,out.x[j],14);
            if(!parseDecimal(text,shown[j]))return false;
        }
        if(!parseDecimal(system[row][4],coefficients[dim]))return false;
        return checkLine(coefficients,shown,dim,check);
    }
    static constexpr double lineTolerance=1e-10;
    void solve(bool (*stop)()) {
        edit();pick=0;
        why=evaluate(stop);
        if (why==Issue::OK && stop()) why=Issue::Stopped;
        display=why==Issue::OK && out.n;
        if (!display) out.reset();
        else if(mode==Mode::Lines) {
            cursor=0;out.limited=false;
            for(unsigned i=0;i<dim;++i) {
                LineCheck c;
                const bool ok=lineCheck(i,c);
                out.error[i]=ok?c.relative:NAN;
                if(!ok||c.relative>lineTolerance)out.limited=true;
            }
        }
    }
    void component(char (&outText)[68],unsigned i) const {
        char re[32],im[32];
        calc_decimal::format(re,out.x[i],14);
        if (out.im[i]==0) { strcpy(outText,re);return; }
        calc_decimal::format(im,fabs(out.im[i]),14);
        snprintf(outText,sizeof(outText),"%s%c%s*i",re,out.im[i]<0?'-':'+',im);
    }
    // Exact CAS has its own math parser: don't confuse unsupported fast
    // numeric opcodes (or a free parameter a) with invalid symbolic input.
    // Keep the solve wrapper bounded to the selected equation fields.
    static bool symbolicEquation(const char *p) {
        if(!p||!*p)return false;
        unsigned depth=0,equals=0;
        for(const char *c=p;*c;++c) {
            const char k=*c;
            if(k=='('){if(++depth>14)return false;continue;}
            if(k==')'){if(!depth)return false;--depth;continue;}
            if(k=='='){if(depth||equals++||c==p||!c[1])return false;continue;}
            if(k==','){if(!depth)return false;continue;}
            if((k>='0'&&k<='9')||(k>='a'&&k<='z')||(k>='A'&&k<='Z')||
               k=='_'||k==' '||k=='.'||k=='+'||k=='-'||k=='*'||k=='/'||k=='^')continue;
            return false;
        }
        return !depth;
    }
    // Build the exact-entry route only on request. Use the spelled
    // coefficients and expressions rather than reformatting binary64 values.
    Issue symbolic(char *text,size_t cap) {
        if(mode==Mode::Formula||extended())return Issue::Parse;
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
            for(unsigned i=0;i<1u+two();++i) {
                if(!symbolicEquation(raw[i+two()])){move(i);return Issue::Parse;}
            }
            if (two()) {
                w.put("[");w.put(raw[1]);w.put(",");w.put(raw[2]);w.put("],[x,y])");
            } else { w.put(raw[0]);w.put(",x)"); }
        }
        return w.left ? Issue::OK : Issue::TooLong;
    }
};
} // namespace study

#if !defined(HP39_WORKBENCH_SPLIT) || defined(HP39_EQUATION_EVALUATION_OWNER)
#include "EquationEvaluate.h"
#endif

