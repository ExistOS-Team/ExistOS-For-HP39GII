#pragma once
#include "FormulaLibrary.h"
namespace study {
// Favorited formula text, not measured values. Every load starts with blank
// known fields; no accidental carry-over of data from another experiment.
struct FormulaFavorites {
    static constexpr unsigned count=4;
    char slot[count][64]{};
    bool blocked=false;
    static bool valid(const char *s) {
        if(!s||!*s||strlen(s)>=64)return false;
        int depth=0;unsigned eq=0;bool variable=false;
        for(const char *p=s;*p;++p) {
            const char c=*p;
            if(c=='('){if(++depth>14)return false;}
            else if(c==')'){if(--depth<0)return false;}
            else if(c=='='){if(depth||eq++||p==s||!p[1])return false;}
            else if(isalpha((unsigned char)c)||c=='_')variable=true;
            else if(!strchr("0123456789.+-*/^ ,",c))return false;
        }
        return !depth&&eq==1&&variable;
    }
};
// Bounded local numerical formula; no context or variable assignments.
struct FormulaDraft {
    ExtendedDraft extra;
    char raw[64]="p*v=n*r*t";
    char names[8][9]{};
    char values[8][16]{};
    char limits[3][16]={"0","100","1"};
    uint8_t n=0,unknown=255,focus=0; // 1 categories, 2 preset picker, 3 favorites, 4 replace confirm, 5 bounds/seed modal
    FormulaFavorites favorites;
    bool fieldsCurrent=false,favoriteDirect=false,autoRange=true;
    bool loadExpression(const char *expr){
        if(!FormulaFavorites::valid(expr))return false;
        char previous[64];const bool wasCurrent=fieldsCurrent;strcpy(previous,raw);strcpy(raw,expr);
        if(!scan()){strcpy(raw,previous);fieldsCurrent=wasCurrent;return false;}
        memset(values,0,sizeof values);focus=0;favoriteDirect=false;autoRange=true;unknown=0;
        strcpy(limits[0],"0");strcpy(limits[1],"100");strcpy(limits[2],"1");
        return true;
    }
    bool load(unsigned i){return i<24&&loadExpression(formulaPresets[i].expr);}
    bool loadFavorite(unsigned i){return i<FormulaFavorites::count&&loadExpression(favorites.slot[i]);}
    int missing()const{
        double nval;
        for(unsigned i=0;i<n;++i)if(i!=unknown&&!parseDecimal(values[i],nval))return int(i+1);
        if(!autoRange){for(unsigned i=0;i<3;++i)if(!parseDecimal(limits[i],nval))return int(n+1+i);}
        return -1;
    }
    static bool letter(char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';}
    static bool digitChar(char c){return c>='0'&&c<='9';}
    // Only consume an exponent with at least one digit. 2E (symbol E)
    // is implicit multiplication; 2E-3 is a scientific literal.
    static const char *numberEnd(const char *p){
        while(digitChar(*p)||*p=='.')++p;
        if(*p=='e'||*p=='E'){
            const char *q=p+1;if(*q=='+'||*q=='-')++q;
            if(digitChar(*q)){p=q+1;while(digitChar(*p))++p;}
        }
        return p;
    }
    static bool sameName(const char *a,const char *b) {
        for(;*a&&*b;++a,++b)if(tolower((unsigned char)*a)!=tolower((unsigned char)*b))return false;
        return *a==*b;
    }
    // Exact names are always independent. Optional transfer of old field
    // values when replacing a draft recognizes a one-to-one case correction;
    // explicitly distinct V/v in either formula forbid a folded match.
    bool importExpression(const char *expr) {
        if(!FormulaFavorites::valid(expr))return false;
        char previous[64];strcpy(previous,raw);const bool wasCurrent=fieldsCurrent;
        strcpy(raw,expr);
        if(scan(true))return true;
        strcpy(raw,previous);fieldsCurrent=wasCurrent;return false;
    }
    bool scan(bool renamed=false) {
        fieldsCurrent=false;if(!FormulaFavorites::valid(raw))return false;
        // While typing, do not expose stale fields for a dangling operator.
        const char *sep=strchr(raw,'='),*end=raw+strlen(raw);
        while(end>sep+1&&end[-1]==' ')--end;
        while(sep>raw&&sep[-1]==' ')--sep;
        if(sep==raw||strchr("+-*/^(=,",sep[-1])||strchr("+-*/^(=,",end[-1]))return false;
        char next[8][9]{},v[8][16]{};
        unsigned count=0;uint8_t selected=255;
        for(const char *p=raw;*p;) {
            // Skip decimal exponent as part of a number.
            if(digitChar(*p)||*p=='.') {
                p=numberEnd(p);
                continue;
            }
            if(!letter(*p)){++p;continue;}
            const char *s=p++;while(letter(*p)||digitChar(*p))++p;
            const unsigned len=p-s;const char *q=p;while(*q==' ')++q;
            if(*q=='('||(len==2&&!strncmp(s,"pi",2)))continue;
            if(len>8)return false;
            unsigned i=0;while(i<count&&(strlen(next[i])!=len||strncmp(next[i],s,len)))++i;
            if(i<count)continue;
            if(count==8)return false;
            memcpy(next[count],s,len);
            ++count;
        }
        if(!count||!strchr(raw,'='))return false;
        for(unsigned i=0;i<count;++i){
            unsigned j=0;while(j<n&&strcmp(names[j],next[i]))++j;
            if(renamed&&j==n){
                unsigned old=0,now=0,candidate=n;
                for(unsigned k=0;k<n;++k)if(sameName(names[k],next[i])){++old;candidate=k;}
                for(unsigned k=0;k<count;++k)if(sameName(next[k],next[i]))++now;
                if(old==1&&now==1)j=candidate;
            }
            if(j<n){strcpy(v[i],values[j]);if(j==unknown)selected=i;}
        }
        memcpy(names,next,sizeof names);memcpy(values,v,sizeof values);n=count;unknown=selected<count?selected:0;fieldsCurrent=true;return true;
    }
    template<class Stop> Issue solve(bool degrees,Answers &out,Stop stop) {
        if(!scan()||unknown>=n)return Issue::Parse;
        double q[3]={0,100,1},known[8];
        if(autoRange){
            if(!parseDecimal(limits[2],q[2]))q[2]=1.;
        }else{
            for(unsigned i=0;i<3;++i)if(!parseDecimal(limits[i],q[i]))return Issue::Number;
        }
        for(unsigned i=0;i<n;++i)if(i!=unknown&&!parseDecimal(values[i],known[i]))return Issue::Number;
        struct Program {
            uint8_t op[80],arg[80];double constants[32];int n;bool deg;
            bool operator()(int,double x,double,double &z)const{return auditedRpn(op,arg,constants,n,x,0,deg,&z)&&isfinite(z);}
        };
        struct Block {Program program;char buf[512];};
        SolverScratch<Block> scratch;if(!scratch.p)return Issue::Unstable;
        auto &program=scratch.p->program;auto &buf=scratch.p->buf;
        unsigned used=0,eq=0;
        auto put=[&](const char *s,unsigned len){if(used+len>=sizeof(buf))return false;memcpy(buf+used,s,len);used+=len;buf[used]=0;return true;};
        put("(",1);
        for(const char *p=raw;*p;) {
            if(*p=='='){if(eq++||!put(")-(",3))return Issue::Parse;++p;continue;}
            const char *s=p;
            if(digitChar(*p)||*p=='.'){
                p=numberEnd(p);
            } else if(letter(*p)){
                ++p;while(letter(*p)||digitChar(*p))++p;
                const unsigned len=p-s;const char *r=p;while(*r==' ')++r;
                if(*r!='('){
                    unsigned j=0;while(j<n&&(strlen(names[j])!=len||strncmp(names[j],s,len)))++j;
                    if(j<n){
                        if(j==unknown){if(!put("x",1))return Issue::TooLong;}
                        else if(!put("(",1)||!put(values[j],strlen(values[j]))||!put(")",1))return Issue::TooLong;
                        continue;
                    }
                }
            } else ++p;
            if(!put(s,p-s))return Issue::TooLong;
        }
        if(eq!=1||!put(")",1))return Issue::Parse;
        RpnCompiler c{};c.p=buf;c.out_op=program.op;c.out_arg=program.arg;c.out_consts=program.constants;c.max_ops=80;c.max_consts=32;
        if(!c.parseAll(10)||!c.saw_x)return Issue::Parse;
        for(int i=0;i<c.len;++i)if(program.op[i]==OP_FLOOR||program.op[i]==OP_CEIL||program.op[i]==OP_SIGN)return Issue::Parse;
        program.n=c.len;program.deg=degrees;
        if(!autoRange)return searchX(program,q[0],q[1],q[2],out,stop);
        // A numerical search cannot certify all roots. Cover both signs
        // at progressively wider scales, retain finer-window discoveries,
        // and never let a successful positive-only window hide a negative
        // root. The selected seed also receives a local window.
        const double seed=q[2];
        if(!isfinite(seed)||fabs(seed)>1e8)return Issue::Interval;
        const struct {double lo,hi;} windows[]={
            {fmax(-1e8,seed-10),fmin(1e8,seed+10)},
            {-10,10},{-100,100},{-1e4,1e4},{-1e6,1e6},{-1e8,1e8}
        };
        out.reset();
        for(const auto &w:windows){
            Answers stage;
            const double start=seed>=w.lo&&seed<=w.hi?seed:0.;
            const Issue status=searchX(program,w.lo,w.hi,start,stage,stop);
            if(status==Issue::Stopped){out.reset();return status;}
            if(status!=Issue::OK)continue;
            out.limited=out.limited||stage.limited;
            for(unsigned k=0;k<stage.n;++k) {
                const double x=stage.x[k],err=stage.error[k];
                unsigned pos=0;
                while(pos<out.n&&out.x[pos]<x)++pos;
                int match=-1;
                if(pos<out.n&&fabs(x-out.x[pos])<=1e-9*(1+fabs(x)))match=pos;
                else if(pos&&fabs(x-out.x[pos-1])<=1e-9*(1+fabs(x)))match=pos-1;
                if(match>=0){
                    if(err<out.error[match]){out.x[match]=x;out.error[match]=err;}
                    continue;
                }
                if(!out.append(x,err)){out.limited=true;continue;}
                for(unsigned j=out.n-1;j>pos;--j) {
                    out.x[j]=out.x[j-1];out.im[j]=out.im[j-1];out.error[j]=out.error[j-1];
                }
                out.x[pos]=x;out.im[pos]=0;out.error[pos]=err;
            }
        }
        return out.n?Issue::OK:Issue::NoRoot;

    }
};
}
