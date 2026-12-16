#pragma once
// Euler reflection and Gauss's digamma formula contain mathematical
// multiples of pi as arguments of Giac's *mode-dependent* sin/cos/tan.
// Convert only those phases, never a factor, logarithm or Gamma parameter.
// No angle-mode mutation, including on error and ON cancellation.
#ifndef NO_NAMESPACE_GIAC
namespace giac {
#endif
  static inline gen hpSpecialHalfTurn(GIAC_CONTEXT){
#ifdef HP39
    const int mode=angle_mode(contextptr);
    if (mode==1) return 180;
    if (mode==2) return 200;
#endif
    return cst_pi;
  }
#if defined(HP39) && defined(USE_GMP_REPLACEMENTS) && defined(MP_28BIT)
  // No finite input becomes a pole, or zero because an intermediate factorial
  // exceeded its budget. The active scope also protects Ans and assignments.
  static inline gen hpSpecialLimit(GIAC_CONTEXT){
    if (ctrl_c || interrupted) return undef;
    HpFactorialScope::noteSpecial(contextptr);
    return gensizeerr(gettext("factorial size limit"));
  }
  static inline bool hpSpecialFit(const gen &x){
    return x.type==_INT_ || (x.type==_ZINT &&
      unsigned(mp_count_bits(x._ZINTptr))<=hp39CombinationBits(FACTORIAL_SIZE_LIMIT));
  }
  static inline gen hpSpecialRange(GIAC_CONTEXT){
    if (ctrl_c || interrupted) return undef;
    HpFactorialScope::noteRange(contextptr);
    return gensizeerr(gettext("Gamma/Beta numeric range"));
  }
  // Compute sin(pi*(a+b)) on the represented input, without adding
  // a tiny fraction directly to a large integer. Near +/-1 express
  // both fractions as distances to the adjacent half-turn.
  static inline double hpSinPi(double a,double b=0.){
    const double m=std::round(a),n=std::round(b);
    const double p=a-m,q=b-n;
    double r=p+q;
    if (r>.5) r=(.5-p)+(.5-q);
    else if (r<-.5) r=(-.5-p)+(-.5-q);
    if ((std::fmod(m,2.)!=0.) != (std::fmod(n,2.)!=0.)) r=-r;
    return std::sin(3.14159265358979323846*r);
  }
  // Finite nonzero mathematical values do not turn into infinity or
  // a zero on intermediate binary64 overflow or underflow.
  static inline gen hpSpecialNumber(double y,GIAC_CONTEXT){
    // The compact gen representation consumes five low fraction bits.
    // Below min_normal/256 the displayed 12 digits cease to be reliable;
    // an apparently ordinary subnormal here can be wrong by many percent.
    if (!std::isfinite(y) || std::fabs(y)<2.22507385850720138309e-308/256.)
      return hpSpecialRange(contextptr);
    const gen r(y);
    if (r.type!=_DOUBLE_ || !std::isfinite(r._DOUBLE_val) || r._DOUBLE_val==0)
      return hpSpecialRange(contextptr);
    return r;
  }
#endif
#ifndef NO_NAMESPACE_GIAC
}
#endif
