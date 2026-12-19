#pragma once
#include <stdint.h>
#include <string.h>

// Bare Giac constants displayed by Calc and SYMB. This never decodes or
// rewrites the buffer: byte offsets, clipboard, persistence and CAS agree.
struct CalcConstantToken {
    uint8_t kind, bytes;
};
static constexpr uint8_t CalcPi=1, CalcInfinity=2;

static inline bool calcSymbolByte(unsigned char c) {
    return (c>='a' && c<='z') || (c>='A' && c<='Z') ||
           (c>='0' && c<='9') || c=='_' || c>=128;
}

// Giac uses U+2221 (measured angle) as its polar operator. It is a
// delimiter, not part of an identifier, even without intervening ASCII space.
static inline bool calcPolarAngleAt(const char *s) {
    return uint8_t(s[0])==0xe2 && uint8_t(s[1])==0x88 && uint8_t(s[2])==0xa1;
}
static inline bool calcPolarAngleBefore(const char *s,int at) {
    return at>=3 && uint8_t(s[at-1])==0xa1 && calcPolarAngleAt(s+at-3);
}

// The caller knows whether the offset lies in a quoted region. Compare
// both identifier boundaries; e.g. "pilot", "floor" and "oo2" stay as text.
static inline CalcConstantToken calcConstantAt(const char *s,int at) {
    const char *p=s+at;
    const char c=*p;
    if ((c!='p' && c!='i' && c!='o') || (at && calcSymbolByte(p[-1]) && !calcPolarAngleBefore(s,at))) return {};
    const int n=c=='p' ? (!strncmp(p,"pi",2) ? 2 : 0) :
                c=='o' ? (!strncmp(p,"oo",2) ? 2 : 0) :
                !strncmp(p,"infinity",8) ? 8 : !strncmp(p,"inf",3) ? 3 : 0;
    return n && (!calcSymbolByte(p[n]) || calcPolarAngleAt(p+n))
        ? CalcConstantToken{c=='p' ? CalcPi : CalcInfinity,uint8_t(n)}
        : CalcConstantToken{};
}

static inline char calcConstQuoteBefore(const char *s,int at) {
    char quote=0;
    for (int i=0;i<at;++i) {
        const char c=s[i];
        if (quote) {
            if (c==quote) quote=0;
            else if (quote=='"' && c=='\\') ++i;
        } else if (c=='"' || c=='`') quote=c;
    }
    return quote;
}

// Report a strict interior crossing; endpoints themselves are legal.
// The very common numeric/operator caret does not enter the lexer.
static inline int calcConstantAcross(const char *s,int len,int at,int *span) {
    if (at<=0 || at>=len) return -1;
    const char prev=s[at-1];
    if (prev!='p' && prev!='i' && prev!='n' && prev!='f' && prev!='t' && prev!='o') return -1;
    if (!calcSymbolByte(s[at])) return -1;
    int start=at-1;
    while (start && at-start<8 && calcSymbolByte(s[start-1])) --start;
    const auto token=calcConstantAt(s,start);
    if (token.bytes<=at-start || calcConstQuoteBefore(s,start)) return -1;
    *span=token.bytes;
    return start;
}

static inline int calcConstantBefore(const char *s,int at) {
    if (at<2) return 0;
    const char c=s[at-1];
    const int n=c=='i' || c=='o' ? 2 : c=='f' ? 3 : c=='y' ? 8 : 0;
    if (!n || n>at) return 0;
    const int start=at-n;
    const auto token=calcConstantAt(s,start);
    return token.bytes==n && !calcConstQuoteBefore(s,start) ? n : 0;
}
