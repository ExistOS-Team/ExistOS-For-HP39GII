// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "hp_log_sum.h"

// Positive reciprocal and reciprocal-square tails. For z>0,
// 1/(1-exp(-z)) = 1/z + 1/2 + 2z sum_{k>=1} 1/(z^2+4*pi^2*k^2).
// Expand the last denominator by a *finite* geometric series: the
// residual has the sign of the next term and is smaller in magnitude.
// Integration with exp(-a*t), or t*exp(-a*t), z=d*t, preserves this
// inequality. Taking differences at a and b=a+n*d cancels the divergent
// 1/t parts in the first case, giving log(b/a)/d. The second leading
// term is n/(a*b). Only exact integer logRatio endpoints are accepted.
namespace hp_reciprocal {
using hp_sqrt_sum::Box;
using hp_sqrt_sum::plus;
using hp_sqrt_sum::minus;
using hp_sqrt_sum::posmul;
using hp_sqrt_sum::posdiv;
using hp_sqrt_sum::divby;
using hp_sqrt_sum::up;
using hp_sqrt_sum::down;
using hp_sqrt_sum::Stopped;
using hp_log_sum::logRatio;

inline Box tail(double a,double d,bool square){
  const Box x=divby(Box(1),a),u=divby(Box(d),a),s=posmul(u,u);
  // u<=1/16. All intermediate factors are positive. Take the entire
  // first omitted term into the enclosure, separately at each endpoint.
  Box p=square ? minus(divby(Box(5),66),Box(0,up(s.hi*up(691./2730)))) :
                 minus(divby(Box(1),132),Box(0,up(s.hi*up(691./32760))));
  p=minus(divby(Box(1),square?30:240),posmul(s,p));
  p=minus(divby(Box(1),square?42:252),posmul(s,p));
  p=minus(divby(Box(1),square?30:120),posmul(s,p));
  p=minus(divby(Box(1),square?6:12),posmul(s,p));
  return posmul(square ? posmul(x,x):x,plus(Box(.5),posmul(u,p)));
}

inline bool strict(){
#if defined(__FAST_MATH__)
  return false;
#else
  return std::numeric_limits<double>::is_iec559 && std::numeric_limits<double>::digits==53;
#endif
}

// Digamma(m/k), m/k>=16. No subtraction of near-equal large terms.
inline bool psi(unsigned m,unsigned k,Box &out){
  if (!strict() || !k || k>m/16) return false;
  out=minus(logRatio(m,k),posmul(Box(k),tail(m,k,false)));
  return true;
}

inline bool enclose(unsigned first,unsigned step,unsigned n,bool square,
                    Box &out,Stopped stop){
  if (!strict() || !first || !step || !n ||
      first+1ull*n*step>(1ull<<52) || stop()) return false;
  const double d=step,b=first+1ull*n*step;
  double a=first;
  Box prefix(0);
  while (a<16*d && n){
    if (stop()) return false;
    const Box x=divby(Box(1),a);
    prefix=plus(prefix,square ? posmul(x,x):x);
    a+=d;--n;
  }
  if (!n){ out=prefix; return !stop(); }
  const Box lead=square ? divby(divby(Box(n),a),b) : divby(logRatio(b,a),d);
  out=plus(prefix,plus(lead,minus(tail(a,d,square),tail(b,d,square))));
  return !stop();
}

// Only the decimal display is rounded. The answer slot gets the
// binary64 midpoint, not a decimal string. Decline uncertain half cells
// to the old arithmetic path rather than guessing a last digit.
inline bool stable(const Box &b,double v){
  if (!(b.lo>0 && b.lo<=b.hi && b.hi<1e10)) return false;
  if (!std::isfinite(v) || v<=0) return false;
  Box q(v<b.lo?v:b.lo,v>b.hi?v:b.hi);
  if (q.hi-q.lo>q.lo*1e-14) return false;
  while (q.lo<10000.) q=posmul(q,Box(100000000.));
  return hp_sqrt_sum::certifiesDisplay(q,q.lo,4);
}
} // namespace hp_reciprocal
