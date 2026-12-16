// Copyright (C) 2026 ExistOS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef GIAC_HP_SQRT_SUM_H
#define GIAC_HP_SQRT_SUM_H
#include <cmath>
#include <limits>

// Strict binary64 only. All basic operations widen each endpoint; no
// assumption about correct rounding of libm sqrt is needed.
namespace hp_sqrt_sum {
  struct Box {
    double lo,hi;
    explicit Box(double x):lo(x),hi(x){}
    Box(double l,double h):lo(l),hi(h){}
  };
  inline double down(double x){ return std::nextafter(x,-std::numeric_limits<double>::infinity()); }
  inline double up(double x){ return std::nextafter(x,std::numeric_limits<double>::infinity()); }
  inline Box plus(const Box &a,const Box &b){ return Box(down(a.lo+b.lo),up(a.hi+b.hi)); }
  inline Box minus(const Box &a,const Box &b){ return Box(down(a.lo-b.hi),up(a.hi-b.lo)); }
  // Used only for nonnegative intervals, and division requires b.lo>0.
  inline Box posmul(const Box &a,const Box &b){ return Box(down(a.lo*b.lo),up(a.hi*b.hi)); }
  inline Box posdiv(const Box &a,const Box &b){ return Box(down(a.lo/b.hi),up(a.hi/b.lo)); }
  inline Box divby(const Box &a,double k){ return Box(down(a.lo/k),up(a.hi/k)); }

  inline bool root(int n,Box &r){
    const double x=n;
    const double g=std::sqrt(x);
    if (!std::isfinite(g) || g<=0) return false;
    double lo=g,hi=g;
    for (unsigned i=0;i<5;++i){
      const bool l=up(lo*lo)<=x, h=down(hi*hi)>=x;
      if (l && h){ r=Box(lo,hi); return true; }
      if (!l) lo=down(lo);
      if (!h) hi=up(hi);
    }
    return false;
  }

  struct Derivatives {
    Box first,third,fifth;
    Derivatives(int n,const Box &r):
      first(posdiv(Box(0.5),r)),
      third(posdiv(Box(0.375),posmul(posmul(Box(n),Box(n)),r))),
      fifth(0) {
      const Box sq=posmul(Box(n),Box(n));
      fifth=posdiv(Box(3.28125),posmul(posmul(sq,sq),r));
    }
  };

  typedef bool (*Stopped)();
  template<bool Stream>
  inline bool encloseImpl(int l,int h,Box &answer,Stopped stopped){
#if defined(__FAST_MATH__)
    // A build without strict arithmetic must never admit this proof.
    return false;
#endif
    if (!std::numeric_limits<double>::is_iec559 || std::numeric_limits<double>::digits!=53 ||
        l<0 || h<l) return false;
    const long long span=static_cast<long long>(h)-l;
    if (Stream ? (span<999 || span>9999) : span<100000) return false;
    Box prefix(0),r(0);
    // Term n=0 is exact. Moving at most 31 positive terms out removes the
    // singular derivative at 0 and makes the remainder small near 100001.
    for (int j=l>1?l:1;j<32;++j){
      if ((stopped && stopped()) || !root(j,r)) return false;
      prefix=plus(prefix,r);
    }
    if (stopped && stopped()) return false;
    if (l<32) l=32;
    Box a(0),b(0);
    if (!root(l,a) || !root(h,b)) return false;

    // Integral = (2/3)*(H-L)*(H+sqrt(H)*sqrt(L)+L)/(sqrt(H)+sqrt(L)).
    // This avoids subtracting nearly equal large H^(3/2) and L^(3/2).
    const Box ratio=posdiv(plus(plus(Box(l),posmul(a,b)),Box(h)),plus(a,b));
    // Cast before subtraction and keep the int32 domain explicit.
    Box s=divby(posmul(Box(2*(double(h)-l)),ratio),3);
    if (Stream){
      // A second valid enclosure can be tighter at small lower indices.
      const Box diff=minus(posmul(Box(h),b),posmul(Box(l),a));
      if (diff.lo>0){
        const Box other=divby(posmul(Box(2),diff),3);
        s=Box(s.lo>other.lo?s.lo:other.lo,s.hi<other.hi?s.hi:other.hi);
        if (s.lo>s.hi) return false;
      }
    }
    s=plus(s,divby(plus(a,b),2));
    const Derivatives u(l,a), v(h,b);
    s=plus(s,divby(minus(v.first,u.first),12));
    s=minus(s,divby(minus(v.third,u.third),720));
    s=plus(s,divby(minus(v.fifth,u.fifth),30240));

    // Euler--Maclaurin through B6: on [0,1], |B6| <= 1/42.
    // f^(6)<0, so the absolute remainder is at most
    // (f^(5)(L)-f^(5)(H))/30240 <= f^(5)(L)/30240.
    const double error=divby(u.fifth,30240).hi;
    answer=plus(prefix,plus(s,Box(-error,error)));
    return !(stopped && stopped());
  }

  inline bool enclose(int l,int h,Box &answer,Stopped stopped){
    return encloseImpl<false>(l,h,answer,stopped);
  }

  // Calc scalar AUTO/SCI recognizes at most thirteen significant digits.
  // Check all settings, not only today's, and include the actual packed
  // gen value. The outward half-cell test rejects ties and exponent changes.
  inline bool certifiesDisplay(const Box &answer,double stored,int e=7){
    if (!std::isfinite(stored)) return false;
    static const double pow10[]={1,10,100,1000,10000,100000,1000000,10000000,
      100000000,1000000000,10000000000.,100000000000.,1000000000000.,
      10000000000000.,100000000000000.,1000000000000000.};
    const double a=stored<answer.lo?stored:answer.lo;
    const double b=stored>answer.hi?stored:answer.hi;
    if (e<4 || e>14) return false;
    while (e<14 && a>=pow10[e+1]) ++e;
    if (!(a>=pow10[e] && a<=b && b<pow10[e+1])) return false;
    for (int digits=1;digits<=13;++digits){
      const int p=e+1-digits;
      const double lo=p>=0?down(a/pow10[p]):down(a*pow10[-p]);
      const double hi=p>=0?up(b/pow10[p]):up(b*pow10[-p]);
      if (std::floor(down(lo+0.5))!=std::floor(up(hi+0.5))) return false;
    }
    return true;
  }
}
#endif
