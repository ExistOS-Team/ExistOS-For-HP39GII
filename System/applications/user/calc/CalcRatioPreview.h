#pragma once

#include <stdint.h>
#include <tommath.h>
#include "CalcRatioDirect.h"

// Live, copyable decimal text of an already evaluated exact scalar ratio.
// No formatted text ever enters Ans or the CAS. No heap, binary float or rounding of printed operands.
namespace calc_ratio_preview {
constexpr int MAX_BITS = 1280;
constexpr int MAX_EXP = 307; // keep copied text far from float under/overflow
constexpr int MAX_DIGITS = 13;
static_assert(MP_DIGIT_BIT>=27 && MP_DIGIT_BIT<64, "ratio preview digit width");

// Stack-owned LibTomMath views. Only use leaf operations with explicit
// allocation guards; never pass these to mp_clear or let mp_grow run.
struct Scratch {
    static constexpr int CAPACITY = (MAX_BITS+MP_DIGIT_BIT-1)/MP_DIGIT_BIT + 4;
    mp_digit limbs[CAPACITY];
    mp_int v{0,CAPACITY,MP_ZPOS,limbs};
};
static_assert(sizeof(Scratch)*3<=720, "bounded ratio preview workspace");

inline bool makeMagnitude(mp_int &out, const mp_int *big, int small, bool &negative) {
    if (big) {
        if (big->used<=0 || big->used>out.alloc || big->used>big->alloc || !big->dp)
            return false;
        // Source operations are read-only; the old API predates const.
        mp_int view=*big;
        if (mp_count_bits(&view)>MAX_BITS || mp_copy(&view,&out)!=MP_OKAY) return false;
        negative^=out.sign==MP_NEG;
        out.sign=MP_ZPOS;
        return true;
    }
    const uint32_t word=small<0 ? 0U-uint32_t(small) : uint32_t(small);
    if (!word) return false;
    out.dp[0]=word&MP_MASK;
    out.dp[1]=uint64_t(word)>>MP_DIGIT_BIT;
    out.used=out.dp[1] ? 2 : 1;
    negative^=small<0;
    return true;
}
inline bool times(mp_int &a, mp_digit factor, mp_int &dst) {
    return a.used<=dst.alloc-2 && mp_mul_d(&a,factor,&dst)==MP_OKAY;
}
inline bool subtract(mp_int &a, mp_int &b) {
    // Caller proved a>=b>=0. s_mp_sub has no additional temporaries.
    return a.used<=a.alloc && s_mp_sub(&a,&b,&a)==MP_OKAY;
}

// Large retained fractions can exceed MAX_BITS without exceeding the
// Calc tree budget. Discard an equal count of low limbs from both parts.
// With s=2^(cut*MP_DIGIT_BIT), write n/s=N+u and d/s=D+v (0<=u,v<1).
// Then N/(D+1) <= n/d <= (N+1)/D. If endpoints straddle a decimal
// midpoint, compare the complete magnitudes to that midpoint exactly.
inline int commonCut(const mp_int *a,const mp_int *b) {
    if (!a || !b) return 0; // a native int cannot balance a >1280-bit value
    const int n=a->used,m=b->used;
    constexpr int inputLimit=(4096+MP_DIGIT_BIT-1)/MP_DIGIT_BIT;
    constexpr int keep=(MAX_BITS-1)/MP_DIGIT_BIT;
    const int small=n<m?n:m,large=n<m?m:n;
    if (large<=keep) return 0;
    if (small<=0 || large>inputLimit || n>a->alloc || m>b->alloc ||
        !a->dp || !b->dp || a->dp[n-1]==0 || b->dp[m-1]==0) return -1;
    if (large==keep+1) {
        mp_int x=*a,y=*b;
        if (mp_count_bits(&x)<=MAX_BITS && mp_count_bits(&y)<=MAX_BITS) return 0;
    }
    // Keep six leading limbs in the shorter operand when possible.
    // One bit of carry allowance is sufficient for the endpoint +1.
    int cut=large-keep;
    if (small>cut+6) cut=small-6;
    return cut<small ? cut : -1;
}
inline bool loadBound(mp_int &out,const mp_int *big,int small,bool &negative,
                      int cut,bool increment) {
    if (!cut) return makeMagnitude(out,big,small,negative);
    if (!big || cut<0 || big->used<=cut || big->used>big->alloc || !big->dp) return false;
    mp_int h=*big;
    h.dp+=cut; h.used-=cut; h.alloc=h.used;
    if (!makeMagnitude(out,&h,0,negative)) return false;
    return !increment || (out.used<out.alloc && mp_add_d(&out,1,&out)==MP_OKAY);
}

template<class Stop>
__attribute__((noinline)) bool formatBound(
    const mp_int *num, int small_num, const mp_int *den, int small_den,
    int digits, bool sci, Stop stop, char (&out)[32],int cut,bool upper,calc_ratio_direct::Cell &cell)
{
    if (stop()) return false;
    Scratch A,B,T;
    mp_int &a=A.v, &b=B.v, &tmp=T.v;
    bool negative=false;
    if (!loadBound(a,num,small_num,negative,cut,upper) ||
        !loadBound(b,den,small_den,negative,cut,!upper))
        return false;
    if (digits<1) digits=1;
    if (digits>MAX_DIGITS) digits=MAX_DIGITS;

    // If d is the difference of bit lengths, 2^(d-1)<a/b<2^(d+1).
    // 1233/4096 approximates log10(2) to < 0.000005, so even at the
    // 1280-bit cap only one exact decimal exponent adjustment is needed.
    const int t=(mp_count_bits(&a)-mp_count_bits(&b))*1233;
    int e=t/4096 - (t<0 && t%4096);
    if (e < -MAX_EXP-1 || e>MAX_EXP+1) return false;
    mp_int &scaled=e<0 ? a : b;
    int p=e<0 ? -e : e;
    for (;p>=8;p-=8) {
        if (stop() || !times(scaled,100000000U,scaled)) return false;
    }
    for (;p>0;--p) {
        if (stop() || !times(scaled,10,scaled)) return false;
    }
    if (mp_cmp_mag(&a,&b)==MP_LT) {
        --e;
        if (!times(a,10,a) || mp_cmp_mag(&a,&b)==MP_LT) return false;
    } else {
        if (!times(b,10,tmp)) return false;
        if (mp_cmp_mag(&a,&tmp)!=MP_LT) {
            ++e;
            b=tmp;
        }
    }
    if (e < -MAX_EXP || e>MAX_EXP) return false;

    // a/b is in [1,10). Extract requested decimal digits with exact
    // division by repeated subtraction, at most nine per digit.
    char value[MAX_DIGITS];
    for (int i=0;i<digits;++i) {
        if (stop()) return false;
        int d=0;
        while (mp_cmp_mag(&a,&b)!=MP_LT) {
            if (d==9 || !subtract(a,b)) return false;
            ++d;
        }
        value[i]=char('0'+d);
        if (i+1<digits && !times(a,10,a)) return false;
    }
    if (!times(a,2,a)) return false;
    const int cmp=mp_cmp_mag(&a,&b);
    if (cmp==MP_GT || (cmp==MP_EQ && ((value[digits-1]-'0')&1))) {
        int j=digits-1;
        while (j>=0 && value[j]=='9') value[j--]='0';
        if (j>=0) ++value[j];
        else { value[0]='1'; if (++e>MAX_EXP) return false; }
    }
    if (stop()) return false;

    if (cut) {
        cell.m=0;cell.scale=e-digits+1;
        for (int i=0;i<digits;++i) cell.m=cell.m*10+unsigned(value[i]-'0');
    }
    int n=digits;
    while (n>1 && value[n-1]=='0') --n;
    sci=sci || e < -4 || e>=digits;
    const int point=sci ? 1 : e+1;
    char *q=out;
    if (negative) *q++='-';
    if (point<=0) {
        *q++='0'; *q++='.';
        for (int k=point;k<0;++k) *q++='0';
    }
    for (int k=0;k<n;++k) {
        if (k && k==point) *q++='.';
        *q++=value[k];
    }
    for (int k=n;k<point;++k) *q++='0';
    if (sci) {
        *q++='e';
        if (e<0) { *q++='-'; e=-e; }
        if (e>=100) *q++=char('0'+e/100);
        if (e>=10) *q++=char('0'+(e/10)%10);
        *q++=char('0'+e%10);
    }
    *q=0;
    return true;
}

template<class Stop>
__attribute__((noinline)) bool format(const mp_int *num, int small_num, const mp_int *den, int small_den,
                   int digits, bool sci, Stop stop, char (&out)[32]) {
    calc_ratio_direct::Cell lo{},hi{};
    const int cut=commonCut(num,den);
    if (cut<0 || !formatBound(num,small_num,den,small_den,digits,sci,stop,out,cut,false,lo))
        return false;
    if (!cut) return true;
    char high[32];
    if (formatBound(num,small_num,den,small_den,digits,sci,stop,high,cut,true,hi)) {
        for (unsigned i=0;i<sizeof(high);++i) {
            if (high[i]!=out[i]) break;
            if (!high[i]) return !stop();
        }
        bool up=false;
        if (calc_ratio_direct::pick(num,den,lo,hi,stop,up)) {
            if (up) for (unsigned i=0;i<sizeof(high);++i) {
                out[i]=high[i];
                if (!high[i]) break;
            }
            return !stop();
        }
    }
    out[0]=0;
    return false;
}
} // namespace calc_ratio_preview
