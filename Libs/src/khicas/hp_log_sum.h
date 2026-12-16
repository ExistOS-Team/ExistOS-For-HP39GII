// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "hp_sqrt_sum.h"

// Positive integer arithmetic progressions only. Endpoints fit exactly
// in binary64. All transcendental estimates below use elementary outward
// bounds; no accuracy assumption on the vendor log() is required.
namespace hp_log_sum {
using hp_sqrt_sum::Box;
using hp_sqrt_sum::plus;
using hp_sqrt_sum::minus;
using hp_sqrt_sum::posmul;
using hp_sqrt_sum::posdiv;
using hp_sqrt_sum::divby;
using hp_sqrt_sum::up;
using hp_sqrt_sum::down;
using hp_sqrt_sum::Stopped;

// 1 <= n/d with both n and d positive exact integers <= 2^52.
// Reduce to [1,2); n-d and n+d are then exact. This computes log1p
// without rounding a ratio close to one (large offset, short span).
inline Box logRatio(double n,double d){
  if (n==d) return Box(0);
  int k=0;
  while (2*d<=n){ d*=2; ++k; }
  const double l2=0.693147180559945309417232121458176568;
  const Box scale=posmul(Box(k),Box(down(l2),up(l2)));
  if (n==d) return scale;
  const double y=(n-d)/(n+d);
  const Box z(down(y),up(y)), square=posmul(z,z);
  // 2 atanh(z) through z^31. Since z <= 1/3, omitted terms
  // <= 2*z/(33*3^32*(1-1/9)) < 6e-17*z, even for tiny z.
  Box p=divby(Box(1),31);
  for (int j=29;j>=1;j-=2)
    p=plus(divby(Box(1),j),posmul(square,p));
  Box tail=posmul(Box(2),posmul(z,p));
  tail.hi=up(tail.hi+up(6e-17*z.hi));
  return k ? plus(scale,tail) : tail;
}

// Stirling correction for log Gamma(x), t=1/x <= 1/12. For x>0 the
// remainder after -t^7/1680 is positive and below the first omitted
// term t^9/1188. Intermediate factors are positive.
inline Box correction(const Box &t){
  const Box a=posmul(t,t);
  Box p=minus(divby(Box(1),1680),Box(0,up(a.hi/1188)));
  p=minus(divby(Box(1),1260),posmul(a,p));
  p=minus(divby(Box(1),360),posmul(a,p));
  p=minus(divby(Box(1),12),posmul(a,p));
  return posmul(t,p);
}

inline bool enclose(int lo,int hi,int k,int c,bool base10,Box &answer,Stopped stopped){
#if defined(__FAST_MATH__)
  return false;
#endif
  if (!std::numeric_limits<double>::is_iec559 ||
      std::numeric_limits<double>::digits!=53 || !k || hi<lo) return false;
  long long count=static_cast<long long>(hi)-lo+1;
  const long long step=k>0 ? k : -static_cast<long long>(k);
  const long long start=static_cast<long long>(k)*(k>0 ? lo : hi)+c;
  const long long finish=static_cast<long long>(k)*(k>0 ? hi : lo)+c+step;
  if (count<32 || start<1 || finish>(1LL<<52)) return false;
  const double d=step, after=finish;
  double first=start,product=1;
  Box prefix(0);
  // At most 12 terms. Group exact products so 1..11 costs one log.
  while (first<12*d){
    if (stopped && stopped()) return false;
    if (product*first>4503599627370496.){
      prefix=plus(prefix,logRatio(product,1)); product=1;
    }
    product*=first;
    first+=d; --count;
  }
  if (product>1) prefix=plus(prefix,logRatio(product,1));
  if (stopped && stopped()) return false;
  // u=first/d. Expand count*log(d)+log Gamma(u+count)-log Gamma(u)
  // as a positive leading sum; do not subtract two huge log Gamma values.
  const Box leading=posmul(Box(double(count)),minus(logRatio(after,1),Box(1)));
  const Box factor=minus(posdiv(Box(first),Box(d)),Box(.5));
  const Box shift=posmul(factor,logRatio(after,first));
  const Box delta=minus(correction(posdiv(Box(d),Box(after))),
                        correction(posdiv(Box(d),Box(first))));
  answer=plus(prefix,plus(plus(leading,shift),delta));
  if (base10) answer=posdiv(answer,logRatio(10,1));
  return answer.lo>0 && answer.hi>=answer.lo && !(stopped && stopped());
}

// Reuse the existing all-precision decimal cell check. The smallest
// possible answer is log10(32!) > 35. Exact decimal rescaling doesn't
// change significant digit decisions; widen the scaled endpoints too.
inline bool stable(const Box &b,double packed){
  if (!std::isfinite(packed)) return false;
  if (b.lo>=10000.) return hp_sqrt_sum::certifiesDisplay(b,packed,4);
  const Box both(b.lo<packed ? b.lo : packed,b.hi>packed ? b.hi : packed);
  return hp_sqrt_sum::certifiesDisplay(posmul(both,Box(1000)),packed*1000,4);
}
}
