#pragma once
#include "CalcStats.h"

namespace calc_stats {
// Same least-squares objective as the fit and residual graph: minimize Y
// errors. Inverse query solves that line, NOT a new X-on-Y regression.
enum class CalStatus : uint8_t { Ok, Outside, Invalid, NoFit, NoInverse, Range };

inline CalStatus calibrate(const CalcStats &s,bool inverse,double q,double &result) {
    if (!std::isfinite(q)) return CalStatus::Invalid;
    if (!s.ySlot || s.n<2 || s.n>24 || s.x.low==s.x.high) return CalStatus::NoFit;
    if (s.y.low==s.y.high) {
        if (inverse) return CalStatus::NoInverse;
        result=s.y.low;
    } else {
        // Recover the line using the same compensated, translated moments as
        // the residual plot. Avoid a rounded intercept and expanded a*x+b.
        SmallFit fit;
        if (integerMoments(s,fit)) {
            if (inverse && !fit.p) return CalStatus::NoInverse;
            if (!inverse)
                result=s.y.low+((q-s.x.low)*fit.p+double(fit.offset))/fit.d;
            else
                result=s.x.low+((q-s.y.low)*fit.d-double(fit.offset))/fit.p;
            // Large extrapolations can overflow intermediate products even
            // when the quotient fits. Fall through to the scaled path.
            if (std::isfinite(result))
                return ((inverse?result:q)<s.x.low || (inverse?result:q)>s.x.high)
                    ? CalStatus::Outside : CalStatus::Ok;
        }
        double x[24],y[24];
        for (unsigned i=0;i<s.n;++i) {x[i]=s.pair[i][0];y[i]=s.pair[i][1];}
        Center a={},b={};
        a.power=exponent(s.x);b.power=exponent(s.y);
        coordinates(x,s.n,s.x,a); coordinates(y,s.n,s.y,b);
        if (!(a.sum2>0) || !(b.sum2>0)) return CalStatus::Range;
        Sum cross,absolute;
        for (unsigned i=0;i<s.n;++i) {
            const double t=x[i]*y[i]; cross.add(t); absolute.add(std::fabs(t));
        }
        const double p=cross.get();
        // Inversion of a covariance indistinguishable from roundoff is not
        // meaningful. This is a numerical guard, not a significance test.
        if (inverse && std::fabs(p)<=64*DBL_EPSILON*absolute.get())
            return CalStatus::NoInverse;
        const double m=p/a.sum2;
        const Center &src=inverse?b:a, &dst=inverse?a:b;
        const double delta=(std::ldexp(q,-src.power)-src.mean)-src.residual;
        if (!std::isfinite(delta)) return CalStatus::Range;
        const double offset=inverse?delta/m:m*delta;
        const double v=dst.mean+(dst.residual+offset);
        result=std::ldexp(v,dst.power);
        if ((!result && v) || !std::isfinite(result)) return CalStatus::Range;
    }
    // Compare the independent-variable answer to the calibrated X domain,
    // not the observed Y extrema (which include residual scatter).
    const double independent=inverse?result:q;
    return independent<s.x.low || independent>s.x.high ? CalStatus::Outside : CalStatus::Ok;
}
}
