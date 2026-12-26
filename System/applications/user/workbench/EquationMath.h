#pragma once
#include <float.h>
#include <math.h>
#include <stdint.h>

namespace study {

// A deliberately bounded numeric companion to Calc, never a replacement for
// exact solve(). Polynomials: distinct real roots, and a conjugate pair for
// quadratics. Coefficients are descending. Linear systems: augmented rows.
enum class Issue : uint8_t { OK, Number, Lead, Scale, Sensitive, Rank, NoReal, NoRoot,
    Parse, Interval, Stopped, TooLong, NoDraft, Unstable, Empty };

struct Answers {
    double x[6],im[6],error[6];
    uint8_t n;
    bool limited;
    void reset() { n=0;limited=false; }
    bool append(double t,double e,double imaginary=0) {
        if (!isfinite(t) || !isfinite(e) || !isfinite(imaginary) || n>=6) return false;
        x[n]=t==0 ? 0 : t;im[n]=imaginary;error[n++]=e;
        return true;
    }
};
struct EquationWork {
    double a[4][5]; // augmented matrix, or polynomial scratch
    double c[7];
    double points[8]; // derivative roots plus zero and a bound
};
inline bool equalSign(double a,double b) { return (a<0)==(b<0); }
inline bool sensible(double x) {
    return isfinite(x) && (x==0 || (fabs(x)>=1e-12 && fabs(x)<=1e12));
}
inline double horner(const double *a,int n,double x,double &scale) {
    double y=a[0];scale=fabs(y);
    for (int i=1;i<=n;++i) {
        y=y*x+a[i];
        scale=scale*fabs(x)+fabs(a[i]);
    }
    return y;
}
// An exactly representable integer witness can certify a stationary zero.
// Near misses are not rounded to a root. Refer the sensitive case to Calc.
inline bool wholeZero(const double *a,int n,double x,bool slope=false) {
    if (fabs(x)>1e6 || x!=floor(x)) return false;
    double y=0;
    for (int i=0;i<=n-int(slope);++i) {
        if (a[i]!=floor(a[i])) return false;
        y*=x;
        if (fabs(y)>2251799813685248.) return false;
        y+=a[i]*(slope?n-i:1);
        if (fabs(y)>2251799813685248.) return false;
    }
    return y==0;
}
inline Issue quadratic(const double *c,bool final,Answers &out) {
    out.reset();
    const double a=c[0],b=c[1],d=c[2],ac=4.*a*d,bb=b*b;
    const double delta=bb-ac;
    if (fabs(delta)<=64*DBL_EPSILON*(bb+fabs(ac))) {
        if (delta!=0 || (bb && (bb>2251799813685248. || a!=floor(a) || b!=floor(b) || d!=floor(d))))
            return Issue::Sensitive;
        double scale;
        double x=-b/(2*a);
        if (!out.append(x,fabs(horner(c,2,x,scale)))) return Issue::Unstable;
        return Issue::OK;
    }
    if (delta<0) {
        if (!final) return Issue::OK;
        const double u=-b/(2*a), v=sqrt(-delta)/(2*fabs(a));
        const double err=hypot((a*u+b)*u+d-a*v*v,(2*a*u+b)*v);
        return out.append(u,err,v) && out.append(u,err,-v) ? Issue::OK : Issue::Unstable;
    }
    // Use the larger numerator, recover the other root from the product.
    const double q=-0.5*(b+copysign(sqrt(delta),b));
    double first=q/a, second=d/q, scale;
    if (second<first) { double t=first;first=second;second=t; }
    if (!out.append(first,fabs(horner(c,2,first,scale))) ||
        !out.append(second,fabs(horner(c,2,second,scale)))) return Issue::Unstable;
    return Issue::OK;
}

template <typename Stop> inline Issue polynomial(const double *raw,int degree,
                                                 EquationWork &w,Answers &out,Stop stop) {
    out.reset();
    if (!raw || degree<2 || degree>6 || raw[0]==0) return Issue::Lead;
    double hi=0,lo=DBL_MAX;
    for (int i=0;i<=degree;++i) {
        if (!sensible(raw[i])) return Issue::Scale;
        if (raw[i]!=0) { hi=fmax(hi,fabs(raw[i]));lo=fmin(lo,fabs(raw[i])); }
    }
    if (hi/lo>1e10) return Issue::Scale;
    // Iterative derivative ladder: no recursive calls on the UI stack.
    for (int n=2;n<=degree;++n) {
        if (stop()) return Issue::Stopped;
        double *a=w.c;
        for (int i=0;i<=n;++i) {
            a[i]=raw[i];
            for (int j=degree;j>n;--j) a[i]*=j-i;
        }
        if (n==2) {
            const Issue q=quadratic(a,n==degree,out);
            if (q!=Issue::OK) return q;
            continue;
        }
        double limit=1.;
        for (int i=1;i<=n;++i) limit=fmax(limit,1.+fabs(a[i]/a[0]));
        // A generous Cauchy bound, with a separate cut at zero to keep
        // exact trailing zero coefficients out of bisection.
        limit*=2;
        int count=0;
        for (int j=0;j<out.n;++j) if (fabs(out.x[j])<limit) w.points[count++]=out.x[j];
        if (a[n]==0) {
            int k=0;
            while (k<count && w.points[k]<0) ++k;
            if (k==count || w.points[k]!=0) {
                for (int j=count;j>k;--j) w.points[j]=w.points[j-1];
                w.points[k]=0;++count;
            }
        }
        w.points[count++]=limit;
        out.reset();
        double left=-limit,scale;
        double yl=horner(a,n,left,scale);
        for (int j=0;j<count;++j) {
            double right=w.points[j], yr=horner(a,n,right,scale);
            if (!isfinite(yr) || !isfinite(scale) || !(right>left)) return Issue::Sensitive;
            if (fabs(yr)<=128.*DBL_EPSILON*scale) {
                // x=0 with zero constant is exact for non-integral
                // coefficients as well. All other contacts require proof.
                double z=round(right);
                if (!(right==0 && a[n]==0) &&
                    !(fabs(z-right)<=1e-6*(1+fabs(z)) &&
                      wholeZero(a,n,z) && wholeZero(a,n,z,true)))
                    return Issue::Sensitive;
                if (!out.append(z,0)) return Issue::Sensitive;
                yr=0;
            } else if (yl!=0 && !equalSign(yl,yr)) {
                double l=left,r=right;
                double best=fabs(yl)<fabs(yr) ? left : right;
                double err=fmin(fabs(yl),fabs(yr));
                for (int k=0;k<160;++k) {
                    if (!(k&15) && stop()) return Issue::Stopped;
                    const double x=l+0.5*(r-l);
                    if (l==x || r==x) break;
                    const double y=horner(a,n,x,scale);
                    if (fabs(y)<err) { best=x;err=fabs(y); }
                    if (y==0) break;
                    if (equalSign(yl,y)) l=x;else r=x;
                }
                const double z=round(best);
                if (z>left && z<right && fabs(z-best)<1e-7 && wholeZero(a,n,z)) {
                    best=z;err=0;
                }
                horner(a,n,best,scale);
                if (err>256.*DBL_EPSILON*scale || !out.append(best,err))
                    return Issue::Sensitive;
            }
            left=right;yl=yr;
        }
        if (out.n>n) return Issue::Sensitive;
    }
    return out.n ? Issue::OK : Issue::NoReal;
}

// Independently substitute the values that will be shown and transferred,
// using compensated summation and the product's low word. This is a
// componentwise backward residual of the parsed binary64 coefficients,
// not a forward-error (conditioning) certificate or an exact symbolic proof.
struct LineCheck {
    double lhs,rhs,residual,scale,relative;
    bool zeroScale;
};
struct CheckSum {
    double value=0,extra=0;
    void add(double v) {
        const double t=value+v;
        extra+=(fabs(value)>=fabs(v))?(value-t)+v:(v-t)+value;
        value=t;
    }
    double result() const {return value+extra;}
};
inline double lineProductError(double a,double b,double p) {
    constexpr double split=134217729.;
    const double as=split*a,bs=split*b;
    const double ah=as-(as-a),bh=bs-(bs-b),al=a-ah,bl=b-bh;
    return al*bl-(((p-ah*bh)-al*bh)-ah*bl);
}
inline bool checkLine(const double *a,const double *x,unsigned n,LineCheck &c) {
    if(n<2||n>4||!a||!x||!sensible(a[n]))return false;
    CheckSum lhs,res,scale;
    c.rhs=a[n];
    res.add(-c.rhs);scale.add(fabs(c.rhs));
    for(unsigned j=0;j<n;++j) {
        // Explicit domain of the product splitting: all coefficient
        // magnitudes are bounded by sensible(). Reject extremely tiny
        // or huge nonzero solution magnitudes rather than claim precision.
        if(!sensible(a[j])||!isfinite(x[j])||
           (x[j]&&(fabs(x[j])<1e-100||fabs(x[j])>1e100)))return false;
        const double p=a[j]*x[j],lo=lineProductError(a[j],x[j],p);
        if(!isfinite(p)||!isfinite(lo)||(!p&&a[j]&&x[j]))return false;
        lhs.add(p);lhs.add(lo);res.add(p);res.add(lo);
        scale.add(fabs(p));
    }
    c.lhs=lhs.result();c.residual=res.result();c.scale=scale.result();
    c.zeroScale=c.scale==0;
    c.relative=c.zeroScale?0:fabs(c.residual)/c.scale;
    return isfinite(c.lhs)&&isfinite(c.residual)&&isfinite(c.scale)&&
           isfinite(c.relative)&&(!c.zeroScale||c.residual==0);
}

inline Issue linear(const double raw[4][5],int n,EquationWork &w,Answers &out) {
    out.reset();
    if (n<2 || n>4) return Issue::Number;
    auto &a=w.a;
    for (int i=0;i<n;++i) {
        double m=0;
        for (int j=0;j<=n;++j) {
            if (!sensible(raw[i][j])) return Issue::Scale;
            if (j<n) m=fmax(m,fabs(raw[i][j]));
        }
        if (m==0) return Issue::Rank;
        for (int j=0;j<=n;++j) a[i][j]=raw[i][j]/m;
    }
    for (int k=0;k<n;++k) {
        int p=k;
        for (int i=k+1;i<n;++i) if (fabs(a[i][k])>fabs(a[p][k])) p=i;
        if (fabs(a[p][k])<=1e-11) return Issue::Rank;
        if (p!=k) for (int j=k;j<=n;++j) {
            const double t=a[p][j];a[p][j]=a[k][j];a[k][j]=t;
        }
        for (int i=k+1;i<n;++i) {
            const double ratio=a[i][k]/a[k][k];
            for (int j=k+1;j<=n;++j) a[i][j]-=ratio*a[k][j];
        }
    }
    for (int i=n-1;i>=0;--i) {
        double v=a[i][n];
        for (int j=i+1;j<n;++j) v-=a[i][j]*out.x[j];
        out.x[i]=v/a[i][i];out.im[i]=0;
        if (!isfinite(out.x[i])) return Issue::Unstable;
    }
    // If rounded integer coordinates satisfy every row exactly in binary64,
    // retain that witness. A nonintegral coefficient may multiply an exact
    // zero. Never discard a small coordinate based on magnitude alone.
    bool certified=true;
    double largest=0;
    for (int i=0;i<n;++i) {
        double y=raw[i][n];
        if (y!=floor(y)) certified=false;
        largest=fmax(largest,fabs(out.x[i]));
        for (int j=0;j<n;++j) {
            double r=round(out.x[j]);
            if (r && raw[i][j]!=floor(raw[i][j])) certified=false;
            double t=raw[i][j]*r;
            y-=t;
            if (fabs(t)>2251799813685248. || fabs(y)>2251799813685248.) certified=false;
        }
        if (y!=0) certified=false;
    }
    if (certified) for (int i=0;i<n;++i) out.x[i]=round(out.x[i])+0.;
    double maxError=0;
    for (int i=0;i<n;++i) {
        double y=-raw[i][n], scale=fabs(y);
        for (int j=0;j<n;++j) {
            const double q=raw[i][j]*out.x[j];
            y+=q;scale+=fabs(raw[i][j])*largest; // row-wise norm, including zero RHS
        }
        if (!isfinite(y) || fabs(y)>1e-10*scale) return Issue::Unstable;
        maxError=fmax(maxError,fabs(y));
    }
    for (int i=0;i<n;++i) out.error[i]=maxError;
    out.n=n;
    return Issue::OK;
}
} // namespace study
