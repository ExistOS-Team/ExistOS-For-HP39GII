#pragma once
#include "CalcNaturalTokens.h"

// A visual projection, not a lexer for Giac. Never rewrite a draft,
// history, pasted input, quoted name or string. Natural rendering still
// decides independently which structures really fit its two-dimensional view.
namespace CalcLinearMath {
using CalcNaturalTokens::Token;

inline bool math(Token t) {
    return t.bytes && t.symbol<ui_math_ink::MATH_SYM_COUNT;
}
using CalcNaturalTokens::unicodeAt;
using CalcNaturalTokens::continuation;
inline int unicodeStart(const char *s,int i) {
    int a=i>0 ? i-1 : 0;
    while (a>0 && i-a<2 && continuation(s[a])) --a;
    return a;
}
inline bool mathBefore(const char *s,int i) {
    if (!i || !continuation(s[i-1])) return false;
    const int a=unicodeStart(s,i-1);
    return a+unicodeAt(s,a).bytes==i;
}
inline bool asciiName(unsigned char c) {return c<128 && calcSymbolByte(c);}
inline bool nameLead(unsigned char ch) {
    switch (ch) {
    case 'p':case 'i':case 'o':case 't':case 'a':case 'b':case 'g':
    case 'd':case 'D':case 'l':case 'm':case 's':return true;
    default:return false;
    }
}
inline Token at(const char *s,int i) {
    const unsigned char ch=s[i];
    if (ch>=128) return unicodeAt(s,i);
    if (ch=='*' && i && s[i-1]=='*') return {}; // keep every asterisk in **
    const bool word=nameLead(ch);
    if (!word && ch!='-' && ch!='*' && ch!='<' && ch!='>' && ch!='!') return {};
    auto token=CalcNaturalTokens::at(s,i);
    if (token.bytes || !word || (i && calcSymbolByte(s[i-1]) && !mathBefore(s,i)))
        return token;
    // A *recognized* UTF-8 math delimiter can bound an ASCII name.
    // Do not decompose an arbitrary non-ASCII Giac identifier.
    int n=0;
    while (n<8 && asciiName(s[i+n])) ++n;
    if ((i && continuation(s[i-1])) || math(unicodeAt(s,i+n))) {
        if (calcSymbolByte(s[i+n]) && !math(unicodeAt(s,i+n))) return {};
        char word[9];
        memcpy(word,s+i,n);
        word[n]=0;
        return CalcNaturalTokens::at(word,0);
    }
    return token;
}

// Treat opaque source spans as literal text, including their delimiters.
// In particular x/* alpha != beta */y must never look like x/·...·/y.
struct Literal {
    char kind=0;
    uint8_t rest=0;
    bool take(const char *p) {
        const char c=*p;
        if (rest) { --rest; return true; }
        if (kind=='"') {
            if (c==kind) kind=0;
            else if (c=='\\' && p[1]) rest=1;
            return true;
        }
        if (kind=='`') { if (c==kind) kind=0; return true; }
        if (kind=='/' && (c=='\n' || c=='\r')) kind=0;
        if (kind=='*' && c=='*' && p[1]=='/') { kind=0; rest=1; return true; }
        if ((kind=='+' || kind=='-') && c==kind && p[1]==kind && p[2]=='#') {
            kind=0; rest=2; return true;
        }
        if (kind) return true;
        if (c=='"' || c=='`') { kind=c; return true; }
        if (c=='/' && (p[1]=='/' || p[1]=='*')) { kind=p[1]; rest=1; return true; }
        if (c=='#' && (p[1]=='+' || p[1]=='-') && p[2]==p[1]) {
            kind=p[1]; rest=2; return true;
        }
        return false;
    }
};
inline bool literalAt(const char *s,int i) {
    Literal lit;
    for (int a=0;a<i;++a) lit.take(s+a);
    return lit.take(s+i);
}

// Cursor and selection treat a substituted symbol as one unit. Literal
// syntax such as ** and := deliberately stays two editable characters.
inline int crossing(const char *s,int n,int pos,int *span) {
    if (pos<=0 || pos>=n) return -1;
    int first=pos-1;
    if (continuation(s[pos])) return CalcNaturalTokens::unicodeCrossing(s,n,pos,span);
    else if (asciiName(s[pos])) {
        if (!asciiName(s[first])) return -1;
        while (first && pos-first<8 && asciiName(s[first-1])) --first;
    } else if (s[pos]!='=' && s[pos]!='>') return -1;
    const auto t=CalcLinearMath::at(s,first);
    if (!math(t) || t.bytes<=pos-first || literalAt(s,first)) return -1;
    *span=t.bytes;
    return first;
}
inline int before(const char *s,int at) {
    if (at<2) return 0;
    int bytes=0;
    const int start=crossing(s,at,at-1,&bytes);
    return start>=0 && start+bytes==at ? bytes : 0;
}
}
