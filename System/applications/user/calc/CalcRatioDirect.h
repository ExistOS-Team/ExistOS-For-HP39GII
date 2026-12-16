// GPL-3.0-or-later
#pragma once
#include <stdint.h>
#include <tommath.h>

// HP39 only. Exact, borrowed integer products for an isolated final scalar
// conversion, not general Giac arithmetic. No heap and no operand writes.
namespace calc_ratio_direct {
struct Cell {
    uint64_t m;
    int scale;
};
#if defined(MP_28BIT)
static_assert(MP_DIGIT_BIT==28 && sizeof(mp_digit)==4,"HP39 28-bit radix");
constexpr unsigned mask=0xfffffffU;
struct Words {
    const mp_digit *p;
    int n;
    int z; // implicit trailing zero words
};
inline bool suitable(const mp_int *v){
    return v && v->used>0 && v->used<=147 && v->used<=v->alloc && v->dp &&
        v->dp[v->used-1] && (v->used!=147 || v->dp[146]<256) &&
        (v->sign==MP_ZPOS || v->sign==MP_NEG);
}
inline Words view(const mp_int *v){return {v->dp,v->used,0};}

// All factors have at most 49 significant binary bits before scaling.
// 2*10^320 and (2*10^13+1)*10^307 both fit in 39 base-2^28 limbs.
template<unsigned N> struct Factor {
    mp_digit p[N];
    Words set(uint64_t u,int shift=0,int powers=0){
        const unsigned s=unsigned(shift)%28;
        p[0]=(unsigned(u)<<s)&mask;
        u>>=28-s;
        p[1]=unsigned(u)&mask;
        p[2]=unsigned(u>>28);
        unsigned n=p[2]?3u:(p[1]?2u:1u);
        while (powers>0) {
            unsigned mult=100000000U;
            if (powers<8){mult=1;for (int i=0;i<powers;++i) mult*=10;}
            powers-=8;
            unsigned carry=0;
            for (unsigned i=0;i<n;++i){
                const uint64_t a=uint64_t(p[i])*mult+carry;
                p[i]=unsigned(a)&mask; carry=unsigned(a>>28);
            }
            if (carry){
                if (n>=N) return {nullptr,0,0};
                p[n++]=carry;
            }
        }
        return {p,int(n),shift/28};
    }
};
// Let B=2^28 and m be the largest number of products on either
// diagonal (at most 40). A raw diagonal is <=m*(B-1)^2. Once a
// leading difference exceeds m*(B-1), the entire unread tail cannot
// change its sign, by the geometric series bound. Otherwise the next
// signed multiply-add is <2*m*B^2<=80*2^56<2^63 in magnitude.
// Near a tie this still walks every digit. No scratch product or
// low-word alignment approximation. Incoming Words describe absolute
// values; the caller applies the rational sign after rounding.
inline int64_t diag(const Words &a,const Words &b,int i){
    i-=a.z+b.z;
    const int lo=i>=a.n ? i-a.n+1 : 0;
    const int hi=i<b.n ? i : b.n-1;
    int64_t t=0;
    for (int j=lo;j<=hi;++j) t+=int64_t(b.p[j])*a.p[i-j];
    return t;
}
constexpr int invalid=2;
template<class Stop> __attribute__((noinline))
int compare(Words a,Words b,Words c,Words d,Stop stop){
    if (!a.n || !b.n || !c.n || !d.n || b.n>40 || d.n>40) return invalid;
    const int na=a.z+b.z+a.n+b.n,nc=c.z+d.z+c.n+d.n;
    const int64_t bound=int64_t(b.n>d.n?b.n:d.n)*mask;
    int64_t delta=0;
    const int high=(na>nc?na:nc)-2;
    for (int i=high;i>=0;--i){
        if (!((high-i)&7) && stop()) return invalid;
        delta=delta*(int64_t(1)<<28)+(diag(a,b,i)-diag(c,d,i));
        if (delta>bound) return 1;
        if (delta < -bound) return -1;
    }
    return (delta>0)-(delta<0);
}
inline bool higher(int order,uint64_t odd){
    return order>0 || (order==0 && (odd&2u));
}
// Decimal rounding boundary (2*m+1)*10^e/2. Use only when the interval
// endpoints disagree, and only for two adjacent rounded cells.
template<class Stop> __attribute__((noinline))
bool pick(const mp_int *n,const mp_int *d,Cell low,Cell high,Stop stop,bool &up){
    if (!suitable(n)||!suitable(d)||!low.m||!high.m||low.m>=10000000000000ULL ||
        low.scale< -320||low.scale>307) return false;
    if (high.scale==low.scale ? high.m!=low.m+1 :
        high.scale!=low.scale+1||high.m*10!=low.m+1) return false;
    Factor<40> a,b;
    const uint64_t k=2*low.m+1;
    const int r=compare(view(n),a.set(2,0,-low.scale),view(d),b.set(k,0,low.scale),stop);
    if (r==invalid || stop()) return false;
    up=higher(r,k); return true;
}
inline uint64_t word(double x){
    uint64_t u;__builtin_memcpy(&u,&x,sizeof u);return u;
}
inline double number(uint64_t u){
    double x;__builtin_memcpy(&x,&u,sizeof x);return x;
}
inline double head(Words a){
    int i=a.n-1;
    double v=a.p[i];
    if (i) v=v*268435456.+a.p[--i];
    if (i) v=v*268435456.+a.p[--i];
    return v;
}
inline uint64_t sig(uint64_t u){return (1ULL<<47)|((u>>5)&((1ULL<<47)-1));}
inline int exponent(uint64_t u){return int(u>>52)-1023-47;}
template<class Stop>
inline int side(Words n,Words d,uint64_t u,bool midpoint,Stop stop) {
    Factor<3> a,b;
    const int e=exponent(u)-int(midpoint);
    const uint64_t m=midpoint ? 2*sig(u)+1 : sig(u);
    return compare(n,a.set(1,e<0?-e:0),d,b.set(m,e>0?e:0),stop);
}
template<class Stop>
inline int binarySide(uint64_t u,Words a,Words b,Stop stop){
    Factor<3> p,q;
    const int e=exponent(u);
    return compare(p.set(sig(u),e>0?e:0),a,q.set(1,e<0?-e:0),b,stop);
}
// The two adjacent normal HP39 doubles differ by <= 2^-47 relatively.
// For an exponent e, every decimal midpoint of widths 1..13 is an
// integer in units 10^(e-12)/2. At most one such boundary can intervene.
// The nearest tag is within 0.072 of the exact scaled value. Locating
// the candidate boundary takes <=37 normal binary64 roundings, absolute
// error <0.09 in these units. Near a decade edge no preceding 13-digit
// midpoint can intervene within that distance. The actual side is always
// established by integer products; a decimal string is never parsed.
template<class Stop> __attribute__((noinline))
bool adjust(Words n,Words d,uint64_t &u,uint64_t other,Stop stop){
    double t=number(u);int e=0;
    while (t>=1e16){t/=1e16;e+=16;}
    while (t<1e-15){t*=1e16;e-=16;}
    while (t>=10.){t/=10.;++e;}
    while (t<1.){t*=10.;--e;}
    t*=2e12;
    uint64_t k=uint64_t(t+0.5);
    const double rem=t-double(k);
    if (rem>0.25 || rem< -0.25) return true;
    if (!(unsigned(k)&8191u)) return true;
    const int shift=__builtin_ctz(unsigned(k));
    if (shift) {
        unsigned p=1;
        for (int j=0;j<shift;++j) p*=5;
        const uint64_t q=(k>>shift)/p;
        if (q*p!=(k>>shift)) return true;
        k=q;
    }
    const int exp=e-12+shift;
    if (exp< -320 || exp>307) return false;
    Factor<40> a,b;
    const Words left=a.set(2,0,-exp),right=b.set(k,0,exp);
    const int candidate=binarySide(u,left,right,stop);
    if (candidate==invalid) return false;
    // Candidate already on the outer side: the exact value lies between
    // the two tags, so no full-width product is necessary in that case.
    if (other!=u && higher(candidate,k)==(u<other)) return true;
    const int exact=compare(n,left,d,right,stop);
    if (exact==invalid) return false;
    if (higher(exact,k)!=higher(candidate,k)){
        if (other==u) other=higher(exact,k)?u+32:u-32;
        const int alt=binarySide(other,left,right,stop);
        if (alt==invalid || higher(exact,k)!=higher(alt,k)) return false;
        u=other;
    }
    return true;
}
template<class Stop> __attribute__((noinline))
bool convert(const mp_int *num,const mp_int *den,Stop stop,double &v){
    if (!suitable(num)||!suitable(den)||stop()) return false;
    const Words n=view(num),d=view(den);
    const int shift=28*((n.n>3?n.n-3:0)-(d.n>3?d.n-3:0));
    const double estimate=__builtin_ldexp(head(n)/head(d),shift);
    // Pad the decimal preview band on both sides; 10^308 minus a tail
    // can seed exactly 10^308. Leave the subnormal/overflow regime to
    // Giac support. The seed is an estimate, never an accepted answer.
    if (!(estimate>=5e-308 && estimate<1.25e308)) return false;
    // Head uses three high limbs: dropped suffix <2^-56 relatively,
    // two exact radix scalings and at most two rounded additions.
    // With u=2^-53 the relative error per input is <2.13u. After a
    // rounded division and exact normal ldexp, the exact value differs
    // from estimate by <6 of its binary64 ULPs. The nearest packed
    // value must be one of these two endpoints even at a binade edge
    // (preceding midpoint then 8 estimate ULPs below the lower one).
    // Only a middle tail needs an exact binary midpoint comparison.
    const uint64_t raw=word(estimate),l=raw&~uint64_t(31),h=l+32;
    const unsigned tail=unsigned(raw)&31u;
    uint64_t u;
    if (tail<=10) u=l;
    else if (tail>=22) u=h;
    else {
        const int c=side(n,d,l,true,stop);
        if (c==invalid) return false;
        u=(c>0 || (!c && (sig(l)&1))) ? h:l;
    }
    // A tail near either endpoint may be just *outside* the pair.
    // Pass u itself then: the exact decimal comparison will determine
    // which adjacent tag is required, if any. Else direction is known.
    const uint64_t other=tail<6 || tail>26 ? u : u==h ? l:h;
    if (!adjust(n,d,u,other,stop)) return false;
    if (stop()) return false;
    v=num->sign==den->sign?number(u):-number(u);return true;
}
// Native and mixed ratios. Keep the integer pair unmodified; in
// particular negating INT_MIN as a signed integer is not permitted.
struct Native {
    mp_digit p[2];
    mp_int tmp;
    const mp_int *bind(int x){
        const unsigned m=x<0 ? 0u-unsigned(x):unsigned(x);
        p[0]=m&mask; p[1]=m>>28;
        tmp.used=p[1]?2:1; tmp.alloc=2;
        tmp.sign=x<0 ? MP_NEG:MP_ZPOS; tmp.dp=p;
        return &tmp;
    }
};
// At native widths every signed comparison below is of a difference
// with absolute value < 2^63. Unsigned arithmetic therefore gives its
// exact sign and exact equality even when individual products wrap.
inline int orderLow(uint64_t d){
    return d>>63 ? -1 : int(d!=0);
}
inline uint64_t five(unsigned t){
    constexpr uint32_t small[14]={
        1,5,25,125,625,3125,15625,78125,390625,1953125,
        9765625,48828125,244140625,1220703125
    };
    return t<14?small[t]:uint64_t(small[t-13])*1220703125;
}
// Both operands have at most 31 significant bits (or magnitude 2^31).
// The binary64 division is correctly rounded. Only the middle tail of
// the five tag bits can straddle the halfway point; resolve that case
// with |2*n*2^-e-(2*sig+1)*d| <= d/32. Here e in [-78,-16].
inline double shortRatio(unsigned n,unsigned d){
    const double q=double(n)/double(d);
    if (!(d&(d-1))) return q;
    const uint64_t raw=word(q);
    const unsigned tail=unsigned(raw)&31u;
    uint64_t u=raw&~uint64_t(31);
    if (tail==16){
        const unsigned s=unsigned(1-exponent(u));
        const int b=orderLow((s<64?uint64_t(n)<<s:0)-(2*sig(u)+1)*d);
        if (b>0 || (!b && (sig(u)&1))) u+=32;
    } else if (tail>16) u+=32;

    // Locate a possible rounding boundary K in units 10^-t/2. For
    // r=-31..31 floor(r*1233/4096) exactly equals floor(r*log10(2)).
    // 5^22 fits within 52 bits. Scaling by powers of two is exact;
    // binary64 locating error < .01 in these units. The nearest tag
    // deviates by < .072, so a .125 guard suffices. Crossing a
    // decade may change t but cannot reach any decimal midpoint.
    const int r=exponent(u)+47;
    unsigned t=22-unsigned((1233*r+40960)>>12);
    uint64_t p=five(t);
    double x=number(u+(uint64_t(t+1)<<52))*double(p);
    if (x>=2e13){x*=0.1;--t;p=five(t);}
    const uint64_t k=uint64_t(x+0.5);
    const double rem=x-double(k);
    if (rem>0.125 || rem< -0.125 || !(unsigned(k)&8191u)) return number(u);
    // t in [3,22], s in [12,56]. In the guard, the absolute
    // differences are below d and 2^s respectively. Hence low words
    // compare the integers exactly. Only a true decimal midpoint (k
    // divided by 10^j is odd for some j<=12) can change the result.
    const unsigned s=unsigned(-exponent(u))-t-1;
    const int exact=orderLow(((uint64_t(n)*p)<<(t+1))-k*d);
    const int tag=orderLow(sig(u)*p-(k<<s));
    if (exact!=tag){
        const unsigned j=__builtin_ctz(unsigned(k));
        const uint64_t odd=k>>j;
        // 5^j == 1 (mod 4), preserving the parity of the lower digit.
        if (higher(exact,odd)!=higher(tag,odd) && (!j || !(odd%five(j))))
            u=higher(exact,odd)?u+32:u-32;
    }
    return number(u);
}
template<class Stop> __attribute__((noinline))
bool select(const mp_int *nz,int nv,const mp_int *dz,int dv,Stop stop,double &v){
    if (nz && dz) return convert(nz,dz,stop,v);
    if ((!nz && !nv) || (!dz && !dv) || stop()) return false;
    if (!nz && !dz){
        const unsigned n=nv<0?0u-unsigned(nv):unsigned(nv);
        const unsigned d=dv<0?0u-unsigned(dv):unsigned(dv);
        const double q=shortRatio(n,d);
        if (stop()) return false;
        v=(nv<0)!=(dv<0)?-q:q;
        return true;
    }
    Native x,y;
    return convert(nz?nz:x.bind(nv),dz?dz:y.bind(dv),stop,v);
}
#else
template<class Stop>
inline bool select(const mp_int*,int,const mp_int*,int,Stop,double&){return false;}
template<class Stop>
inline bool convert(const mp_int*,const mp_int*,Stop,double&){return false;}
template<class Stop>
inline bool pick(const mp_int*,const mp_int*,Cell,Cell,Stop,bool&){return false;}
#endif
}
