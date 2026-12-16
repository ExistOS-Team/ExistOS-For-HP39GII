#pragma once

#include "CalcStats.h"

namespace calc_stats {

// A read-only function of one row, not a copy of the dataset. Cache only
// the six affine quantities, display scale and binary exponents during trace.
// denominator: positive = exact numerator; 0 = scaled floating; -1 = zero.
struct ResidualMap {
    double xMean,yMean,xError,yError,slope,factor,roundoff;
    int denominator;
    int16_t xPower,power;

    bool near(double e) const { return roundoff>0.0 && std::fabs(e)<=roundoff; }
    double at(const CalcStats &s,int i) const {
        const double x=s.pair[i][0], y=s.pair[i][1];
        if (denominator<0) return 0;
        if (denominator)
            return (y-yMean)*denominator-(x-xMean)*slope-yError;
        return ((std::ldexp(y,-power)-yMean)-yError) -
               slope*((std::ldexp(x,-xPower)-xMean)-xError);
    }
    double unscale(double e) const {
        return denominator ? e/denominator : std::ldexp(e,power);
    }
    int height(double e) const {
        const double a=near(e) ? 0.0 : e*factor;
        return 57-int(a<0 ? a-0.5 : a+0.5);
    }
};
static_assert(sizeof(ResidualMap)==64,"Keep trace inside the input line and grid scratch");

struct Residuals: ResidualMap {
    double raw[24]; // common scale: exact numerator or centered Y units
    int peak;
    bool uncertain(int i) const { return near(raw[i]); }
    // Do not jump to a row on the strength of rounding noise alone.
    int peakForCursor() const { return uncertain(peak) ? 0 : peak; }
    double value(int i) const { return unscale(raw[i]); }
};

// Work with scaled deviations around a second, compensated center. Using
// Y - (intercept + slope*X) directly can overflow, and subtracting a rounded
// intercept loses the entire residual on offsets near 2^53.
inline bool residuals(const CalcStats &s,Residuals &r) {
    const int n=s.n;
    if (!s.ySlot || n<2 || n>24 || s.x.low==s.x.high) return false;
    static_cast<ResidualMap&>(r)={};
    r.denominator=-1;
    r.peak=0;
    if (n==2 || s.y.low==s.y.high) {
        for (int i=0; i<n; ++i) r.raw[i]=0;
        return true;
    }
    SmallFit fit;
    if (integerMoments(s,fit)) {
        // Origin ±2^53, but translated x,y <=2^14/n, |p| and d <=2^26.
        // The common numerator is exact in int64 and in a binary64 mantissa.
        r.denominator=fit.d;
        r.slope=fit.p;
        r.xMean=s.x.low;
        r.yMean=s.y.low;
        r.yError=double(fit.offset);
        for (int i=0; i<n; ++i) r.raw[i]=r.at(s,i);
    } else {
        double x[24];
        for (int i=0; i<n; ++i) {
            x[i]=s.pair[i][0];
            r.raw[i]=s.pair[i][1];
        }
        Center a={},b={};
        a.power=exponent(s.x);
        b.power=exponent(s.y);
        coordinates(x,n,s.x,a);
        coordinates(r.raw,n,s.y,b);
        if (!(a.sum2>0) || !(b.sum2>0)) return false;
        Sum cross;
        for (int i=0; i<n; ++i) cross.add(x[i]*r.raw[i]);
        const double m=cross.get()/a.sum2;
        r.xPower=int16_t(a.power);
        r.power=int16_t(b.power);
        r.slope=m;
        r.xMean=a.mean;
        r.yMean=b.mean;
        r.xError=a.residual;
        r.yError=b.residual;
        r.denominator=0;
        // Avoid a full-height spike plot for roundoff on a nearly exact
        // line. This is a display floor, not a significance test.
        r.roundoff=64*DBL_EPSILON*(b.high-b.low);
        for (int i=0; i<n; ++i) r.raw[i]-=m*x[i];
    }
    for (int i=1; i<n; ++i)
        if (std::fabs(r.raw[i])>std::fabs(r.raw[r.peak])) r.peak=i;
    if (r.raw[r.peak] && !r.uncertain(r.peak)) r.factor=21.0/std::fabs(r.raw[r.peak]);
    return true;
}

} // namespace calc_stats
