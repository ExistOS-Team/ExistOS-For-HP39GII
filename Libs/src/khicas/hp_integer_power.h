// GPL-3.0-or-later
#pragma once
#include <stdint.h>

// Positive, normalized base-2^28 magnitudes. The caller owns the output
// and optional work area. No heap access, division of large integers or
// recursion inside this kernel. Size and stop refusals return no value.
namespace hp39_power {
enum State { Done, Limit, Stopped };
constexpr unsigned RadixBits=28;
constexpr unsigned MaxBits=32768;
constexpr unsigned Mask=(1u<<RadixBits)-1u;
constexpr unsigned MaxDigits=(MaxBits+RadixBits-1)/RadixBits;

template<class Digit> inline unsigned width(const Digit *x,unsigned n) {
    return (n-1)*RadixBits+32u-__builtin_clz(unsigned(x[n-1]));
}

// Preserve the firmware's historical small positive integer range:
// mp_radix_size(...,2) includes a terminator, then gen uses length <32.
inline bool word(unsigned x,unsigned e,unsigned &value) {
    uint64_t y=1;
    for (;;) {
        if (e&1u) {
            y*=x;
            if (y>0x3fffffffu) return false;
        }
        e>>=1;
        if (!e) break;
        const uint64_t square=uint64_t(x)*x;
        if (square>0x3fffffffu) return false;
        x=unsigned(square);
    }
    value=unsigned(y);
    return true;
}

struct Plan {
    unsigned space;   // digits per buffer, including the column guard
    unsigned single;  // exact bit count for a power of two, otherwise zero
};

template<class Digit>
inline bool plan(const Digit *x,unsigned n,unsigned e,Plan &p) {
    if (!n || n>MaxDigits || !x[n-1] || !e) return false;
    const unsigned w=width(x,n);
    if (w>MaxBits) return false;
    const uint64_t lower=uint64_t(w-1)*e+1;
    if (lower>MaxBits) return false;
    bool single=!(x[n-1]&(x[n-1]-1));
    for (unsigned i=0;single && i+1<n;++i) single=!x[i];
    p.single=single?unsigned(lower):0;
    const uint64_t bound=single?lower:uint64_t(w)*e;
    const unsigned bits=bound>MaxBits?MaxBits:unsigned(bound);
    // ceil(log_B(product+1)) is at least n+m-1 for normalized
    // factors with n and m digits. One carry digit is always sufficient.
    p.space=(bits+RadixBits-1)/RadixBits+1;
    return true;
}

// A column contains at most 1171 products and its incoming carry is
// below 1172*2^28. Accumulate at most 112 pairs at a time; even with
// doubling and the central square this fits below 226*2^56 < 2^64.
// Splitting after a block moves only whole base-2^28 units to carry.
template<class Digit,class Stop>
#if defined(__arm__) && defined(__GNUC__) && !defined(__clang__)
__attribute__((target("arm"),noinline))
#endif
static State product(Digit *out,unsigned &used,unsigned capacity,
                     const Digit *x,unsigned n,const Digit *y,unsigned m,Stop stop) {
    if (n+m>capacity) return Limit;
    const bool square=x==y;
    uint64_t carry=0;
    for (unsigned k=0;k<n+m-1;++k) {
        if (!(k&15u) && stop()) return Stopped;
        unsigned lo=k>=m?k+1-m:0;
        unsigned end=k<n?k+1:n;
        uint64_t sum=carry;
        if (square) {
            end=(k+1)>>1;
            if (!(k&1u)) sum+=uint64_t(x[k>>1])*x[k>>1];
        }
        carry=0;
        while (lo<end) {
            const unsigned last=end-lo>112?lo+112:end;
            uint64_t block=0;
            do {
                block+=uint64_t(x[lo])*y[k-lo];
            } while (++lo<last);
            sum+=square?block+block:block;
            carry+=sum>>RadixBits;
            sum&=Mask;
        }
        out[k]=Digit(sum)&Mask;
        carry+=sum>>RadixBits;
    }
    unsigned z=n+m-1;
    if (carry) out[z++]=Digit(carry);
    if (width(out,z)>MaxBits) return Limit;
    used=z;
    return Done;
}

// e>=1; buffers do not alias each other or x. An exponent of 1 or 2
// and a single-bit base never need work. Indexing is independent of
// LibTomMath's mp_digit exponent limit (28 data bits on this machine).
template<class Digit,class Stop>
static State compute(const Digit *x,unsigned n,unsigned e,const Plan &p,
                     Digit *out,Digit *work,unsigned &used,Stop stop) {
    if (stop()) return Stopped;
    if (p.single) {
        const unsigned k=(p.single-1)/RadixBits;
        for (unsigned j=0;j<k;++j) out[j]=0;
        out[k]=Digit(1u<<((p.single-1)%RadixBits));
        used=k+1;
        return Done;
    }
    const Digit *cur=x;
    Digit *target=out;
    unsigned count=n;
    for (unsigned bit=(1u<<(31-__builtin_clz(e)))>>1;bit;bit>>=1) {
        const unsigned span=(e&bit)?2:1;
        for (unsigned k=0;k<span;++k) {
            const State state=product(target,count,p.space,cur,count,k?x:cur,k?n:count,stop);
            if (state!=Done) return state;
            cur=target;
            target=target==out?work:out;
        }
    }
    if (cur!=out) for (unsigned j=0;j<count;++j) out[j]=cur[j];
    used=count;
    return Done;
}
} // namespace hp39_power
