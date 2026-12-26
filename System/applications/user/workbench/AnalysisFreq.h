#pragma once
#include <math.h>

// Real-coefficient classroom transfer functions; all coefficients are in
// ascending powers of s. No CAS, heap, complex-library dependency or I/O.
namespace study { namespace sys {
struct Model { double b[4],a[4]; };
struct Cx { double r,i; };
inline int order(const double (&p)[4]) {
    for (int i=3;i>=0;--i) if (p[i]!=0.) return i;
    return -1;
}
inline bool normalize(const Model &m,Model &n) {
    const int d=order(m.a),k=order(m.b);
    if (d<0 || k>d) return false;
    double scale=0.;
    for (int i=0;i<4;++i) {
        if (!isfinite(m.a[i]) || !isfinite(m.b[i])) return false;
        scale=fmax(scale,fmax(fabs(m.a[i]),fabs(m.b[i])));
    }
    if (!(scale>0.)) return false;
    for (int i=0;i<4;++i) {
        n.a[i]=m.a[i]/scale;n.b[i]=m.b[i]/scale;
        // Dynamic-range boundary prevents underflow in the squared-coefficient
        // crossing polynomial (and unstable data entry with vanishing terms).
        if ((m.a[i] && fabs(n.a[i])<1e-24) || (m.b[i] && fabs(n.b[i])<1e-24)) return false;
    }
    return true;
}
inline bool valid(const Model &m) { Model n;return normalize(m,n); }
inline double magnitude(Cx z) {
    const double x=fmax(fabs(z.r),fabs(z.i)), y=fmin(fabs(z.r),fabs(z.i));
    if (!x) return 0.;
    const double q=y/x;return x*sqrt(1+q*q);
}
namespace detail {
inline Cx eval(const double (&p)[4],int d,double w,double &bound) {
    // Divide both polynomials by w^d for w>1 to avoid overflow.
    Cx z={0,0};bound=0.;
    if (w<=1.) {
        for(int j=d;j>=0;--j) {
            const double r=p[j]-z.i*w;z.i=z.r*w;z.r=r;
            bound=bound*w+fabs(p[j]);
        }
    } else {
        const double v=1./w;
        // Evaluate sum p[j]*(i*w)^(j-d), then multiply by i^d.
        for (int j=0;j<=d;++j) {
            const double r=p[j]+z.i*v;z.i=-z.r*v;z.r=r;
            bound=bound*v+fabs(p[j]);
        }
        switch (d&3) {case 1:z={-z.i,z.r};break;case 2:z={-z.r,-z.i};break;case 3:z={z.i,-z.r};break;}
    }
    return z;
}
inline bool freqNorm(const Model &m,double w,Cx &out) {
    if (!isfinite(w)||w<0.||w>1e12) return false;
    const int d=order(m.a);double na,nb;
    const Cx a=eval(m.a,d,w,na),b=eval(m.b,d,w,nb);
    const double s=fmax(fabs(a.r),fabs(a.i));
    // A canceled/near-singular denominator is not a finite measurement.
    if (!(s>1e-13*na && s>0.)) return false;
    const double ar=a.r/s,ai=a.i/s,br=b.r/s,bi=b.i/s,q=ar*ar+ai*ai;
    out={(br*ar+bi*ai)/q,(bi*ar-br*ai)/q};
    return isfinite(out.r)&&isfinite(out.i);
}
} // detail
inline bool freq(const Model &m,double w,Cx &out) { Model n;return normalize(m,n)&&detail::freqNorm(n,w,out); }

constexpr double marginMinW=1e-6,marginMaxW=1e6;
struct Cross { double w,margin; };
struct CrossSet {
    int count; Cross cross[3]; bool continuum,uncertain;
};
struct Margin { CrossSet gainCross,phaseCross; bool complete; };
namespace detail {
struct Poly {double c[4];int d;};
struct Roots {double x[3];int count;bool continuum,uncertain,bounded;};
inline void trim(Poly &p) {while(p.d>=0 && !p.c[p.d]) --p.d;}
inline double evalPoly(const Poly &p,double x,double &scale) {
    double y=0;scale=0;
    for(int i=p.d;i>=0;--i) {y=y*x+p.c[i];scale=scale*x+fabs(p.c[i]);}
    return y;
}
inline int sign(double v) { return v<0?-1:v>0?1:0; }
inline void addRoot(Roots &r,double x) {
    if (r.count && fabs(x-r.x[r.count-1])<=1e-9*fmax(x,r.x[r.count-1])) {
        r.uncertain=true;return;
    }
    if (r.count<3) r.x[r.count++]=x;else r.uncertain=true;
}
inline bool sameSign(const Poly &p) {
    int s=0;for (int i=0;i<=p.d;++i) if (p.c[i]) {if(s && sign(p.c[i])!=s)return false;s=sign(p.c[i]);}return true;
}
inline bool exteriorAbsent(const Poly &p,double lo,double hi) {
    if (p.d<=0||sameSign(p)) return true;
    int k=0;while(!p.c[k]) ++k;
    double slow=0,shigh=0,pl=lo,ph=1/hi;
    // Sufficient root-free exterior test. Contrary-sign terms only.
    for(int i=k+1;i<=p.d;++i,pl*=lo) if(sign(p.c[i])!=sign(p.c[k])) slow+=fabs(p.c[i])*pl;
    for(int i=p.d-1;i>=k;--i,ph/=hi) if(sign(p.c[i])!=sign(p.c[p.d])) shigh+=fabs(p.c[i])*ph;
    return slow<fabs(p.c[k])*(1-1e-12) && shigh<fabs(p.c[p.d])*(1-1e-12);
}
// Isolate positive real roots by the critical points of the polynomial.
// Monotonic brackets admit a sign change or a stationary tangent; a near
// tangency is recorded as uncertain rather than a proof that two roots do
// (or don't) exist. Bound bisection and polynomial degree explicitly.
inline Roots roots(Poly p,double lo,double hi) {
    Roots out={};trim(p);
    if (p.d<0) {out.continuum=true;return out;}
    // Remove exact roots at zero: finite positive frequencies only.
    while(p.d>0 && !p.c[0]) {for(int j=0;j<p.d;++j)p.c[j]=p.c[j+1];p.c[p.d--]=0.;}
    out.bounded=exteriorAbsent(p,lo,hi);
    if (p.d==0 || sameSign(p)) return out;
    double end[4]={lo,hi,hi,hi};int ne=2;
    if (p.d>1) {
        Poly q={{p.c[1],2*p.c[2],3*p.c[3],0},p.d-1};
        Roots crit=roots(q,lo,hi);
        out.uncertain=crit.uncertain;
        ne=1;
        for(int j=0;j<crit.count;++j) if(crit.x[j]>lo && crit.x[j]<hi) end[ne++]=crit.x[j];
        end[ne++]=hi;
    }
    double value[4];bool near[4];
    for(int j=0;j<ne;++j) {
        double scale;value[j]=evalPoly(p,end[j],scale);
        near[j]=fabs(value[j])<=1e-12*scale;
    }
    for(int j=0;j<ne;++j) {
        if (near[j]) {
            addRoot(out,end[j]);
            // Even an exact machine-zero at a stationary point can mask two
            // close roots; cannot call it a reliable transverse crossing.
            out.uncertain=true;
        }
        if (j==ne-1 || near[j] || near[j+1] || sign(value[j])==sign(value[j+1])) continue;
        double a=end[j],b=end[j+1];const int sa=sign(value[j]);
        for(int n=0;n<128;++n) {
            // Geometric midpoint on the first iterations avoids losing
            // extreme roots in a 24-decade w^2 interval.
            const double x=b/a>4 ? sqrt(a*b) : a+(b-a)*.5;
            double scale;const double y=evalPoly(p,x,scale);
            if (!y) {a=b=x;break;}
            if(sign(y)==sa)a=x;else b=x;
            if(b-a<=2e-13*b) break;
        }
        addRoot(out,a+(b-a)*.5);
    }
    return out;
}
inline void normSquared(const double (&p)[4],double (&r)[4]) {
    r[0]=p[0]*p[0];r[1]=p[1]*p[1]-2*p[0]*p[2];
    r[2]=p[2]*p[2]-2*p[1]*p[3];r[3]=p[3]*p[3];
}
inline bool axisPole(const Model &m) {
    // Detect origin and positive-frequency imaginary-axis denominator roots,
    // including a near-cancellation. Do not infer closed-loop stability.
    if (!m.a[0]) return true;
    if (!m.a[2]) return false;
    const double x=m.a[0]/m.a[2];
    if (!(x>0)) return false;
    const double q=m.a[3]*x;
    return fabs(m.a[1]-q)<=1e-12*(fabs(m.a[1])+fabs(q));
}
inline void copyCross(CrossSet &c,double w,double margin) {
    if(c.count<3)c.cross[c.count++]={w,margin};else c.uncertain=true;
}
} // detail
inline Margin margins(const Model &m) {
    using namespace detail;
    Margin out={};Model n;
    if (!normalize(m,n)) {out.gainCross.uncertain=out.phaseCross.uncertain=true;return out;}
    const double lo=marginMinW*marginMinW,hi=marginMaxW*marginMaxW;
    double a[4],b[4];normSquared(n.a,a);normSquared(n.b,b);
    Poly gain={{b[0]-a[0],b[1]-a[1],b[2]-a[2],b[3]-a[3]},3};
    // Im(B(jw)*conj(A(jw)))/w, x=w^2. Real part checked below.
    Poly phase={{n.b[1]*n.a[0]-n.b[0]*n.a[1],
      -n.b[1]*n.a[2]-n.b[3]*n.a[0]+n.b[0]*n.a[3]+n.b[2]*n.a[1],
       n.b[3]*n.a[2]-n.b[2]*n.a[3],0},2};
    const Roots gr=roots(gain,lo,hi),pr=roots(phase,lo,hi);
    bool gainRoundoff=false,phaseRoundoff=false;
    const double gs[]={
      b[0]+a[0],
      n.b[1]*n.b[1]+2*fabs(n.b[0]*n.b[2])+n.a[1]*n.a[1]+2*fabs(n.a[0]*n.a[2]),
      n.b[2]*n.b[2]+2*fabs(n.b[1]*n.b[3])+n.a[2]*n.a[2]+2*fabs(n.a[1]*n.a[3]),
      b[3]+a[3]};
    const double ps[]={
      fabs(n.b[1]*n.a[0])+fabs(n.b[0]*n.a[1]),
      fabs(n.b[1]*n.a[2])+fabs(n.b[3]*n.a[0])+fabs(n.b[0]*n.a[3])+fabs(n.b[2]*n.a[1]),
      fabs(n.b[3]*n.a[2])+fabs(n.b[2]*n.a[3])};
    for(int j=0;j<4;++j) if(gain.c[j]!=0. && fabs(gain.c[j])<1e-11*gs[j]) gainRoundoff=true;
    for(int j=0;j<3;++j) if(phase.c[j]!=0. && fabs(phase.c[j])<1e-11*ps[j]) phaseRoundoff=true;
    out.gainCross.continuum=gr.continuum;
    out.phaseCross.continuum=pr.continuum;
    // Im(H) identically zero does not imply a negative-real-axis crossing.
    // A polynomial with nonnegative coefficients proves that B*conj(A)
    // has nonnegative real part on every positive x. This covers H=0,
    // positive constants and exactly canceled positive models.
    bool realNeverNegative=false;
    if(pr.continuum) {
        const double r[]={n.b[0]*n.a[0],
          -n.b[0]*n.a[2]-n.b[2]*n.a[0]+n.b[1]*n.a[1],
          n.b[2]*n.a[2]-n.b[1]*n.a[3]-n.b[3]*n.a[1],
          n.b[3]*n.a[3]};
        realNeverNegative=true;
        for(int j=0;j<4;++j) if(r[j]<0.) realNeverNegative=false;
        if(realNeverNegative) out.phaseCross.continuum=false;
    }
    out.gainCross.uncertain=gr.uncertain||!gr.bounded||gainRoundoff;
    out.phaseCross.uncertain=pr.uncertain||(!pr.bounded&&!realNeverNegative)||phaseRoundoff;
    const double radToDeg=57.2957795130823208768;
    for(int j=0;j<gr.count;++j) {
        const double w=sqrt(gr.x[j]);Cx v;
        if(!freqNorm(n,w,v) || fabs(magnitude(v)-1)>2e-7) {out.gainCross.uncertain=true;continue;}
        const double phaseDeg=atan2(v.i,v.r)*radToDeg;
        // Signed shortest angle from -180 deg, not an unwrapped phase or
        // a statement of Nyquist stability for complex/multi-cross systems.
        double pm=phaseDeg+180.;if(pm>180.)pm-=360.;
        copyCross(out.gainCross,w,pm);
    }
    for(int j=0;j<pr.count;++j) {
        const double w=sqrt(pr.x[j]);Cx v;
        if(!freqNorm(n,w,v)) {out.phaseCross.uncertain=true;continue;}
        if(!(v.r<0)) continue;
        double nb;
        const Cx bv=eval(n.b,order(n.a),w,nb);
        if(magnitude(bv)<=1e-12*nb) {out.phaseCross.uncertain=true;continue;}
        if(fabs(v.i)>1e-7*fabs(v.r)) {out.phaseCross.uncertain=true;continue;}
        copyCross(out.phaseCross,w,-20*log10(-v.r));
    }
    // Constant DC crossings are excluded from finite positive-frequency list.
    // Mark them explicitly uncertain, rather than silently asserting absence.
    Cx dc;
    if (freqNorm(n,0.,dc)) {
        if(fabs(magnitude(dc)-1.)<=1e-12) out.gainCross.uncertain=true;
        if(dc.r<0.) out.phaseCross.uncertain=true;
    }
    out.complete=!axisPole(n) && !out.gainCross.continuum && !out.phaseCross.continuum && !out.gainCross.uncertain && !out.phaseCross.uncertain;
    return out;
}
} }
