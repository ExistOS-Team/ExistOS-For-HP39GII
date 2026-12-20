#pragma once
#include "UILang.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// A structured editor for a subset of the ordinary rsolve template.
// No evaluation, variable lookup or approximation here. Reject unsupported
// fields instead of silently changing the order, truncating or rounding.
namespace calc_rec {

enum Field : uint8_t { A, B, C, First, Next, Count };
struct Form {
    // One more visible character than the longest accepted value (-32767/32767).
    // Overlength input can never become a valid truncated prefix.
    char cells[Count][14];
    bool second, startZero, editing, blocked;
    uint8_t dirty, savedAlpha;
    static constexpr uint8_t Footer=1u<<Count, Layout=1u<<7;
    const char *error;

    bool visible(int i) const { return second || (i!=B && i!=Next); }
    int start() const { return second && !startZero ? 1 : 0; }
};

inline bool natural(const char *&p,int limit,int &value) {
    if (*p<'0' || *p>'9' || (*p=='0' && p[1]>='0' && p[1]<='9')) return false;
    value=0;
    do {
        value=value*10+(*p++-'0');
        if (value>limit) return false;
    } while (*p>='0' && *p<='9');
    return true;
}

// Coefficients use small integers. Constants and seeds also allow literal
// exact fractions. In particular no octal-looking numbers or 0 denominators.
inline bool number(const char *p,bool weight,int &numerator) {
    const bool neg=*p=='-';
    if (neg) ++p;
    if (!natural(p,weight ? 127 : 32767,numerator)) return false;
    if (neg) numerator=-numerator;
    if (!*p) return true;
    int d;
    return !weight && *p++=='/' && natural(p,32767,d) && d>0 && !*p;
}

inline const char *validate(const Form &f,int &at,int &a,int &b,int &c) {
    int v[Count]={};
    for (int i=0;i<Count;++i) {
        if (!f.visible(i)) continue;
        at=i;
        if (!number(f.cells[i],i<C,v[i]))
            return i<C ? UI_TR("Use an integer from -127 to 127","-127 至 127 的整数") : UI_TR("Integer or p/q: |p|,q <= 32767; q>0","整数或分数：|p|、q<=32767，q>0");
        if (!v[i] && i==(f.second ? B : A))
            return f.second ? UI_TR("B must be nonzero. F1 for order 1","B 不能为零，F1 切一阶") : UI_TR("A must be nonzero","A 不能为零");
    }
    a=v[A]; b=v[B]; c=v[C];
    // Do not steer entries to the generic complex-root path. The exact
    // periodic cases have separate handling in the existing ARM solver.
    if (a*a+4*b<0 && !(b==-1 && (a==-1 || a==1))) {
        at=B;
        return UI_TR("Other complex roots: MATH > rsolve","其他复根：MATH 中选 rsolve");
    }
    return nullptr;
}

// Compose in UI scratch. The caller changes the draft only after the whole
// string fits, using the existing editor's atomic insert and one-key undo.
inline const char *compose(const Form &f,int &at,char *dst,size_t cap) {
    int a,b,c;
    if (const char *err=validate(f,at,a,b,c)) return err;
    auto put=[&](const char *s) {
        const size_t n=strlen(s);
        if (cap<=n) { cap=0; return; }
        memcpy(dst,s,n+1);
        dst+=n;
        cap-=n;
    };
    auto term=[&](int v,const char *s,const char *fn,bool prior) {
        if (!v) return;
        if (v<0) put("-");
        else if (prior) put("+");
        if (v!=1 && v!=-1) {
            put(v<0 ? s+1 : s);
            put("*");
        }
        put(fn);
    };
    put(f.second ? "rsolve(u(n+2)=" : "rsolve(u(n+1)=");
    term(a,f.cells[A],f.second ? "u(n+1)" : "u(n)",false);
    term(b,f.cells[B],"u(n)",a!=0);
    if (c) {
        if (c>0) put("+");
        put(f.cells[C]);
    }
    put(f.start() ? ",u(n),[u(1)=" : ",u(n),[u(0)=");
    put(f.cells[First]);
    if (f.second) {
        put(f.start() ? ",u(2)=" : ",u(1)=");
        put(f.cells[Next]);
    }
    put("])");
    return cap ? nullptr : UI_TR("Template too long","模板太长");
}
} // namespace calc_rec
