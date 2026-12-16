#pragma once
#include "EquationMath.h"

namespace study {

// Numerical search, not a symbolic proof of how many roots exist. All probe
// points stay inside the chosen interval. A sign flip alone may be a pole.
inline bool intervalOK(double lo,double hi,double x) {
    return isfinite(x) && lo>=-1e8 && hi<=1e8 && lo<=x && x<=hi &&
           hi-lo>=1e-10*(1+fabs(lo)+fabs(hi));
}
inline double radius(double x,double length) {
    return fmin(length/8,1e-5*(1+fabs(x)));
}
// Discard identities, zero plateaus, holes and spurious sign changes. For a
// nonzero residual insist on opposite signs and a local decrease on BOTH
// sides. The seed iteration can find isolated exact contacts but never turns
// a small local minimum into a success.
template<class Eval> inline void consider(Eval &f,double lo,double hi,Answers &out,
                                         double x,double err) {
    // exp(x)-1 can round to zero for several representable x near 0.
    // Prefer a neighbouring integer only if the original program itself
    // accepts that point as zero, never just because the value is small.
    const double z=round(x);
    double exact;
    if (x!=z && fabs(x-z)<=32*DBL_EPSILON*(1+fabs(x)) && z>=lo && z<=hi &&
        f(0,z,0,exact) && exact==0) { x=z;err=0; }
    const double h=radius(x,hi-lo);
    double a=0,b=0;
    const bool l=x>lo && f(0,fmax(lo,x-h),0,a);
    const bool r=x<hi && f(0,fmin(hi,x+h),0,b);
    if (!(l||r) || (l && a==0) || (r && b==0)) return;
    if (err && (!(l && r) || equalSign(a,b) || err>1e-7*fmin(fabs(a),fabs(b)))) return;
    int pos=0;
    for (;pos<out.n;++pos) {
        if (fabs(x-out.x[pos])<=1e-9*(1+fabs(x))) {
            if (err<out.error[pos]) { out.x[pos]=x; out.error[pos]=err; }
            return;
        }
        if (x<out.x[pos]) break;
    }
    if (!out.append(x,err)) { out.limited=true;return; }
    for (int k=out.n-1;k>pos;--k) {
        out.x[k]=out.x[k-1];
        out.error[k]=out.error[k-1];
    }
    out.x[pos]=x==0?0:x;out.error[pos]=err;
}

template<class Eval,class Stop> Issue searchX(Eval &f,double lo,double hi,double seed,
                                             Answers &out,Stop stop) {
    out.reset();
    if (!intervalOK(lo,hi,seed)) return Issue::Interval;
    double x=seed;
    for (int n=0;n<64;++n) {
        if (stop()) return Issue::Stopped;
        double a=0,b=0,value;
        if (!f(0,x,0,value)) break;
        if (value==0) { consider(f,lo,hi,out,x,0);break; }
        const double h=radius(x,hi-lo);
        double l=fmax(lo,x-h),r=fmin(hi,x+h);
        if (!f(0,l,0,a) || !f(0,r,0,b) || a==b) break;
        double next=x-value*(r-l)/(b-a);
        if (!(next>=lo && next<=hi) || next==x) break;
        // Crossing is probed independently to retain a useful initial guess
        // even when multiple roots would lie in one coarse grid interval.
        if (fabs(next-x)<1e-10*(1+fabs(x))) consider(f,lo,hi,out,x,fabs(value));
        x=next;
    }
    double left=lo,yl=0;
    bool valid=false;
    constexpr int bins=80;
    for (int j=0;j<=bins;++j) {
        if (stop()) return Issue::Stopped;
        const double right=(j==bins) ? hi : lo+(hi-lo)*j/bins;
        double yr=0;
        const bool ok=f(0,right,0,yr);
        if (ok && yr==0) consider(f,lo,hi,out,right,0);
        else if (ok && valid && yl!=0 && !equalSign(yl,yr)) {
            double l=left,r=right;
            double best=fabs(yr)<fabs(yl)?right:left;
            double err=fmin(fabs(yl),fabs(yr));
            bool hole=false;
            for (int k=0;k<80;++k) {
                if (!(k&3) && stop()) return Issue::Stopped;
                const double m=l+(r-l)*0.5;
                if (m==l || m==r) break;
                double y;
                if (!f(0,m,0,y)) {hole=true;break;}
                if (fabs(y)<err) { best=m;err=fabs(y); }
                if (y==0) break;
                if (equalSign(y,yl)) l=m;else r=m;
            }
            if (!hole) consider(f,lo,hi,out,best,err);
        }
        valid=ok;left=right;yl=yr;
        if (out.limited) break;
    }
    return out.n ? Issue::OK : Issue::NoRoot;
}

struct Slope {
    double a,b,z;
    double norm() const { return fmax(fabs(a),fabs(b)); }
    void scale(double r) { a/=r; b/=r; z/=r; }
};
// Check the more informative finite difference in each row independently.
template<class Eval> bool slopes(Eval &f,int i,double lo,double hi,double x,double y,
                                 Slope &s,bool &near) {
    if (!f(i,x,y,s.z)) return false;
    const double hx=radius(x,hi-lo),hy=radius(y,hi-lo);
    const double xl=fmax(lo,x-hx),xr=fmin(hi,x+hx);
    const double yl=fmax(lo,y-hy),yr=fmin(hi,y+hy);
    double a,b,c,d;
    if (!f(i,xl,y,a)||!f(i,xr,y,b)||!f(i,x,yl,c)||!f(i,x,yr,d)) return false;
    s.a=(b-a)/(xr-xl); s.b=(d-c)/(yr-yl);
    if (!(isfinite(s.a) && isfinite(s.b))) return false;
    if (fabs(s.b)>fabs(s.a)) {a=c;b=d;}
    near=s.z==0 || (!equalSign(a,b) && fabs(s.z)<=1e-7*fmin(fabs(a),fabs(b)));
    return true;
}
// Damped Newton with row-scaled Jacobian, bounded line search and one answer
// pair. Labels x,y on the results sheet identify components, not two roots.
template<class Eval,class Stop> Issue searchPair(Eval &f,double lo,double hi,double x,double y,
                                                Answers &out,Stop stop) {
    out.reset();
    if (!intervalOK(lo,hi,x)||!intervalOK(lo,hi,y)) return Issue::Interval;
    for (int n=0;n<28;++n) {
        if (stop()) return Issue::Stopped;
        bool a,b;
        Slope p,q;
        if (!slopes(f,0,lo,hi,x,y,p,a) || !slopes(f,1,lo,hi,x,y,q,b)) return Issue::Unstable;
        const double u=p.norm(),v=q.norm(),err=fmax(fabs(p.z),fabs(q.z));
        if (u==0 || v==0) return Issue::Rank;
        p.scale(u);q.scale(v);
        const double det=p.a*q.b-p.b*q.a;
        if (fabs(det)<=1e-9) return Issue::Rank;
        const double dx=(p.b*q.z-q.b*p.z)/det;
        const double dy=(q.a*p.z-p.a*q.z)/det;
        if (!isfinite(dx) || !isfinite(dy)) return Issue::Unstable;
        if (a && b && fabs(dx)<1e-11*(1+fabs(x)) && fabs(dy)<1e-11*(1+fabs(y))) {
            return out.append(x,err)&&out.append(y,err) ? Issue::OK : Issue::Unstable;
        }
        double step=1;
        bool accepted=false;
        for (int k=0;k<12;++k,step*=0.5) {
            if (!(k&3) && stop()) return Issue::Stopped;
            double nx=x+step*dx,ny=y+step*dy,va,vb;
            if (nx<lo || nx>hi || ny<lo || ny>hi) continue;
            if (!f(0,nx,ny,va) || !f(1,nx,ny,vb)) continue;
            if (fmax(fabs(va)/u,fabs(vb)/v)<fmax(fabs(p.z),fabs(q.z))) {
                accepted=true;x=nx;y=ny;break;
            }
        }
        if (!accepted) return Issue::NoRoot;
    }
    return Issue::NoRoot;
}
} // namespace study
