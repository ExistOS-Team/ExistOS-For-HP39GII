#pragma once
#include "CalcConstantTokens.h"
#include "../../../graphics/UIMathGlyph.h"

// Natural view only. Leave Linear, SYMB, CAS, and the authorities for storage
// and clipboard in their original bytes. A token's endpoints are edit boundaries.
namespace CalcNaturalTokens {
struct Token {
    uint8_t symbol, bytes;
    constexpr Token(uint8_t glyph=ui_math_ink::MATH_SYM_COUNT,uint8_t count=0)
        : symbol(glyph),bytes(count) {}
    int width() const {
        return symbol<ui_math_ink::MATH_SYM_COUNT ? ui_math_ink::symbolWidth(symbol) : bytes*6;
    }
};
inline bool continuation(unsigned char c) { return (c&0xc0)==0x80; }

// Treat the UTF-8 spelling of an actual glyph as one cell even in a string
// or quoted name. ASCII-to-math substitutions remain disabled there.
inline Token unicodeAt(const char *s,int i) {
    using namespace ui_math_ink;
    const auto *p=reinterpret_cast<const unsigned char*>(s+i);
    if (p[0]==0xc2) {
        if (p[1]==0xb7) return {MATH_SYM_DOT,2};
        if (p[1]==0xb1) return {MATH_SYM_PM,2};
    }
    if (p[0]==0xc3 && p[1]==0x97) return {MATH_SYM_TIMES,2};
    if (p[0]==0xe2 && p[1]==0x89) {
        if (p[2]==0xa0) return {MATH_SYM_NE,3};
        if (p[2]==0xa4) return {MATH_SYM_LE,3};
        if (p[2]==0xa5) return {MATH_SYM_GE,3};
    }
    if (p[0]==0xe2 && p[1]==0x86 && p[2]==0x92) return {MATH_SYM_ARROW,3};
    if (p[0]==0xe2 && p[1]==0x88) {
        if (p[2]==0x92) return {MATH_SYM_MINUS,3};
        if (p[2]==0xa1) return {MATH_SYM_ANGLE,3};
    }
    return {};
}

inline int unicodeCrossing(const char *s,int n,int pos,int *bytes) {
    if (pos<=0 || pos>=n || !continuation(s[pos])) return -1;
    int start=pos-1;
    if (start>0 && continuation(s[start])) --start;
    const Token t=unicodeAt(s,start);
    if (t.bytes<=pos-start || start+t.bytes>n) return -1;
    *bytes=t.bytes;
    return start;
}

inline Token at(const char *s,int i) {
    using namespace ui_math_ink;
    const auto c=calcConstantAt(s,i);
    if (c.bytes)
        return {uint8_t(c.kind==CalcPi ? MATH_SYM_PI : MATH_SYM_INF),c.bytes};
    const unsigned char ch=s[i];
    if (ch>=128) return unicodeAt(s,i);
    switch (ch) {
        case '<': if (s[i+1]=='=') return {MATH_SYM_LE,2}; break;
        case '>': if (s[i+1]=='=') return {MATH_SYM_GE,2}; break;
        case '!': if (s[i+1]=='=') return {MATH_SYM_NE,2}; break;
        case '-': return s[i+1]=='>' ? Token{MATH_SYM_ARROW,2} : Token{MATH_SYM_MINUS,1};
        case '*': return s[i+1]=='*' ? Token{MATH_SYM_COUNT,2} : Token{MATH_SYM_DOT,1};
        case ':': if (s[i+1]=='=') return {MATH_SYM_COUNT,2}; break;
        case '+':
            // In Giac x+-y means x+(-y); it is not a two-answer operator.
            break;
        default: break;
    }
    if ((i && calcSymbolByte(s[i-1]) && !calcPolarAngleBefore(s,i)) ||
        !(ch=='t' || ch=='a' || ch=='b' || ch=='g' || ch=='d' || ch=='D' ||
          ch=='l' || ch=='m' || ch=='s' || ch=='o')) return {};
    struct Word { char name[7]; uint8_t len; };
    static constexpr Word words[]={
        {"theta",5},{"alpha",5},{"beta",4},{"gamma",5},{"delta",5},{"Delta",5},
        {"lambda",6},{"mu",2},{"sigma",5},{"omega",5}
    };
    for (int j=0;j<int(sizeof words/sizeof words[0]);++j) {
        const auto &w=words[j];
        if (ch==w.name[0] && !strncmp(s+i,w.name,w.len) && (!calcSymbolByte(s[i+w.len]) || calcPolarAngleAt(s+i+w.len)))
            return {uint8_t(MATH_SYM_THETA+j),w.len};
    }
    return {};
}
inline int crossing(const char *s,int n,int pos,int *bytes) {
    if (pos<=0 || pos>=n) return -1;
    const unsigned char next=s[pos];
    if (continuation(next)) return unicodeCrossing(s,n,pos,bytes);
    if (!calcSymbolByte(next) && next!='=' && next!='>' && next!='*') return -1;
    const unsigned char prev=s[pos-1];
    if (!calcSymbolByte(prev) && prev!='<' && prev!='>' && prev!=':' &&
        prev!='!' && prev!='-' && prev!='*') return -1;
    int start=pos-1;
    while (start>0 && pos-start<8 && calcSymbolByte(s[start]) && calcSymbolByte(s[start-1]))
        --start;
    const Token t=at(s,start);
    if (t.bytes<=pos-start || calcConstQuoteBefore(s,start)) return -1;
    *bytes=t.bytes;
    return start;
}
inline int snap(const char *s,int n,int pos,bool left) {
    int bytes;
    const int a=crossing(s,n,pos,&bytes);
    return a<0 ? pos : left ? a : a+bytes;
}
inline int before(const char *s,int pos) {
    if (pos<2) return 0;
    int bytes;
    // Endpoints can be adjacent: asking just inside the candidate also
    // handles bounds safely without trying arbitrary token substrings.
    const int a=crossing(s,pos,pos-1,&bytes);
    return a>=0 && a+bytes==pos ? bytes : 0;
}
}
