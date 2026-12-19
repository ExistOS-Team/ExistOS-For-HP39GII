#pragma once
#include "CalcOperatorForm.h"
#include <cstring>

namespace CalcNaturalSyntax {
// Cache matching delimiters and distinguish quotes without allocating memory.
struct PairMap {
    static constexpr int Max = 191;
    static constexpr unsigned char None=255;
    unsigned char match[Max+1];
    unsigned char quoteBits[(Max+8)/8]{};
    int size;
    int pair(int i) const { return match[i]==None ? -1 : match[i]; }
    bool quoted(int i) const { return (quoteBits[i/8]>>(i%8))&1; }
    void mark(int i) { quoteBits[i/8]|=1u<<(i%8); }
    void unwind(int& top) {
        while (top>=0) {
            const int a=top;
            top=pair(a);
            match[a]=None;
        }
    }
    explicit PairMap(const char* s, int length=-1)
        : size(length>=0 ? length : static_cast<int>(std::strlen(s))) {
        if (size > Max) return;
        // Unmatched openers temporarily link to their parent; each malformed
        // or unfinished chain is cleared before its entries become visible.
        int top=-1; char quote=0;
        for (int i=0; i<size; ++i) {
            match[i]=None;
            const char c=s[i];
            if (quote) {
                mark(i);
                if (quote=='"' && c=='\\' && i+1<size) {
                    ++i; match[i]=None; mark(i);
                } else if (c==quote) quote=0;
            } else if (c=='"' || c=='`') {
                mark(i); quote=c;
            } else if (c=='(' || c=='[' || c=='{') {
                match[i]=top<0 ? None : static_cast<unsigned char>(top);
                top=i;
            } else if (c==')' || c==']' || c=='}') {
                const char open=c==')'?'(':c==']'?'[':'{';
                if (top>=0 && s[top]==open) {
                    const int a=top; top=pair(a);
                    match[a]=static_cast<unsigned char>(i);
                    match[i]=static_cast<unsigned char>(a);
                } else unwind(top);
            }
        }
        unwind(top);
        match[size]=None;
        if (quote) mark(size);
    }

};


enum CallKind : uint8_t { NoCall, Sqrt, Absolute, Root, Surd, Binomial, LogBase,
                         Integral, Sum, Product, Limit, Derivative };
struct Call {
    CallKind kind;
    uint8_t count, start, end;
    uint8_t a[4], b[4];
};

inline void literalRange(const char *s,const PairMap &pairs,int &a,int &b) {
    for (;;) {
        while (a<b && (s[a]==' ' || s[a]=='\t')) ++a;
        while (a<b && (s[b-1]==' ' || s[b-1]=='\t')) --b;
        if (a>=b || s[a]!='(' || pairs.pair(a)!=b-1) break;
        ++a; --b;
    }
}
inline bool usesLiteralName(const char *s,const PairMap &pairs,const Call &call) {
    if (call.kind!=Root && call.kind!=Absolute) return false;
    int a=call.a[0],b=call.b[0];
    literalRange(s,pairs,a,b);
    if (a>=b) return false;
    if (call.kind==Absolute) {
        if (b-a>=5 && !strncmp(s+a,"list[",5)) a+=4;
        else if (b-a>=7 && !strncmp(s+a,"matrix[",7)) a+=6;
        // abs on an explicit collection is not scalar magnitude (and
        // the matrix overload is not det). Keep its function name.
        return s[a]=='[' && pairs.pair(a)==b-1;
    }
    if (s[a]!='-') return false;
    ++a;
    literalRange(s,pairs,a,b);
    if (!calc_operator_form::realLiteral(s+a,b-a)) return false;
    a=call.a[1]; b=call.b[1];
    literalRange(s,pairs,a,b);
    if (a<b && (s[a]=='+' || s[a]=='-')) {
        ++a;
        literalRange(s,pairs,a,b);
    }
    // For a negative real base, odd integer root can be the complex
    // principal power, which is not the schoolbook real odd radical.
    return calc_operator_form::oddIntegerLiteral(s+a,b-a);
}

inline Call call(const char *s,const PairMap& pairs,int i,int limit) {
    if ((i && calcSymbolByte(s[i-1])) || pairs.quoted(i)) return {};
    struct Name { char text[10]; CallKind kind; uint8_t len, argc; };
    // Group aliases by their first byte: each atom probes no more than
    // three entries, while plain text avoids scanning the named forms.
    static constexpr Name names[]={
        {"abs",Absolute,3,1<<1}, {"binomial",Binomial,8,1<<2}, {"comb",Binomial,4,1<<2},
        {"diff",Derivative,4,(1<<2)|(1<<3)}, {"derive",Derivative,6,(1<<2)|(1<<3)},
        {"int",Integral,3,(1<<2)|(1<<4)}, {"integrate",Integral,9,(1<<2)|(1<<4)},
        {"limit",Limit,5,(1<<3)|(1<<4)}, {"logb",LogBase,4,1<<2},
        {"product",Product,7,1<<4}, {"root",Root,4,1<<2},
        {"sqrt",Sqrt,4,1<<1}, {"surd",Surd,4,1<<2}, {"sum",Sum,3,1<<4}
    };
    struct Span { uint8_t begin,end; };
    static constexpr Span byInitial[]={
        {0,1},{1,2},{2,3},{3,5},{},{},{},{},{5,7},{},{},
        {7,9},{},{},{},{9,10},{},{10,11},{11,14}
    };
    static_assert(sizeof(byInitial)/sizeof(*byInitial)=='s'-'a'+1, "A-S dispatch");
    static_assert(sizeof(names)/sizeof(*names)==14, "Keep initial ranges in sync");
    const unsigned bucket=unsigned(static_cast<unsigned char>(s[i]))-'a';
    if (bucket>=sizeof(byInitial)/sizeof(*byInitial)) return {};
    for (int at=byInitial[bucket].begin; at<byInitial[bucket].end; ++at) {
        const auto &name=names[at];
        const int open=i+name.len;
        if (open>=limit || s[open]!='(' || strncmp(s+i,name.text,name.len)) continue;
        const int close=pairs.pair(open);
        if (close<=open || close>=limit) return {};
        Call v={name.kind,1,uint8_t(i),uint8_t(close+1),{uint8_t(open+1)},{}};
        for (int at=open+1;at<close;++at) {
            if (pairs.quoted(at)) continue;
            const int nested=pairs.pair(at);
            if (nested>at) {at=nested;continue;}
            if (s[at]==',') {
                if (v.count==4) return {};
                v.b[v.count-1]=at;
                v.a[v.count++]=at+1;
            }
        }
        v.b[v.count-1]=close;
        if (!(name.argc&(1<<v.count))) return {};
        if (name.kind==Binomial && name.len==8 &&
            !calc_operator_form::binomialIndexLiteral(s,v.a[1],v.b[1])) return {};
        if (name.len==3 && name.kind==Integral && v.count==2) {
            // int("ff",16) is base conversion, not calculus. Never trade the
            // visible command name and radix for an integral sign here.
            int start=v.a[0];
            while (start<v.b[0] && (s[start]==' ' || s[start]=='\t')) ++start;
            if (start<v.b[0] && s[start]=='"') return {};
        }
        return usesLiteralName(s,pairs,v) ? Call{} : v;
    }
    return {};
}
}
