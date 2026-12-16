// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Unit-step H(n) and H2(n) for n=128..9999999, **direct DEC only**.
// 30-bit limbs yield a Q90 fraction. This is separate from Giac's
// 28-bit integers. No heap, machine division of large integers or table
// indexed by n. All multiplications fit in 64 bits.
namespace hp39prefix {
using Word=unsigned long long;
static const unsigned B=1u<<30,mask=B-1;
struct Q { unsigned h,m,l; };
inline bool le(Q a,Q b){
  return a.h!=b.h ? a.h<b.h : a.m!=b.m ? a.m<b.m : a.l<=b.l;
}
inline Q add(Q a,Q b){
  const unsigned l=a.l+b.l,m=a.m+b.m+(l>>30);
  return Q{a.h+b.h+(m>>30),m&mask,l&mask};
}
inline Q sub(Q a,Q b){
  const unsigned l=B+a.l-b.l,m=B+a.m-b.m-(l<B);
  return Q{a.h-b.h-(m<B),m&mask,l&mask};
}
inline Q mul(Q a,Q b){
  // For unit arguments the largest column is < 3*B^2+3*B.
  const Word c0=Word(a.l)*b.l;
  const Word c1=Word(a.m)*b.l+Word(a.l)*b.m+(c0>>30);
  const Word c2=Word(a.h)*b.l+Word(a.m)*b.m+Word(a.l)*b.h+(c1>>30);
  const Word c3=Word(a.h)*b.m+Word(a.m)*b.h+(c2>>30);
  const Word c4=Word(a.h)*b.h+(c3>>30);
  return Q{unsigned(c4>>30),unsigned(c4)&mask,unsigned(c3)&mask};
}
inline Q scale(Q a,unsigned k,unsigned &carry){
  const Word x=Word(a.l)*k,y=Word(a.m)*k+(x>>30),z=Word(a.h)*k+(y>>30);
  carry=unsigned(z>>30);
  return Q{unsigned(z)&mask,unsigned(y)&mask,unsigned(x)&mask};
}
// a<d; each long-division step has numerator <d*2^30.
inline Q fraction(unsigned a,unsigned d){
  const Word t=Word(a)<<30;const unsigned h=unsigned(t/d);
  const Word v=(t-Word(h)*d)<<30;const unsigned m=unsigned(v/d);
  return Q{h,m,unsigned(((v-Word(m)*d)<<30)/d)};
}
constexpr Q inv(unsigned d){
  return Q{B/d,unsigned((1ull<<60)/d)&mask,unsigned((((1ull<<60)%d)<<30)/d)};
}
inline Q correction(Q x,bool square){
  // m>=129, x=1/m. Differences of reciprocal tails follow from
  // 1/(1-exp(-t)) = 1/t + 1/2 + sum 2t/(t^2+4*pi^2*k^2).
  // The geometric residual has the sign of the next term and
  // integrating against exp(-m*t) (or t*exp(-m*t)) bounds its size
  // by 691*x^12/32760 (or 691*x^13/2730), both <1.24 Q90 ticks.
  const Q y=mul(x,x);
  Q p=square ? fraction(5,66):inv(132);
  p=sub(square?inv(30):inv(240),mul(y,p));
  p=sub(square?inv(42):inv(252),mul(y,p));
  p=sub(square?inv(30):inv(120),mul(y,p));
  p=sub(square?inv(6):inv(12),mul(y,p));
  return mul(square?y:x,add(inv(2),mul(x,p)));
}
inline Q logarithm(unsigned m,unsigned &whole){
  unsigned k=0;
  for (unsigned i=m;i>1;i>>=1) ++k;
  const Q base=scale(Q{744261117,1025308570,791121614},k,whole); // log(2)
  const unsigned pow=1u<<k;
  if (m==pow) return base;
  const Q t=fraction(m-pow,m+pow),s=mul(t,t);
  // t<1/3. log(m)=k log(2)+2 atanh(t). Omitted terms from t^55
  // total <0.291 Q90 ticks. inv() entries are compile-time constants.
  static constexpr Q odd[]={inv(3),inv(5),inv(7),inv(9),inv(11),inv(13),inv(15),
    inv(17),inv(19),inv(21),inv(23),inv(25),inv(27),inv(29),inv(31),inv(33),
    inv(35),inv(37),inv(39),inv(41),inv(43),inv(45),inv(47),inv(49),inv(51),inv(53)};
  Q p=odd[25];
  for (int i=24;i>=0;--i) p=add(odd[i],mul(s,p));
  p=add(t,mul(t,mul(s,p)));
  return add(base,add(p,p));
}
inline bool fixed(unsigned n,bool square,unsigned &whole,Q &r){
  if (n<128 || n>=10000000) return false;
  const unsigned m=n+1;
  const Q x=fraction(1,m);
  if (square){
    whole=1; // zeta(2)-1
    r=sub(sub(Q{692492681,319279907,60736649},x),correction(x,true));
  } else {
    const Q a=logarithm(m,whole);
    r=sub(add(a,Q{619780600,937102458,323418366}),correction(x,false)); // Euler gamma
    whole+=r.h>>30;r.h&=mask;
  }
  // In Q90 ticks: k log(2) loses <24; t/s lose <1 and <5/3.
  // The log Horner chain contracts by <=1/9 at each step (two ticks
  // per stage), so its total including final products and t error is
  // <12. The rational correction contracts by <1/16000; including
  // all products, argument error and remainder it loses <12. Constants
  // and 1/m cost <3. A radius of 64 covers both signs, both orders.
  return whole>=1 && whole<=16;
}
// Giac stores the type in the low five binary64 bits on this target.
// Select the nearest representable grid point unless its decimal
// display would cross a half cell. Check both neighbours at each
// supported width. No decimal rounding is ever fed back as Ans.
inline bool pack(unsigned whole,Q f,double &v){
  if (whole<1 || whole>16 || f.h>=B || f.m>=B || f.l>=B) return false;
  unsigned e=0;for (unsigned t=whole;t>1;t>>=1) ++e;
  const unsigned step=1u<<(13+e);
  Q low={0,f.m&(step-1),f.l},high=sub(Q{0,step,0},low);
  const Word base=(Word(whole)<<47)+(Word(f.h)<<17)+((f.m&~(step-1))>>13);
  const Q one={B,0,0},half={B/2,0,0};
  Q radius={0,0,64};
  bool up=le(high,low),needLow=false,needHigh=false;
  if (le(f,radius) || le(sub(one,f),radius)) return false;
  if (whole==14 && le(sub(one,f),high)) needLow=true;
  if (whole==15 && le(f,low)) needHigh=true;
  const int last=whole>=10 ? 11 : 12;
  for (int i=0;;++i){
    if (f.h<half.h){
      const Q d=sub(half,f);
      if (le(d,radius)) return false;
      if (le(d,high)) needLow=true;
    } else {
      const Q d=sub(f,half);
      if (le(d,radius)) return false;
      if (le(d,low)) needHigh=true;
    }
    if (i==last) break;
    unsigned discard=0;
    f=scale(f,10,discard);radius=scale(radius,10,discard);
    low=scale(low,10,discard);high=scale(high,10,discard);
  }
  if (needLow && needHigh) return false;
  if (needLow || needHigh) up=needHigh;
  v=double(base+(up?(1u<<e):0u))*(1./double(1ull<<47));
  return true;
}
} // namespace hp39prefix
