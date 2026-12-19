#pragma once
#include "CalcConstantTokens.h"

// Presentation predicates, not evaluator validation. Conservative fallback
// preserves the original call for overloads with other meanings.
namespace calc_operator_form {
inline bool digit(unsigned char c) { return c>='0' && c<='9'; }
inline bool identifier(const char *s,int n) {
    if (n<=0 || !calcSymbolByte(s[0]) || digit(s[0])) return false;
    for (int i=1;i<n;++i) if (!calcSymbolByte(s[i])) return false;
    return !calcConstantAt(s,0).bytes;
}
inline bool integerOrder(const char *s,int n) {
    if (n<=0) return false;
    for (int i=0;i<n;++i) if (!digit(s[i])) return false;
    return true;
}
// binomial(n,p) with a probability is a distribution, not n choose p.
inline bool binomialIndexLiteral(const char *s,int from,int to) {
    while (from<to && (s[from]==' ' || s[from]=='\t')) ++from;
    while (from<to && (s[to-1]==' ' || s[to-1]=='\t')) --to;
    return integerOrder(s+from,to-from);
}
inline bool realLiteral(const char *s,int n) {
    int i=0, digits=0;
    while (i<n && digit(s[i])) { ++i; ++digits; }
    if (i<n && s[i]=='.') {
        ++i;
        while (i<n && digit(s[i])) { ++i; ++digits; }
    }
    if (!digits) return false;
    if (i<n && (s[i]=='e' || s[i]=='E')) {
        ++i;
        if (i<n && (s[i]=='+' || s[i]=='-')) ++i;
        const int exponent=i;
        while (i<n && digit(s[i])) ++i;
        if (i==exponent) return false;
    }
    return i==n;
}
inline bool oddIntegerLiteral(const char *s,int n) {
    return integerOrder(s,n) && ((s[n-1]-'0')&1);
}
inline bool variableField(const char *s,int from,int to) {
    while (from<to && (s[from]==' ' || s[from]=='\t')) ++from;
    while (from<to && (s[to-1]==' ' || s[to-1]=='\t')) --to;
    return from==to || identifier(s+from,to-from);
}
inline bool orderField(const char *s,int from,int to) {
    while (from<to && (s[from]==' ' || s[from]=='\t')) ++from;
    while (from<to && (s[to-1]==' ' || s[to-1]=='\t')) --to;
    return from==to || integerOrder(s+from,to-from);
}
}
