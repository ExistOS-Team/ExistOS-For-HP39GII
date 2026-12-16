#pragma once
// Exact positive, coprime arithmetic progressions of reciprocals and their squares.
// No division by a multi-limb integer. A residue at each prime power
// gives a reduced denominator; the missing whole number is certified
// by bounded 16-bit fixed-point sums. The caller owns both digit buffers.
namespace hp39series {
static const unsigned lastLimit=10000, mask=(1u<<28)-1u;
static inline unsigned space(unsigned count,unsigned last,bool square=false){
  // The denominator divides both the product and LCM(1,...,last).
  // L(n) divides binomial(n,floor(n/2))*L(ceil(n/2)); its bit length
  // is <= 2n+ceil(log2(n))+1. A sum of <=10000 unit residues adds
  // at most 14 bits. Squaring doubles the denominator bit bound. The checked append also guards the capacity.
  const unsigned x=14*count,y=2*last;
  return (((x<y?x:y)+(y>x?0:15))*(square?2:1)+20+27)/28;
}
static inline unsigned inverse(unsigned a,unsigned n){
  if (a>=n) a%=n;
  if (a==1 || a==n-1) return a;
  unsigned b=n;int x=0,y=1;
  // n<=10000, so even the loose bound n^2+n fits int32.
  while (a){
    const unsigned q=b/a,t=b-q*a;
    const int z=x-int(q)*y;
    b=a;a=t;x=y;y=z;
  }
  return x<0 ? unsigned(x+int(n)) : unsigned(x);
}
// Sum inverses of 1..m excluding multiples of p, mod t=p^e.
// Every full period cancels in opposite pairs except t=2.
static inline unsigned prefix(unsigned m,unsigned t,unsigned p){
  if (t==2) return ((m+1)/2)&1;
  if (m>=t) m%=t;
  if (2*m>=t) m=t-1-m;
  unsigned r=0;
  for (unsigned j=1;j<=m;++j){
    if (j>=p && !(j%p)) continue;
    r+=inverse(j,t);
    if (r>=t) r-=t;
  }
  return r;
}
// If a*m=1+q*t, then m^-2 == a^2*(1-2qt) mod t^2.
// All factors are <10001, intermediate sums <2^28. No 64-bit
// division in the inner loop and no inverse of a 10^8 modulus.
static inline unsigned inverseSquare(unsigned m,unsigned t){
  const unsigned a=inverse(m,t),x=a*a;
  const unsigned q=((a*m-1)/t)%t,low=x%t;
  return low+t*((x/t+2*(t-q)*low)%t);
}
template<class Digit> class Pair {
  Digit *num,*den;
  const unsigned cap;
  unsigned used;
public:
  Pair(Digit *n,Digit *d,unsigned c):num(n),den(d),cap(c),used(1){
    static_assert(sizeof(Digit)==4,"28-bit limb format only");
    num[0]=0;den[0]=1;
  }
  // N/D += a/b. All products use unsigned 64-bit; a,b and each
  // limb <2^28, so the larger running sum is <2^57.
  bool append(unsigned a,unsigned b){
    unsigned long long q=0,r=0;
    for (unsigned i=0;i<used;++i){
      const unsigned x=num[i],y=den[i];
      q+=1ull*b*x+1ull*a*y;r+=1ull*b*y;
      num[i]=Digit(q)&mask;den[i]=Digit(r)&mask;
      q>>=28;r>>=28;
    }
    while (q || r){
      if (used==cap) return false;
      num[used]=Digit(q)&mask;den[used]=Digit(r)&mask;
      ++used;q>>=28;r>>=28;
    }
    return true;
  }
  unsigned finish(int shift){
    if (shift>=0) return !shift || append(unsigned(shift),1) ? used : 0;
    unsigned long long borrow=0;
    const unsigned factor=unsigned(-shift);
    for (unsigned i=0;i<used;++i){
      borrow+=1ull*den[i]*factor;
      const unsigned low=unsigned(borrow)&mask,hi=num[i];
      num[i]=(hi-low)&mask;
      borrow=(borrow>>28)+(hi<low);
    }
    return borrow?0:used;
  }
};
template<class Digit,class Stop>
__attribute__((noinline)) unsigned sum(unsigned first,unsigned step,unsigned count,
                      Digit *num,Digit *den,unsigned cap,Stop stop,bool square=false){
  if (!first || first>lastLimit || !step || step>12 || !count ||
      count>1+(lastLimit-first)/step || !num || !den || !cap || num==den) return 0;
  unsigned f=first,h=step;
  while (h){const unsigned r=f%h;f=h;h=r;}
  if (f!=1 || stop()) return 0;
  const unsigned last=first+step*(count-1);
  unsigned composite[(lastLimit/2+32)/32]={};
  Pair<Digit> out(num,den,cap);
  int fixed=0,carry=0;
  for (unsigned j=first,i=0;i<count;j+=step,++i){
    if (!(i&63) && stop()) return 0;
    fixed+=int(65536u/(square?j*j:j));
  }
  unsigned a=0,b=1;
  for (unsigned p=2;p<=last;p+=p==2?1:2){
    if (p>2){
      if ((composite[p>>6]>>((p>>1)&31))&1) continue;
      for (unsigned i=p*p;i<=last;i+=2*p)
        composite[i>>6]|=1u<<((i>>1)&31);
    }
    if (stop()) return 0;
    if (step%p==0) continue;
    unsigned t=1,r=0;
    while (t*p<=last){
      t*=p;
      unsigned delta=0;
      const unsigned power=square?t*t:t;
      if (step==1 && !square){
        delta=prefix(last/t,t,p);
        if (first>1){
          delta+=t-prefix((first-1)/t,t,p);
          if (delta>=t) delta-=t;
        }
      } else {
        unsigned m=(first+t-1)/t;
        while (m*t<=last && (m*t-first)%step) ++m;
        unsigned i=0;
        for (;m*t<=last;m+=step,++i){
          if (!(i&63) && stop()) return 0;
          if (m>=p && !(m%p)) continue;
          delta+=square ? inverseSquare(m,t) : inverse(m,t);
          if (delta>=power) delta-=power;
        }
      }
      // Each denominator t*m with p not dividing m contributes
      // (m^-1 mod t)/t to its p-primary fractional part.
      // For squares this becomes (m^-2 mod t^2)/t^2.
      r=(square?p*p:p)*r+delta;
      if (r>=power) r-=power;
    }
    if (!r) continue;
    if (square) t*=t;
    while (!(r%p)){r/=p;t/=p;}
    fixed-=int(square ? (65536ull*r)/t : (65536u*r)/t);
    if (b>mask/t){
      if (!out.append(a,b)) return 0;
      b=1;a=0;
    }
    a=a*t+b*r;b*=t;
    if (a>=b){a-=b;++carry;}
  }
  if (stop() || (b>1 && !out.append(a,b))) return 0;
  // The difference is an integer by the prime-power congruences.
  // At most 10000+10000 truncations, each <1/65536; rounding is unique.
  const int shift=fixed>=0?(fixed+32768)/65536:-((-fixed+32768)/65536);
  return out.finish(shift+carry);
}
} // namespace hp39series
#if defined(HP39) && defined(USE_GMP_REPLACEMENTS) && defined(MP_28BIT)
#ifndef NO_NAMESPACE_GIAC
namespace giac {
#endif
gen hp39SeriesLimit(GIAC_CONTEXT);
bool hp39DecHarmonic(const gen &,gen &,GIAC_CONTEXT);
gen hp39ScaledHarmonic(unsigned,unsigned,unsigned,GIAC_CONTEXT,bool square=false,bool negative=false);
#ifndef NO_NAMESPACE_GIAC
}
#endif
#endif
