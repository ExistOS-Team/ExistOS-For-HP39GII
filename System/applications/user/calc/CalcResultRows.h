#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

// Private, non-expression payload in the live 256-byte Eval alternate.
// Exact small rational cells round to two decimal significant digits before
// encoding. +/-0 use two codes; other codes are exponent [-10,9], mantissa
// [10,99], sign. 2*(20*90)+2 <= 2^12, i.e. two printable sextets per cell.
namespace calc_result_rows {
constexpr unsigned Limit=8, Head=5, Capacity=Head+2*Limit*Limit+1;
static_assert(3602<=64*64 && Capacity<=256, "bounded display envelope");
constexpr char Digits[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

inline unsigned sextet(char c) {
    if (c>='A' && c<='Z') return c-'A';
    if (c>='a' && c<='z') return c-'a'+26;
    if (c>='0' && c<='9') return c-'0'+52;
    return c=='-' ? 62U : c=='_' ? 63U : 64U;
}

inline bool pack(const char (&decimal)[32],char *out) {
    const char *p=decimal, *end=p+sizeof(decimal);
    const bool negative=*p=='-';
    if (negative) ++p;
    unsigned whole=0, leading=0, seen=0, mantissa=0;
    bool point=false, figure=false;
    while (p<end && (*p=='.' || (*p>='0' && *p<='9'))) {
        const char c=*p++;
        if (c=='.') {
            if (point) return false;
            point=true;
            continue;
        }
        figure=true;
        if (!point) ++whole;
        if (!seen && c=='0') ++leading;
        else {
            if (seen<2) mantissa=10*mantissa+unsigned(c-'0');
            else if (c!='0') return false;
            ++seen;
        }
    }
    if (!figure || p==end) return false;
    int exp=int(whole)-int(leading)-1;
    if (*p=='e') {
        ++p;
        if (p==end) return false;
        const bool minus=*p=='-';
        if (*p=='+' || minus) ++p;
        int shift=0, n=0;
        while (p<end && *p>='0' && *p<='9') {
            if (++n>3) return false;
            shift=shift*10+(*p++-'0');
        }
        if (!n || p==end) return false;
        exp+=minus ? -shift : shift;
    }
    if (*p) return false;
    unsigned code=negative;
    if (seen) {
        if (exp< -10 || exp>9) return false;
        if (seen==1) mantissa*=10;
        code+=2U+2U*(90U*unsigned(exp+10)+mantissa-10U);
    }
    out[0]=Digits[code>>6];
    out[1]=Digits[code&63U];
    return true;
}

struct View {
    const char *payload=nullptr;
    unsigned rows=0, cols=0;
    bool sci=false;
    static View open(const char *text,unsigned shape) {
        const unsigned r=shape>>4, c=shape&15;
        if (!r || r>Limit || !c || c>Limit || !text ||
            text[0]!='@' || text[1]!='R' || text[2]!=(char)('0'+r) ||
            text[3]!=(char)('0'+c) || (text[4]!='A' && text[4]!='S'))
            return {};
        // Only the live mailbox may be supplied. No unbounded C string
        // walks; an early NUL, corrupt tag or extra byte refuses the panel.
        for (unsigned i=0;i<r*c;++i) {
            const unsigned a=sextet(text[Head+2*i]), b=sextet(text[Head+2*i+1]);
            if (a>=64 || b>=64 || (a<<6)+b>=3602U) return {};
        }
        if (text[Head+2*r*c]) return {};
        View v; v.payload=text+Head; v.rows=r; v.cols=c; v.sci=text[4]=='S'; return v;
    }

    bool cell(unsigned r,unsigned c,char (&text)[16]) const {
        if (!payload || r>=rows || c>=cols) return false;
        const char *src=payload+2*(r*cols+c);
        const unsigned a=sextet(src[0]), b=sextet(src[1]);
        if (a>=64 || b>=64) return false;
        unsigned code=(a<<6)+b;
        if (code>=3602U) return false;
        char *p=text;
        if (code&1U) *p++='-';
        if (code<2) { *p++='0'; *p=0; return true; }
        code=(code-2U)>>1;
        const int e=int(code/90U)-10;
        const unsigned m=code%90U+10;
        const char first='0'+m/10, second='0'+m%10;
        if (sci || e< -4 || e>=2) {
            *p++=first;
            if (second!='0') { *p++='.'; *p++=second; }
            *p++='e';
            if (e<0) *p++='-';
            const unsigned u=e<0 ? -e : e;
            if (u>=10) *p++='0'+u/10;
            *p++='0'+u%10;
        } else if (e==1) {
            *p++=first; *p++=second;
        } else {
            if (e<0) {
                *p++='0'; *p++='.';
                for (int k=-1;k>e;--k) *p++='0';
                *p++=first;
            } else {
                *p++=first;
                if (second!='0') *p++='.';
            }
            if (second!='0') *p++=second;
        }
        *p=0;
        return true;
    }
};
} // namespace calc_result_rows
