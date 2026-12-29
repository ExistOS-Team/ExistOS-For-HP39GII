#pragma once

#include <cstdint>
#include <cstring>

// Bounded %g-style formatter for statistics and plot readouts. No locale, heap,
// newlib dtoa cache or floating-point arithmetic. IEEE binary64, C locale,
// ties to even. At most 24 printable characters including sign and exponent.
namespace calc_decimal {

#if defined(__arm__) && defined(__GNUC__)
#define CALC_DEC_ARM __attribute__((target("arm"),optimize("O2")))
#else
#define CALC_DEC_ARM
#endif

#if defined(HP39_SHARED_NUMERIC_KERNELS)
// The bounded typed front end cannot be called with an undersized array.
// The firmware's single out-of-line formatter has a plain C pointer ABI, so
// private C++ reference/optimization types need not be merged by LTO.
extern "C" void hp39_decimal_format(char *,double,int);
static inline void format(char (&buf)[32],double value,int digits) {hp39_decimal_format(buf,value,digits);}
#endif
#if !defined(HP39_SHARED_NUMERIC_KERNELS) || defined(HP39_DECIMAL_OWNER)
// A finite nonzero value is m * 2^e. For e < 0 form (m * 5^-e) * 10^e.
// Even the largest numerator is < 2^53 * 5^1074 < 10^767 (192 limbs).
// Using radix 10^4 keeps a multiply by 5^8 or 2^18 inside 32 bits; ARM
// mode turns division by the constant radix into a multiply-high + shift.
struct Integer {
    uint16_t limb[192];
    unsigned n, keep;

    CALC_DEC_ARM __attribute__((noinline)) void step(unsigned factor, unsigned carry) {
        for (unsigned i=n>keep ? n-keep : 0; i<n; ++i) {
            const unsigned v=limb[i]*factor+carry;
            limb[i]=v%10000;
            carry=v/10000;
        }
        while (carry) {
            limb[n++]=carry%10000;
            carry/=10000;
        }
    }
};

#if defined(HP39_DECIMAL_OWNER)
extern "C" CALC_DEC_ARM void hp39_decimal_format(char *buf,double value,int digits) {
#else
CALC_DEC_ARM inline void format(char (&buf)[32],double value,int digits) {
#endif
    static_assert(sizeof(value)==8,"IEEE binary64");
    uint64_t bits;
    std::memcpy(&bits,&value,8);
    char *p=buf;
    if (bits>>63) *p++='-';
    int exp=int((bits>>52)&2047);
    uint64_t m=bits&UINT64_C(0xfffffffffffff);
    if (exp==2047) { std::strcpy(p,m ? "nan" : "inf"); return; }
    if (exp) m|=UINT64_C(1)<<52;
    else if (!m) { *p++='0'; *p=0; return; }
    else exp=1;
    const int shift=__builtin_ctzll(m);
    exp+=shift-1075;
    m>>=shift;
    if (digits<1) digits=1;
    if (digits>17) digits=17;
    // An integral value with no significant-digit cutoff never needs
    // rounding or an exponent. Negative zero was handled above.
    if (exp >= 0 && exp < 32 && m <= (UINT32_MAX >> exp)) {
        unsigned v = unsigned(m) << exp;
        char *q = p;
        do {
            *q++ = char('0' + v % 10);
            v /= 10;
        } while (v);
        if (q - p <= digits) {
            *q = 0;
            while (p < --q) {
                char t = *p;
                *p++ = *q;
                *q = t;
            }
            return;
        }
    }
    Integer a;
    a.keep=8;

    // Eight high limbs are at least 29 significant digits. Each step
    // discards < 1e-28 of the nonnegative input, always downwards. With at
    // most 135 power steps this is < 2e-9 of the 17th digit. Only a prefix
    // .4999999... at the cutoff might therefore cross a rounding boundary;
    // in that case retry with all limbs. Lower limbs left behind provide
    // sticky bits: a discarded nonzero limb is never overwritten.
    char top[28], *s;
    int n;
    unsigned k;
    for (;;) {
        a.n=0;
        if (m>>32) {
            a.step(1,unsigned(m>>32));
            a.step(65536,unsigned(m>>16)&65535);
            a.step(65536,unsigned(m)&65535);
        } else a.step(1,unsigned(m));
        int power=exp;
        if (power<0) {
            for (; power<=-8; power+=8) a.step(390625,0);
            static const uint32_t fives[]={1,5,25,125,625,3125,15625,78125};
            if (power) a.step(fives[-power],0);
        } else {
            for (; power>=18; power-=18) a.step(1u<<18,0);
            if (power) a.step(1u<<power,0);
        }
        n=0;
        k=a.n;
        while (k && n<28) {
            unsigned v=a.limb[--k];
            top[n++]=char('0'+v/1000);
            top[n++]=char('0'+v/100%10);
            top[n++]=char('0'+v/10%10);
            top[n++]=char('0'+v%10);
        }
        s=top;
        while (*s=='0') { ++s; --n; }
        if (a.n<=a.keep || std::memcmp(s+digits,"4999999",7)!=0) break;
        a.keep=192;
    }
    exp=(exp<0 ? exp : 0)+n+int(4*k)-1;
    if (n>digits) {
        bool up=s[digits]>'5';
        if (s[digits]=='5') {
            up=(s[digits-1]&1)!=0;
            for (int j=digits+1; !up && j<n; ++j) up=s[j]!='0';
            while (!up && k) up=a.limb[--k]!=0;
        }
        n=digits;
        if (up) {
            int j=n-1;
            while (j>=0 && s[j]=='9') s[j--]='0';
            if (j<0) { s[0]='1'; ++exp; }
            else ++s[j];
        }
    }
    while (n>1 && s[n-1]=='0') --n;
    bool scientific=exp < -4 || exp>=digits;
    int point=scientific ? 1 : exp+1;
    if (point<=0) {
        *p++='0'; *p++='.';
        for (int i=point; i<0; ++i) *p++='0';
    }
    for (int i=0; i<n; ++i) {
        if (i && i==point) *p++='.';
        *p++=s[i];
    }
    for (int i=n; i<point; ++i) *p++='0';
    if (scientific) {
        *p++='e';
        *p++=exp<0 ? '-' : '+';
        if (exp<0) exp=-exp;
        if (exp>=100) *p++=char('0'+exp/100);
        *p++=char('0'+exp/10%10);
        *p++=char('0'+exp%10);
    }
    *p=0;
}
#endif
#undef CALC_DEC_ARM
} // namespace calc_decimal
