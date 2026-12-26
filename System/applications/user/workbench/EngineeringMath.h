#pragma once
#include <stdint.h>
#include <math.h>

// Ordinary RC circuits and canonical unit-step
// systems. No CAS, external data, device I/O or heap allocation.
namespace study { namespace eng {
constexpr double pi=3.1415926535897932384626433832795;
inline bool finite(double x) {return isfinite(x);}
inline bool positive(double x) {return finite(x) && x>=1e-6 && x<=1e6;}

struct RCResult {double tau,cutoff,gain,db,phase;bool phaseDefined;};
inline bool rcResponse(double resistanceK,double capacitanceU,double frequency,bool high,RCResult &o) {
    // Units: kOhm*uF = ms; frequency in Hz; phase in degrees always.
    if (!positive(resistanceK)||!positive(capacitanceU)||!finite(frequency)||
        frequency<0||frequency>1e9||(frequency>0&&frequency<1e-9)) return false;
    const double tau=resistanceK*capacitanceU*.001;
    const double cutoff=1/(2*pi*tau),ratio=frequency/cutoff;
    const double den=sqrt(1+ratio*ratio);
    const double gain=high?ratio/den:1/den;
    const bool defined=!high || frequency>0;
    // HP zero input frequency has zero gain; its phase is undefined.
    const double phase=high?atan2(1.0,ratio)*(180/pi):-atan(ratio)*(180/pi);
    const double db=high?(ratio>0?-10/log(10.)*log1p(1/(ratio*ratio)):-INFINITY):
                         -10/log(10.)*log1p(ratio*ratio);
    o={tau,cutoff,gain,db,defined?phase:0,defined};
    return finite(gain)&&finite(cutoff)&&finite(tau);
}

// First-order filter synthesis uses a target cutoff frequency, not the
// magnitude response at that frequency. The known component and returned
// component must both be within the pre-existing RC input domain.
inline bool rcSize(double known,double cutoffHz,double &component) {
    if(!positive(known)||!finite(cutoffHz)||cutoffHz<=0||cutoffHz>1e9||cutoffHz<1e-9)return false;
    const double value=1000/(2*pi*known*cutoffHz);
    if(!positive(value))return false;
    component=value;return true;
}

// IEC E12 preferred nominal values, repeated by decade. Select closest
// component by absolute difference (ties choose smaller), not by closest
// cutoff; the actual cutoff and relative error must be recomputed from it.
inline bool rcNominalE12(double ideal,double &nominal) {
    if(!positive(ideal))return false;
    static constexpr uint8_t series[]={10,12,15,18,22,27,33,39,47,56,68,82,100};
    double x=ideal,decade=1;
    while(x<1){x*=10;decade*=.1;}
    while(x>=10){x*=.1;decade*=10;}
    unsigned i=0;
    // Repeated normalization can perturb a decimal midpoint by a few
    // binary ulps. Treat that roundoff as equality, choosing the lower.
    const double threshold=x*20-2e-13;
    while(i+1<sizeof(series) && threshold>double(series[i]+series[i+1]))++i;
    // Round endpoints back into the inclusive existing RC input range
    // to absorb binary decade accumulation error (not out-of-domain input).
    nominal=fmax(1e-6,fmin(1e6,decade*series[i]*.1));
    return true;
}
inline bool rcDesign(double known,double target,bool e12,double &component,double &actual,double &deviation) {
    double ideal,part;
    if(!rcSize(known,target,ideal))return false;
    if(e12){if(!rcNominalE12(ideal,part))return false;}else part=ideal;
    const double f=1000/(2*pi*known*part),err=100*(f/target-1);
    if(!finite(f)||!finite(err))return false;
    component=part;actual=f;deviation=err;return true;
}
struct ControlParams {
    double gain,scale,damping,duration;bool second;
    bool valid() const {
        return finite(gain)&&fabs(gain)<=1e6&&positive(scale)&&positive(duration)&&
               (!second||(finite(damping)&&damping>=0&&damping<=20));
    }
    double normalizedTime(double t) const {return second?scale*t:t/scale;}
};
inline double sinc(double v) {
    if (fabs(v)<1e-4) {const double w=v*v;return 1-w/6+w*w/120;}
    return sin(v)/v;
}
inline double secondUnit(double z,double u) {
    if (!u) return 0;
    // Cancel-free near t=0: Taylor solution of y''+2*z*y'+y=1.
    // Bound both u and damping*u before using the truncated series.
    if (u<1e-3 && z*u<1e-3) {
        const double u2=u*u;
        return u2*(.5-z*u/3+(4*z*z-1)*u2/24);
    }
    if (z<1) {
        const double v=u*sqrt((1-z)*(1+z)),e=exp(-z*u),h=sin(v/2);
        return -expm1(-z*u)+e*(2*h*h-z*u*sinc(v));
    }
    if (z==1) return -expm1(-u)-u*exp(-u);
    const double q=sqrt((z-1)*(z+1)),a=1/(z+q),d=2*q;
    // Slow root uses the reciprocal form to avoid cancellation. expm1
    // retains the repeated-root limit continuously as z tends to one.
    return -expm1(-a*u)-a*exp(-a*u)*(-expm1(-d*u))/d;
}
inline bool stepResponse(const ControlParams &p,double t,double &y) {
    if (!p.valid()||!finite(t)||t<0||t>p.duration) return false;
    const double u=p.normalizedTime(t);
    const double unit=p.second?secondUnit(p.damping,u):-expm1(-u);
    y=p.gain*unit;
    return finite(y);
}
inline double overshootFraction(const ControlParams &p) {
    if (!p.second||p.damping>=1) return 0;
    const double z=p.damping;
    return exp(-pi*z/sqrt((1-z)*(1+z)));
}
} }
