#pragma once
#include <float.h>
#include <math.h>
#include <stdint.h>

// Regularized probabilities for a small, bounded educational worksheet.
// Shape parameters are integers or half-integers. Never call lgamma(): its
// sign state would change the embedded runtime. Sources in PROBABILITY.md.
namespace chance {
enum class Law : uint8_t { Normal, Student, Chi2, Fisher, Binomial, Poisson, Uniform, Exponential, Geometric };
enum class Query : uint8_t { Left, Right, Range, Inverse, Density };
enum class Status : uint8_t { OK, Domain, Spread, Df, Count, Rate, Success, Integer,
                             Order, Target, Convergence, Precision, Infinite, Interrupted,
                             Input };
struct Tails {
    double lower, upper;
    void exact(bool full) { lower=full?1:0;upper=1-lower; }
    bool set(double v,bool right=false) {
        if (!(v>=0 && v<=1+1e-10)) return false;
        if (v>1) v=1;
        lower=right ? 1-v : v;
        upper=right ? v : 1-v;
        return true;
    }
};
// Stirling correction after a bounded recurrence to x>=8.
// Internal callers always supply 0.5 <= x <= 10002.
inline double logGamma(double x) {
    double scale=1;
    while (x<8) { scale*=x;x+=1; }
    const double r=1/(x*x);
    double c=1./156.;
    c=c*r-691./360360.;
    c=c*r+1./1188.;
    c=c*r-1./1680.;
    c=c*r+1./1260.;
    c=c*r-1./360.;
    c=c*r+1./12.;
    return (x-.5)*log(x)-x+.91893853320467274178+c/x-(scale==1?0:log(scale));
}
inline double logB(double a,double b) {
    return logGamma(a)+logGamma(b)-logGamma(a+b);
}
inline double guard(double a) {
    return fabs(a)<1e-200 ? copysign(1e-200,a) : a;
}
inline bool validShape(double x) {
    return x>=1 && x<=1000 && x==floor(x);
}
inline bool bernoulli(double x) {return x>=0 && x<=1;}
struct Distribution {
    Law law;
    double a,b,base; // mu,scale / df / df1,df2 / n,p / lambda; cached log normalization
    bool (*stop)();
    Status status;
    bool discrete() const {return law==Law::Binomial || law==Law::Poisson || law==Law::Geometric;}
    bool positive() const {return law==Law::Chi2 || law==Law::Fisher;}
    bool interrupted() {
        if (stop && stop()) {status=Status::Interrupted;return true;}
        return false;
    }
    bool failure(Status s=Status::Convergence) {
        if (status==Status::OK) status=s;
        return false;
    }
    bool init(Law l,double first,double second,bool (*cancel)()=nullptr) {
        law=l;a=first;b=second;base=0;stop=cancel;status=Status::OK;
        if (interrupted()) return false;
        switch(law) {
        case Law::Normal:
            if (!(fabs(a)<=1e6)) return failure(Status::Domain);
            if (!(b>=1e-4 && b<=1e6)) return failure(Status::Spread);
            base=-log(b)-.91893853320467274178;
            return true;
        case Law::Student:
            if (!validShape(a)) return failure(Status::Df);
            base=logB(.5*a,.5);
            return true;
        case Law::Chi2:
            if (!validShape(a)) return failure(Status::Df);
            base=logGamma(.5*a);
            return true;
        case Law::Fisher:
            if (!(validShape(a)&&validShape(b))) return failure(Status::Df);
            base=logB(.5*a,.5*b);
            return true;
        case Law::Binomial:
            if (!(a>=1 && a<=2000 && a==floor(a))) return failure(Status::Count);
            if (!bernoulli(b)) return failure(Status::Success);
            base=logGamma(a+1);
            return true;
        case Law::Poisson:
            if (!(a>=0 && a<=1000)) return failure(Status::Rate);
            return true;
        case Law::Uniform:
            return (isfinite(a)&&isfinite(b)&&fabs(a)<=1e12&&fabs(b)<=1e12&&a<b)||failure(Status::Order);
        case Law::Exponential:
            return (a>=1e-6&&a<=1e6)||failure(Status::Domain);
        case Law::Geometric:
            if(!(a>=1e-6&&a<=1))return failure(Status::Success);
            base=log1p(-a);return true;
        }
        return failure(Status::Domain);
    }
    // Internal Welch-Satterthwaite test path: degrees of freedom are
    // continuous, unlike the integer field in the distribution worksheet.
    bool initStudentReal(double df,bool (*cancel)()=nullptr) {
        law=Law::Student;a=df;b=0;base=0;stop=cancel;status=Status::OK;
        if(interrupted())return false;
        if(!(df>=1&&df<=2000))return failure(Status::Df);
        base=logB(.5*df,.5);return isfinite(base)||failure(Status::Precision);
    }
    // Internal one-way ANOVA: 4 groups of 256 worksheet rows permit 1020
    // denominator df. The public Fisher worksheet's bound remains 1000.
    bool initAnova(unsigned df1,unsigned df2,bool (*cancel)()=nullptr){
        law=Law::Fisher;a=df1;b=df2;base=0;stop=cancel;status=Status::OK;
        if(interrupted())return false;
        if(df1<1||df1>3||df2<1||df2>1020)return failure(Status::Df);
        base=logB(.5*a,.5*b);return isfinite(base)||failure(Status::Precision);
    }
    // Series for the lower gamma; a contracted continued fraction for the
    // upper gamma. Compute the small tail directly whenever possible.
    bool gamma(double k,double x,double lg,Tails &r) {
        if (x==0) {r.exact(false);return true;}
        const double logScale=k*log(x)-x-lg;
        if (x<k+1) {
            double sum=1,term=1;
            for (int j=1;j<=1536;++j) {
                if (!(j&31) && interrupted()) return false;
                term*=x/(k+j);sum+=term;
                if (term<=sum*(4*DBL_EPSILON))
                    return r.set(exp(logScale)*(sum/k)) || failure();
            }
        } else {
            double v=(x-k)+1,c=1e200,d=1/v,h=d;
            for (int j=1;j<=512;++j) {
                if (!(j&31) && interrupted()) return false;
                const double u=j*(k-j);v+=2;
                d=1/guard(v+u*d);c=guard(v+u/c);
                const double f=c*d;
                h*=f;
                if (fabs(f-1)<=8*DBL_EPSILON)
                    return r.set(exp(logScale)*h,true) || failure();
            }
        }
        return failure();
    }
    // Evaluate the rapid side of I_x(A,B); retain the independently formed
    // complement y to avoid cancellation near one.
    bool beta(double A,double B,double x,double y,double lb,Tails &r) {
        if (x<=0 || y<=0) { r.exact(y<=0);return true; }
        const bool flip=x>(A+1)/(A+B+2);
        if (flip) {
            const double t=x;x=y;y=t;
            const double u=A;A=B;B=u;
        }
        const double u=A+B;
        double c=1,d=1/guard(1-x*u/(A+1)),v=d;
        for (int j=1;j<=512;++j) {
            if (!(j&15) && interrupted()) return false;
            const double t=A+2*j;
            double coef=j*(B-j)*x/((t-1)*t);
            c=guard(1+coef/c);d=1/guard(1+coef*d);v*=c*d;
            coef=-(A+j)*(u+j)*x/(t*(t+1));
            c=guard(1+coef/c);d=1/guard(1+coef*d);
            const double delta=c*d;v*=delta;
            if (fabs(delta-1)<=8*DBL_EPSILON) {
                const double value=A*(x>.5?log1p(-y):log(x))+
                                   B*(y>.5?log1p(-x):log(y))-lb;
                return r.set(exp(value)*(v/A),flip) || failure();
            }
        }
        return failure();
    }
    double sole() const {
        if (law==Law::Binomial && (b==0 || b==1)) return b==0 ? 0 : a;
        if (law==Law::Poisson && a==0) return 0;
        if (law==Law::Geometric && a==1) return 1;
        return -1;
    }
    bool normal(double z,Tails &r) {
        if (!gamma(.5,.5*z*z,.57236494292470008707,r)) return false;
        return r.set(.5*r.upper,z>0) || failure();
    }
    bool tails(double x,Tails &r) {
        if(law==Law::Uniform){if(x<=a){r.exact(false);return true;}if(x>=b){r.exact(true);return true;}r.lower=(x-a)/(b-a);r.upper=(b-x)/(b-a);return true;}
        if(law==Law::Exponential){if(x<=0){r.exact(false);return true;}r.lower=-expm1(-a*x);r.upper=exp(-a*x);return true;}
        if(law==Law::Geometric){x=floor(x);if(x<1){r.exact(false);return true;}if(a==1){r.exact(true);return true;}r.lower=-expm1(x*base);r.upper=exp(x*base);return true;}
        if (law==Law::Normal) return normal((x-a)/b,r);
        if (law==Law::Student) {
            const double xx=x*x;
            if (!beta(.5*a,.5,a/(a+xx),xx/(a+xx),base,r)) return false;
            return r.set(.5*r.lower,x>0) || failure();
        }
        if (positive()) {
            if (x<=0) {r.exact(false);return true;}
            if (law==Law::Chi2) return gamma(.5*a,.5*x,base,r);
            const double ax=a*x;
            return beta(.5*a,.5*b,ax/(ax+b),b/(ax+b),base,r);
        }
        x=floor(x);
        const double point=sole();
        if (point>=0) {r.exact(x>=point);return true;}
        if (x<0) {r.exact(false);return true;}
        if (law==Law::Binomial) {
            if (x>=a) {r.exact(true);return true;}
            return beta(a-x,x+1,1-b,b,logB(a-x,x+1),r);
        }
        if (!gamma(x+1,a,logGamma(x+1),r)) return false;
        const double y=r.lower;r.lower=r.upper;r.upper=y;
        return true;
    }
    bool density(double x,double &v) {
        v=0;
        if(law==Law::Uniform){if(x>=a&&x<=b)v=1/(b-a);return isfinite(v)||failure(Status::Precision);}
        if(law==Law::Exponential){if(x>=0)v=a*exp(-a*x);return true;}
        if(law==Law::Geometric){if(x>=1&&x==floor(x))v=a==1?double(x==1):a*exp((x-1)*base);return true;}
        if (x<0 && (positive()||discrete())) return true;
        if (x==0 && positive()) {
            if (a==1) return failure(Status::Infinite);
            if (a==2) v=law==Law::Fisher?1:.5;
            return true;
        }
        const double atom=sole();
        if (atom>=0) {v=x==atom?1:0;return true;}
        if (law==Law::Binomial && x>a) return true;
        double z=0;
        switch(law) {
        case Law::Normal: {
            const double d=(x-a)/b;
            z=base-.5*d*d;
            break;
        }
        case Law::Student:z=-.5*log(a)-base-.5*(a+1)*log1p(x*x/a);break;
        case Law::Chi2:z=(.5*a-1)*log(x)-x*.5-.5*a*.69314718055994530942-base;break;
        case Law::Fisher:z=.5*a*log(a/b)+(.5*a-1)*log(x)-.5*(a+b)*log1p(a*x/b)-base;break;
        case Law::Binomial:z=base-logGamma(x+1)-logGamma(a-x+1)+x*log(b)+(a-x)*log1p(-b);break;
        case Law::Poisson:z=x*log(a)-a-logGamma(x+1);break;
        case Law::Uniform:case Law::Exponential:case Law::Geometric:return failure(Status::Domain);
        }
        v=exp(z);
        return isfinite(v) || failure(Status::Precision);
    }
    struct Sum {
        double s,c;
        void add(double x) {
            double y=x-c;
            double fresh=s+y;c=(fresh-s)-y;s=fresh;
        }
    };
    // Re-evaluate a CDF at a possible discrete quantile boundary. The usual
    // log-beta / log-gamma formulas can lose a few ulps at an exact jump.
    // Accumulate relative weights from a mode, never from a tiny endpoint.
    bool boundary(int k,Tails &r) {
        const bool bin=law==Law::Binomial;
        const int mode=bin?int(floor((a+1)*b)):int(floor(a));
        Sum l{},u{};
        auto add=[&](int j,double t){(j<=k ? l:u).add(t);};
        add(mode,1);
        double w=1;
        for (int j=mode;j>0;--j) {
            if (!(j&63) && interrupted()) return false;
            w*=bin?((1-b)*j/(b*(a-j+1))):j/a;
            add(j-1,w);
            if (!w) break;
        }
        w=1;
        for (int j=mode;j<(bin?int(a):4096);++j) {
            if (!(j&63) && interrupted()) return false;
            w*=bin?(b*(a-j)/((1-b)*(j+1))):a/(j+1);
            add(j+1,w);
            if (!w) break;
        }
        const double scale=l.s+u.s;
        r.lower=l.s/scale;r.upper=u.s/scale;
        return isfinite(r.lower) && isfinite(r.upper);
    }
    bool inverse(double p,double &x) {
        if (!(p>=1e-9 && p<=1-1e-9)) return failure(Status::Target);
        if (sole()>=0) {x=sole();return true;}
        if(law==Law::Uniform){x=a+(b-a)*p;return (isfinite(x)&&x>a&&x<b)||failure(Status::Precision);}
        if(law==Law::Exponential){x=-log1p(-p)/a;return isfinite(x)||failure(Status::Precision);}
        if(law==Law::Geometric){double k=log1p(-p)/base;x=fmax(1.,ceil(k-8*DBL_EPSILON*fabs(k)));Tails r;tails(x,r);if(r.lower<p-8*DBL_EPSILON*p)++x;return x<=1e12||failure(Status::Precision);}
        const double t=p<=.5?p:1-p;
        if (discrete()) {
            int lo=-1,hi=law==Law::Binomial?int(a):4096;
            while (hi-lo>1) {
                if (interrupted()) return false;
                const int mid=(lo+hi)/2;
                Tails r;
                if (!tails(mid,r)) return false;
                double diff=p<=.5?r.lower-t:t-r.upper;
                if (fabs(diff)<=1e-10*t) {
                    if (!boundary(mid,r)) return failure();
                    diff=p<=.5?r.lower-t:t-r.upper;
                }
                if (diff>=-8*DBL_EPSILON*t) hi=mid;else lo=mid;
            }
            x=hi;return true;
        }
        const bool gaussian=law==Law::Normal,student=law==Law::Student;
        if (p==.5 && (gaussian || student)) {x=gaussian?a:0;return true;}
        // Work in standard coordinates for Normal and in log(x) on positive
        // support, including abs(t). Never form a tiny central mass as
        // 0.5 - CDF: evaluate gamma/beta directly, and use the smaller of
        // the central or outer masses. Selection depends on the evaluation
        // point rather than on the target, so signs are monotone in p.
        const auto difference=[&](double m,double &err) {
            Tails r;
            if (gaussian) {
                if (!gamma(.5,.5*m*m,.57236494292470008707,r)) return false;
                if (r.lower<=r.upper) err=(m<0?-.5:.5)*r.lower-(p-.5);
                else err=m<0?.5*r.upper-p:(1-p)-.5*r.upper;
            } else if (student) {
                const double z=exp(m),zz=z*z;
                if (!beta(.5,.5*a,zz/(a+zz),a/(a+zz),base,r)) return false;
                err=r.lower<=r.upper?.5*r.lower-fabs(p-.5):t-.5*r.upper;
            } else {
                if (!tails(exp(m),r)) return false;
                err=r.lower<=r.upper?r.lower-p:(1-p)-r.upper;
            }
            return true;
        };
        // A pure independently rounded Newton result can reverse adjacent
        // representable probabilities. Use Newton only to find a cell on
        // one fixed binary lattice. Verify both cell endpoints against the
        // CDF; finish by deterministic bisection inside that cell. If a
        // proposal misses the cell, a full lattice search is still bounded.
        // 2^-36 separates neighbouring grid CDFs at the tested precision
        // while narrowing the 24/116-wide original bracket by >10^12.
        // This is a search accelerator, not an output quantization. Both scales are
        // exactly representable in binary64, and indices fit in 43 bits.
        constexpr double scale=68719476736., step=1./scale;
        const double lower=gaussian?-12:-58, upper=gaussian?12:58;
        double root=0;
        const auto locate=[&]() {
            double lo=lower,hi=upper,m=0,err;
            if ((gaussian||student)&&t>=.25) {
                m=gaussian?(p-.5)*2.5066282746310005024:
                    log(fabs(p-.5))+.5*log(a)+base;
            } else if (law==Law::Chi2) m=log(a);
            for (int i=0;i<12;++i) {
                if (!(i&3) && interrupted()) return false;
                if (!difference(m,err)) return false;
                if (err>=0) hi=m;else lo=m;
                double slope;
                if (gaussian) slope=exp(-.5*m*m-.91893853320467274178);
                else {
                    const double value=exp(m);
                    const Status was=status;double pdf;
                    const bool ok=density(value,pdf);status=was;
                    slope=ok?value*pdf:0;
                }
                if (slope>0&&isfinite(slope)) {
                    const double correction=err/slope;
                    if (fabs(correction)<=step*.25) break;
                    const double proposal=m-correction;
                    if (proposal>lo&&proposal<hi) {m=proposal;continue;}
                }
                const double mid=(lo+hi)*.5;
                if (mid==lo||mid==hi) break;
                m=mid;
            }
            double low=floor(m*scale),high=low+1,dl,dh;
            if (!difference(low*step,dl)||!difference(high*step,dh)) return false;
            if (dl>=0 && low>lower*scale) {
                high=low;dh=dl;--low;
                if (!difference(low*step,dl)) return false;
            } else if (dh<0 && high<upper*scale) {
                low=high;dl=dh;++high;
                if (!difference(high*step,dh)) return false;
            }
            if (!(dl<0&&dh>=0)) {
                low=lower*scale;high=upper*scale;
                for (int i=0;high-low>1;++i) {
                    if (!(i&3)&&interrupted()) return false;
                    const double k=floor((low+high)*.5);
                    if (!difference(k*step,err)) return false;
                    if (err>=0) high=k;else low=k;
                }
            }
            lo=low*step;hi=high*step;
            for (int i=0;i<66;++i) {
                if (!(i&3) && interrupted()) return false;
                m=(lo+hi)*.5;
                if (m==lo||m==hi) break;
                if (!difference(m,err)) return false;
                if (err>=0) hi=m;else lo=m;
            }
            root=hi;return true;
        };
        const auto finish=[&](double m) {
            x=gaussian?a+b*m:exp(m);
            if (student&&p<.5) x=-x;
            Tails r;
            if (!tails(x,r)) return false;
            if (!(fabs((p<=.5?r.lower:r.upper)-t)<=2e-9*t)) return failure(Status::Precision);
            return !interrupted();
        };
        if (locate()&&finish(root)) return true;
        if (status==Status::Interrupted) return false;
        // A speculative point, or conversion from standard coordinates
        // back into a rounded Normal location, can fail even if the old
        // route succeeded. Retry the full established bracket without
        // inheriting its numerical failure state. Never retry a user stop.
        status=Status::OK;
        double lo=lower,hi=upper;
        for (int i=0;i<66;++i) {
            if (!(i&3)&&interrupted()) return false;
            const double m=(lo+hi)*.5;
            if (m==lo||m==hi) break;
            Tails r;
            if (!(gaussian?normal(m,r):tails(exp(m),r))) return false;
            if (student||p>.5?r.upper<=t:r.lower>=t) hi=m;else lo=m;
        }
        return finish(hi);
    }
    // Guard subtraction in very narrow intervals with an independent local
    // density integral; the direct tails are still used for ordinary ranges.
    bool narrow(double lo,double hi,double &v) {
        const double h=hi-lo;
        double y[9];
        for (int i=0;i<=8;++i)
            if (!density(i==8?hi:lo+h*(i*.125),y[i])) return false;
        double a4=(y[0]+4*y[2]+2*y[4]+4*y[6]+y[8])*h/12;
        double a8=(y[0]+4*(y[1]+y[3]+y[5]+y[7])+2*(y[2]+y[4]+y[6])+y[8])*h/24;
        if (!isfinite(a8) || fabs(a8-a4)>1e-10*a8) return failure(Status::Precision);
        v=a8;return true;
    }
    bool ask(Query q,double x,double y,double &v) {
        if (status!=Status::OK || interrupted()) return false;
        if (q==Query::Inverse) return inverse(x,v);
        const bool range=q==Query::Range,right=q==Query::Right,densityOnly=q==Query::Density;
        if (!(fabs(x)<=1e12 && (!range || fabs(y)<=1e12))) return failure(Status::Domain);
        if (range && x>y) return failure(Status::Order);
        if(law==Law::Uniform||law==Law::Exponential||law==Law::Geometric){
            const bool geo=law==Law::Geometric;
            if(geo&&(x!=floor(x)||(range&&y!=floor(y))))return failure(Status::Integer);
            const double min=geo?1:law==Law::Exponential?0:a;
            if(densityOnly){if(!density(x,v))return false;if(v==0&&x>=min&&(law!=Law::Uniform||x<=b)&&!(geo&&a==1&&x!=1))return failure(Status::Precision);return true;}
            if(range){if(y<min||(!geo&&(x==y||y==min))||(law==Law::Uniform&&x>=b)){v=0;return true;}double lo=fmax(x,min),hi=law==Law::Uniform?fmin(y,b):y;
                if(law==Law::Uniform){v=fmax(0.,hi-lo)/(b-a);return true;}
                if(geo&&a==1){v=double(lo<=1&&hi>=1);return true;}
                const double rate=geo?-base:a;const double start=geo?lo-1:lo;const double width=geo?hi-lo+1:hi-lo;
                v=exp(-rate*start)*(-expm1(-rate*width));return v>0||failure(Status::Precision);
            }
            Tails t{};if(!tails(x-(geo&&right),t))return false;v=right?t.upper:t.lower;
            if(!v&&((law==Law::Exponential&&right&&x>0)||(geo&&right&&a<1&&x>1)))return failure(Status::Precision);
            return true;
        }
        const bool mass=discrete();
        if (mass && (fabs(x)>10000 || x!=floor(x) ||
           (range && (fabs(y)>10000 || y!=floor(y))))) return failure(Status::Integer);
        const double atom=sole();
        if (atom>=0) {
            v=double(densityOnly ? x==atom : range ? x<=atom && y>=atom :
                     right ? atom>=x : atom<=x);
            return true;
        }
        if ((mass || positive()) &&
            (densityOnly ? x<0 : range ? y<0 : !right && x<0)) {v=0;return true;}
        if (positive() && (range ? y<=0 : !densityOnly && !right && x==0)) {v=0;return true;}
        if (law==Law::Binomial && x>a) {v=right||range||densityOnly?0:1;return true;}
        if (densityOnly || (range && mass && x==y)) {
            if (!density(x,v)) return false;
            if (x==0 && positive() && a>2) return true;
        } else if (range) {
            if (x==y) {v=0;return true;}
            Tails l,r;
            if (!tails(x-mass,l) || !tails(y,r)) return false;
            const bool left=r.lower<=l.upper;
            const double outer=left?r.lower:l.upper;
            v=outer-(left?l.lower:r.upper);
            if (!mass && outer>0 && v<1e-5*outer && !narrow(x,y,v)) return false;
        } else {
            Tails t;
            if (!tails(x-(mass&&right),t)) return false;
            v=right?t.upper:t.lower;
        }
        if (!(v>=1e-290 && isfinite(v))) return failure(Status::Precision);
        if (!densityOnly && v>1) {
            if (v>1+1e-10) return failure(Status::Precision);
            v=1;
        }
        return !interrupted();
    }
};
} // namespace chance
