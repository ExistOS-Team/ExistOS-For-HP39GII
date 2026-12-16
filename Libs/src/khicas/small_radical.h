// GPL-3.0-or-later
#pragma once
#include "small_rref.h"

namespace giac {

// One scratch row is sufficient for rationalising a scalar. Share the
// square-free basis, checked products and conjugation with matrix RREF.
// Only exact elements of Q(sqrt(p1),...,sqrt(p4)) are admitted; a false
// return means start over with the original, unmodified Giac expression.
struct small_radical : small_qmatrix<1,2> {
  struct number {
    element num;
    int den; // strictly positive
  };

  bool literal(number &x,int n,int d=1,int root=1){
    if (d<=0 || !set(0,0,n,root)) return false;
    x.num=data[0][0];
    x.den=d;
    return true;
  }

  void negate(number &x) const {
    for (int i=0;i<terms;++i) x.num.v[i]=-x.num.v[i];
  }

  static int gcd(int a,int b){
    while (b){ int t=a%b; a=b; b=t; }
    return a;
  }

  void cancel(number &x) const {
    int d=x.den;
    for (int i=0;i<terms && d>1;++i){
      const int c=x.num.v[i];
      if (c) d=gcd(d,c<0 ? -c : c);
    }
    if (d==1) return;
    x.den/=d;
    for (int i=0;i<terms;++i) x.num.v[i]/=d;
  }

  bool add(number &a,const number &b) const {
    const int d=gcd(a.den,b.den);
    const int u=b.den/d,v=a.den/d;
    const int64_t den=int64_t(a.den)*u;
    if (den>INT32_MAX) return false;
    for (int i=0;i<terms;++i){
      // 2*(INT32_MAX^2) still fits signed 64 bits.
      const int64_t s=int64_t(a.num.v[i])*u+int64_t(b.num.v[i])*v;
      if (s< -INT32_MAX || s>INT32_MAX) return false;
      a.num.v[i]=int(s);
    }
    a.den=int(den);
    cancel(a);
    return true;
  }

  bool multiply(number &a,const number &b) const {
    const int64_t den=int64_t(a.den)*b.den;
    if (den>INT32_MAX) return false;
    element prod={};
    if (!accumulate(prod,a.num,b.num,1)) return false;
    a.num=prod;
    a.den=int(den);
    cancel(a);
    return true;
  }

  template<class Stop>
  bool invert(number &x,const Stop &stop){
    if (zero(x.num)) return false;
    data[0][0]=x.num;
    data[0][1]=element{};
    data[0][1].v[0]=x.den;
    if (!solve(1,2,stop)) return false;
    x.num=data[0][1];
    x.den=data[0][0].v[0];
    if (x.den<0){
      negate(x);
      x.den=-x.den;
    }
    return x.den>0;
  }

  // Principal square root only. For a+b*sqrt(d), the two real parts
  // have squares (a +/- sqrt(a^2-b^2*d))/2. Require both integers and
  // put the larger root first, including for a negative cross term.
  bool denest(number &x){
    const int a=x.num.v[0];
    if (x.den!=1 || a<0 || a>32767) return false;
    int k=0;
    for (int i=1;i<terms;++i){
      if (!x.num.v[i]) continue;
      if (k) return false;
      k=i;
    }
    if (!k) return a==0 ? literal(x,0) : literal(x,1,1,a);
    const int b=x.num.v[k];
    if (b< -32767 || b>32767) return false;
    const int64_t disc=int64_t(a)*a-int64_t(b)*b*rad[k];
    if (disc<0) return false;
    int lo=0,hi=a;
    while (lo<hi){
      const int z=(lo+hi+1)/2;
      if (z*z>disc) hi=z-1;
      else lo=z;
    }
    if (lo*lo!=disc || ((a+lo)&1)) return false;
    number y;
    return literal(x,1,1,(a+lo)/2) && literal(y,b>0 ? 1 : -1,1,(a-lo)/2) && add(x,y);
  }
};

} // namespace giac
