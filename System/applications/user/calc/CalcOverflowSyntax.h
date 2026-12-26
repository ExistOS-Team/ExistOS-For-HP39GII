#pragma once
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <cstdio>

// Deliberately ordinary, bounded scalar math for the independent overflow
// worker. This is a parser/normalizer, not a general CAS program evaluator.
// All emitted literals are finite floating point, all callable names fixed,
// and only x/y may occur as free identifiers. A caller can replace a
// directly stored finite numeric binding with a parenthesized literal;
// no other user expression is passed to CAS. Piecewise accepts one
// comparison and two scalar branches, not statements, stores or definitions.
namespace calc_overflow_syntax {
using Lookup=bool (*)(void *,const char *,size_t,double &);
struct Writer {
    char *out;size_t capacity,used;
    Writer(char *dst,size_t cap):out(dst),capacity(cap),used(0){}
    bool put(const char *s,size_t n){
        if(n>=capacity-used)return false;
        memcpy(out+used,s,n);used+=n;out[used]=0;return true;
    }
    bool ch(char c){return put(&c,1);}
    bool bound(double v){
        if(!std::isfinite(v)||fabs(v)>1e100||(v&&fabs(v)<1e-100))return false;
        char buf[32];const int n=std::snprintf(buf,sizeof(buf),"%.17g",v);
        if(n<=0||size_t(n)>=sizeof(buf))return false;
        const bool fp=strchr(buf,'.')||strchr(buf,'e')||strchr(buf,'E');
        return ch('(')&&put(buf,size_t(n))&&(fp||put(".0",2))&&ch(')');
    }
};
struct Parser {
    const char *p,*end;Writer &w;bool implicit;unsigned nodes,depth;
    Lookup lookup;void *bindings;
    Parser(const char *a,const char *b,Writer &out,bool imp,Lookup l,void *ctx):
        p(a),end(b),w(out),implicit(imp),nodes(0),depth(0),lookup(l),bindings(ctx){}
    void spaces(){while(p<end&&*p==' ')++p;}
    char peek(){spaces();return p<end?*p:0;}
    bool take(char c){if(peek()!=c)return false;++p;return w.ch(c);}
    bool node(){return ++nodes<=80;}
    static bool digit(char c){return c>='0'&&c<='9';}
    static bool letter(char c){return c>='a'&&c<='z';}
    bool number(bool exponent=false) {
        spaces();const char *a=p;
        if(exponent&&p<end&&(*p=='+'||*p=='-'))++p;
        bool any=false,fp=false;
        while(p<end&&digit(*p)){any=true;++p;}
        if(p<end&&*p=='.'){fp=true;++p;while(p<end&&digit(*p)){any=true;++p;}}
        if(!any)return false;
        if(p<end&&(*p=='e'||*p=='E')){
            fp=true;++p;if(p<end&&(*p=='+'||*p=='-'))++p;
            const char *b=p;unsigned e=0;
            while(p<end&&digit(*p)){e=e*10+unsigned(*p++-'0');if(e>100)return false;}
            if(p==b)return false;
        }
        const size_t n=size_t(p-a);char buf[25];
        if(n>=sizeof(buf))return false;
        memcpy(buf,a,n);buf[n]=0;char *tail;double q=std::strtod(buf,&tail);
        if(*tail||!std::isfinite(q)||fabs(q)>1e100||(q&&fabs(q)<1e-100))return false;
        // A nonzero text mantissa must not disappear into numeric zero.
        if(!q)for(const char *u=a;u<p&&*u!='e'&&*u!='E';++u)
            if(*u>='1'&&*u<='9')return false;
        // Literal-only bounded powers keep symbolic/exact expansion out of
        // the isolated evaluator's workload.
        if(exponent&&fabs(q)>16.)return false;
        return w.put(a,n)&&(fp||w.put(".0",2));
    }
    bool sum(){
        if(!product())return false;
        while(peek()=='+'||peek()=='-'){char c=*p++;if(!node()||!w.ch(c)||!product())return false;}
        return true;
    }
    bool product(){
        if(!unary())return false;
        while(peek()=='*'||peek()=='/'){char c=*p++;if(!node()||!w.ch(c)||!unary())return false;}
        return true;
    }
    bool unary(){
        while(peek()=='+'||peek()=='-'){char c=*p++;if(!node()||!w.ch(c))return false;}
        if(!atom())return false;
        if(peek()=='^'){++p;if(!node()||!w.ch('^'))return false;
            if(peek()=='('){if(!take('(')||!number(true)||!take(')'))return false;}
            else if(!number(true))return false;
        }
        return true;
    }
    bool compare(){
        if(!sum())return false;char a=peek();if(a!='<'&&a!='>'&&a!='='&&a!='!')return false;
        ++p;if(!w.ch(a))return false;
        if(p<end&&*p=='='){++p;if(!w.ch('='))return false;}
        else if(a=='='||a=='!')return false;
        return node()&&sum();
    }
    bool atom(){
        char c=peek();if(!node())return false;
        if(digit(c)||c=='.')return number();
        if(c=='('){
            if(++depth>12)return false;
            bool ok=take('(')&&sum()&&take(')');--depth;return ok;
        }
        if(!letter(c))return false;
        const char *a=p;while(p<end&&letter(*p))++p;
        const size_t n=size_t(p-a);
        auto is=[&](const char *s){return strlen(s)==n&&!memcmp(a,s,n);};
        if(is("x"))return w.ch('x');
        if(is("y"))return implicit&&w.ch('y');
        if(is("pi"))return w.put("3.141592653589793",17);
        const bool branch=is("piecewise"),multi=is("min")||is("max"),
          single=is("sin")||is("cos")||is("tan")||is("asin")||is("acos")||is("atan")||
                 is("ln")||is("log")||is("exp")||is("sqrt")||is("abs")||is("floor")||is("ceil")||is("sign");
        if(!(branch||multi||single)){
            double v;
            return n<=8&&lookup&&peek()!='('&&lookup(bindings,a,n,v)&&w.bound(v);
        }
        if(++depth>12||!w.put(a,n)||!take('('))return false;
        bool ok=false;
        if(branch)ok=compare()&&take(',')&&sum()&&take(',')&&sum()&&take(')');
        else if(multi){
            ok=sum()&&take(',')&&sum();
            unsigned args=2;while(ok&&peek()==','&&args<4){++args;ok=take(',')&&sum();}
            ok=ok&&take(')');
        }else ok=sum()&&take(')');
        --depth;return ok;
    }
    bool finish(){return sum()&&peek()==0&&p==end;}
};
inline bool normalize(const char *text,bool implicit,char *out,size_t cap,Lookup lookup=nullptr,void *bindings=nullptr){
    if(!text||!out||cap<16)return false;out[0]=0;
    const size_t n=strlen(text);if(!n||n>=192)return false;
    const char *end=text+n,*eq=nullptr;int depth=0;
    for(const char *p=text;p<end;++p){
        const char c=*p;
        if(c=='('){if(++depth>12)return false;}
        else if(c==')'){if(--depth<0)return false;}
        else if(!depth&&c=='='){if(eq||p+1==end||p[1]=='='||(p>text&&(p[-1]=='<'||p[-1]=='>'||p[-1]=='!')))return false;eq=p;}
    }
    if(depth)return false;Writer w{out,cap};
    if(eq&&implicit){
        Parser left{text,eq,w,true,lookup,bindings},right{eq+1,end,w,true,lookup,bindings};
        return w.ch('(')&&left.finish()&&w.put(")-(",3)&&right.finish()&&w.ch(')')&&left.nodes+right.nodes<=80;
    }
    if(eq){
        const char *p=text;while(p<eq&&*p==' ')++p;
        if(p==eq||*p++!='y')return false;while(p<eq&&*p==' ')++p;
        if(p!=eq)return false;text=eq+1;
    }
    Parser q{text,end,w,implicit,lookup,bindings};return q.finish();
}
}
