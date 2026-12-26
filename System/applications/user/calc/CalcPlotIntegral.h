#pragma once

#include "CalcPlotRpn.h"
#include <algorithm>

// A *numerical*, signed integral over the compiled curve. Never integrate a
// screen polyline, interpolate samples, or ask Giac to evaluate user code.
// A finite quadrature rule alone can see a very convincing zero over a pole.
// Screen the RPN domain and phase on every subinterval before accepting it.
template<class Stop>
inline bool calcIntegralStopThunk(void *c) { return (*static_cast<Stop *>(c))(); }

struct CalcPlotIntegral {
    const uint8_t *ops, *args;
    const double *constants;
    int length, count;
    bool degrees;

    struct Range { double lo, hi; };
    enum { MAX_DEPTH = 24, MAX_PANELS = 127 };

    static Range product(Range a, Range b, bool divide=false) {
        const double ll=divide ? a.lo/b.lo : a.lo*b.lo, lh=divide ? a.lo/b.hi : a.lo*b.hi;
        const double hl=divide ? a.hi/b.lo : a.hi*b.lo, hh=divide ? a.hi/b.hi : a.hi*b.hi;
        return {std::min(std::min(ll,lh),std::min(hl,hh)),
                std::max(std::max(ll,lh),std::max(hl,hh))};
    }
    static Range magnitude(Range a) {
        if (a.lo>=0) return a;
        if (a.hi<=0) return {-a.hi,-a.lo};
        return {0,std::max(-a.lo,a.hi)};
    }

    // Natural interval extensions for this whitelist. Correlation loss
    // (e.g. x-x) may cause refusal, never permission to cross a denominator
    // that can include zero. libm rounding precludes a proof for all inputs.
    CalcIntegralStatus screen(double left, double right, double &peak) const {
        Range stack[16];
        int n=0;
        for (int i=0;i<length;++i) {
            const uint8_t op=ops[i];
            if (op==OP_VAR_X || op==OP_CONST) {
                if (n==16) return INTEGRAL_UNSUPPORTED;
                if (op==OP_VAR_X) stack[n++]={left,right};
                else {
                    if (args[i]>=count || !plotFinite(constants[args[i]])) return INTEGRAL_UNSUPPORTED;
                    stack[n++]={constants[args[i]],constants[args[i]]};
                }
                continue;
            }
            const bool binary=op==OP_ADD || op==OP_SUB || op==OP_MUL || op==OP_DIV || op==OP_POW;
            if (n<(binary ? 2 : 1)) return INTEGRAL_UNSUPPORTED;
            if (binary) --n;
            Range &a=stack[n-1];
            switch (op) {
            case OP_ADD: a={a.lo+stack[n].lo,a.hi+stack[n].hi}; break;
            case OP_SUB: a={a.lo-stack[n].hi,a.hi-stack[n].lo}; break;
            case OP_MUL: a=product(a,stack[n]); break;
            case OP_DIV: {
                const Range d=magnitude(stack[n]);
                if (d.lo==0 || d.hi>16*d.lo) return INTEGRAL_UNSTABLE;
                a=product(a,stack[n],true);
                break;
            }
            case OP_POW: {
                const double e=stack[n].lo;
                if (ops[i-1]!=OP_CONST || e<1 || e>8 || e!=(int)e) return INTEGRAL_UNSUPPORTED;
                int power=(int)e;
                if (!(power&1)) a=magnitude(a);
                Range acc={1,1};
                // Match the evaluator's repeated-squaring order.
                do {
                    if (power&1) acc={acc.lo*a.lo,acc.hi*a.hi};
                    a={a.lo*a.lo,a.hi*a.hi};
                    power>>=1;
                } while (power);
                a=acc;
                break;
            }
            case OP_NEG: a={-a.hi,-a.lo}; break;
            case OP_ABS: a=magnitude(a); break;
            case OP_SQUARE:
                a=magnitude(a);
                a={a.lo*a.lo,a.hi*a.hi};
                break;
            case OP_CUBE: a={a.lo*a.lo*a.lo,a.hi*a.hi*a.hi}; break;
            case OP_SQRT:
                if (a.lo<0) return INTEGRAL_UNSTABLE;
                a={sqrt(a.lo),sqrt(a.hi)};
                break;
            case OP_LN:
            case OP_LOG10:
                if (a.lo<=0 || a.hi>16*a.lo) return INTEGRAL_UNSTABLE;
                a=op==OP_LN ? Range{log(a.lo),log(a.hi)} : Range{log10(a.lo),log10(a.hi)};
                break;
            case OP_EXP:
                if (a.hi-a.lo>32 && a.hi>=-745) return INTEGRAL_UNSTABLE;
                a={exp(a.lo),exp(a.hi)};
                break;
            case OP_SIN:
            case OP_COS: {
                if (degrees) { a.lo*=M_PI/180.0; a.hi*=M_PI/180.0; }
                if (a.hi-a.lo>M_PI || magnitude(a).hi>1e12) return INTEGRAL_UNSTABLE;
                // sin and cos are 1-Lipschitz in radians. Include argument
                // rounding when a large phase is reduced to a small range.
                const double m=a.lo+(a.hi-a.lo)*0.5;
                const double h=std::max(m-a.lo,a.hi-m)+
                    16*std::numeric_limits<double>::epsilon()*(1+fabs(m));
                const double y=op==OP_SIN ? sin(m) : cos(m);
                a={std::max(-1.0,y-h),std::min(1.0,y+h)};
                break;
            }
            default: return INTEGRAL_UNSUPPORTED;
            }
            if (!plotFinite(a.lo) || !plotFinite(a.hi)) return INTEGRAL_UNSTABLE;
        }
        if (n!=1) return INTEGRAL_UNSUPPORTED;
        peak=magnitude(stack[0]).hi;
        return INTEGRAL_OK;
    }

    using StopFn = bool (*)(void *);
    template<class Stop>
    inline CalcIntegralStatus integrate(double from, double to, Stop stopped, double &result) const {
        return integrateCore(from, to, &calcIntegralStopThunk<Stop>, &stopped, result);
    }

    CALC_PLOT_ARM_O2 __attribute__((noinline))
    CalcIntegralStatus integrateCore(double from, double to, StopFn stop, void *stopCtx, double &result) const {
        // Positive Gauss 7 / Kronrod 15 nodes and weights; standard table
        // https://netlib.org/quadpack/dqk15.f . Both estimates share samples.
        static const double node[7]={.99145537112081264,.94910791234275852,.86486442335976907,
            .74153118559939444,.58608723546769113,.40584515137739717,.20778495500789847};
        static const double kw[8]={.022935322010529225,.063092092629978553,.10479001032225018,
            .14065325971552592,.16900472663926790,.19035057806478541,.20443294007529889,
            .20948214108472783};
        static const double gw[4]={.12948496616886969,.27970539148927667,.38183005050511894,
            .41795918367346939};
        if (!plotFinite(to-from) || length<1) return INTEGRAL_DOMAIN;
        auto sample=[&](double x,double &y) {
            return !stop(stopCtx) && evalRpnProgram(ops,args,constants,length,x,0,degrees,&y);
        };
        double left=std::min(from,to),right=std::max(from,to);
        double unused;
        if (!sample(left,unused) || !sample(right,unused)) return INTEGRAL_DOMAIN;
        if (left==right) {
            const auto guard=screen(left,right,unused);
            if (guard==INTEGRAL_OK) result=0;
            return guard;
        }
        // Depth first, no recursion or heap. A deferred interval begins
        // where its completed left neighbour ends.
        double ends[MAX_DEPTH], sum=0,compensation=0,absolute=0,error=0;
        uint8_t depths[MAX_DEPTH];
        int n=0,depth=0;
        bool underflow=false;
        for (int panels=0;panels<MAX_PANELS;++panels) {
            const double h=(right-left)*.5, mid=left+h;
            if (!(left<mid && mid<right)) return INTEGRAL_UNSTABLE;
            double y,peak;
            if (!sample(mid,y)) return INTEGRAL_DOMAIN;
            const auto guard=screen(left,right,peak);
            if (guard==INTEGRAL_UNSUPPORTED) return guard;
            if (guard==INTEGRAL_OK) {
                double k=kw[7]*y,g=gw[3]*y,ma=fabs(y),weighted=kw[7]*ma;
                for (int j=0;j<7;++j) {
                    const double dx=h*node[j], l=mid-dx,r=mid+dx;
                    if (!(left<l && l<mid && mid<r && r<right)) return INTEGRAL_UNSTABLE;
                    double a,b;
                    if (!sample(l,a) || !sample(r,b)) return INTEGRAL_DOMAIN;
                    k+=kw[j]*(a+b);
                    if (j&1) g+=gw[j/2]*(a+b);
                    weighted+=kw[j]*(fabs(a)+fabs(b));
                    ma=std::max(ma,std::max(fabs(a),fabs(b)));
                }
                const double part=h*k, local=h*fabs(k-g);
                if (!plotFinite(part) || !plotFinite(local) || !plotFinite(weighted))
                    return INTEGRAL_UNSTABLE;
                // Also guard against a narrow unsampled feature. Large
                // cancellation is checked globally, not rounded to zero.
                if (local<=1e-12+1e-10*fabs(part) && (peak<=16*ma || h*peak<1e-13)) {
                    // A subnormal tail may vanish without invalidating an
                    // otherwise well-resolved Gaussian. Do not accept the
                    // case in which every nonzero panel vanished.
                    underflow |= part==0 && k!=0;
                    const double adjusted=part-compensation, next=sum+adjusted;
                    compensation=(next-sum)-adjusted;
                    sum=next;
                    absolute+=h*weighted;
                    error+=local;
                    if (!n) {
                        const double noise=error+64*std::numeric_limits<double>::epsilon()*absolute;
                        if ((underflow && absolute==0) || !plotFinite(sum) ||
                            !plotFinite(noise) || noise>1e-10+1e-9*fabs(sum))
                            return INTEGRAL_UNSTABLE;
                        // Do not print meaningless digits of a cancellation
                        // residual. Well-conditioned tiny values stay tiny.
                        if (fabs(sum)<=noise) result=0;
                        else if (noise>5e-8*fabs(sum)) return INTEGRAL_UNSTABLE;
                        else result=from<=to ? sum : -sum;
                        return INTEGRAL_OK;
                    }
                    --n;
                    left=right;
                    right=ends[n];
                    depth=depths[n];
                    continue;
                }
            }
            if (depth>=MAX_DEPTH) return INTEGRAL_UNSTABLE;
            ends[n]=right;
            depths[n++]=++depth;
            right=mid;
        }
        return INTEGRAL_UNSTABLE;
    }
};
