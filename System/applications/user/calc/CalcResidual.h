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

// Compute one affine residual map, not an array for every consumer. If a
// plot needs the actual samples, its own Y output buffer doubles as workspace.
// A small-data lack-of-fit diagnostic keeps only the map when grouping.
inline __attribute__((noinline)) bool scaledResidualBasis(const CalcStats &s, ResidualMap &r,
                                                          double *y,bool keep) {
    const int n=s.n;double x[24];
    for(int i=0;i<n;++i){x[i]=s.pair[i][0];y[i]=s.pair[i][1];}
    Center a={},b={};a.power=exponent(s.x);b.power=exponent(s.y);
    coordinates(x,n,s.x,a);coordinates(y,n,s.y,b);
    if(!(a.sum2>0)||!(b.sum2>0))return false;
    Sum cross;for(int i=0;i<n;++i)cross.add(x[i]*y[i]);
    r.slope=cross.get()/a.sum2;r.xPower=int16_t(a.power);r.power=int16_t(b.power);
    r.xMean=a.mean;r.yMean=b.mean;r.xError=a.residual;r.yError=b.residual;r.denominator=0;
    r.roundoff=64*DBL_EPSILON*(b.high-b.low);
    if(keep)for(int i=0;i<n;++i)y[i]-=r.slope*x[i];
    return true;
}
inline __attribute__((noinline)) bool mappingOnly(const CalcStats &s,ResidualMap &r){
    double y[24];return scaledResidualBasis(s,r,y,false);
}
inline __attribute__((noinline)) bool residualBasis(const CalcStats &s,ResidualMap &r,double *raw) {
    const int n=s.n;
    if(!s.ySlot||n<2||n>24||s.x.low==s.x.high)return false;
    r={};r.denominator=-1;
    if(n>2&&s.y.low!=s.y.high){
        SmallFit fit;
        if(!integerMoments(s,fit))return raw?scaledResidualBasis(s,r,raw,true):mappingOnly(s,r);
        // The common numerator remains exact in int64 and the binary64 mantissa.
        r.denominator=fit.d;r.slope=fit.p;r.xMean=s.x.low;r.yMean=s.y.low;r.yError=double(fit.offset);
    }
    if(raw)for(int i=0;i<n;++i)raw[i]=r.at(s,i);
    return true;
}
inline bool residuals(const CalcStats &s,Residuals &r) {
    const int n=s.n;
    if(!residualBasis(s,r,r.raw))return false;
    r.peak=0;
    for (int i=1; i<n; ++i)
        if (std::fabs(r.raw[i])>std::fabs(r.raw[r.peak])) r.peak=i;
    if (r.raw[r.peak] && !r.uncertain(r.peak)) r.factor=21.0/std::fabs(r.raw[r.peak]);
    return true;
}

} // namespace calc_stats
