#pragma once
#include "AnalysisFreq.h"
#include <math.h>
#include <stdlib.h>

namespace study { namespace sys {
struct Roots { Cx value[3]; unsigned count; };

namespace dyn {
inline int degree(const double *p) {
    for (int j=3;j>=0;--j) if (p[j]!=0) return j;
    return -1;
}
inline double cmag(Cx c) {return hypot(c.r,c.i);}
inline Cx mul(Cx x,Cx y) {return {x.r*y.r-x.i*y.i,x.r*y.i+x.i*y.r};}
inline Cx div(Cx x,Cx y) {
    const double q=y.r*y.r+y.i*y.i;
    return {(x.r*y.r+x.i*y.i)/q,(x.i*y.r-x.r*y.i)/q};
}
inline Cx evaluate(const double *p,int n,Cx x) {
    Cx v={p[n],0};
    for(int j=n-1;j>=0;--j) {v=mul(v,x);v.r+=p[j];}
    return v;
}
// s = scale*z. The scaled denominator has all monic coefficients
// bounded by one; reject arithmetic outside a deliberately finite envelope.
inline bool normalize(const double *p,int n,double &scale,double *q) {
    scale=0;
    for(int j=0;j<n;++j) {
        double r=fabs(p[j]/p[n]);
        if(!isfinite(r)) return false;
        if(p[j]!=0 && r==0) return false;
        if(n-j==2) r=sqrt(r);
        if(n-j==3) r=cbrt(r);
        if(r>scale)scale=r;
    }
    if(!scale) scale=1;
    if(scale<1e-30 || scale>1e30 || !isfinite(scale)) return false;
    q[n]=1;
    for(int j=0;j<n;++j) {
        double v=p[j]/p[n];
        for(int i=j;i<n;++i) v/=scale;
        if(!isfinite(v) || (p[j]!=0 && v==0)) return false;
        q[j]=v;
    }
    return true;
}
inline void quadratic(double a,double b,Cx *x) {
    const double d=a*a-4*b;
    if(d>=0) {
        const double u=-.5*(a+copysign(sqrt(d),a));
        x[0]={u,0}; x[1]={u!=0?b/u:0,0};
    } else {
        const double v=.5*sqrt(-d);
        x[0]={-.5*a,v}; x[1]={-.5*a,-v};
    }
}
inline bool solveMonic(const double *p,int n,Cx *x) {
    if(n==1) x[0]={-p[0],0};
    if(n==2) quadratic(p[1],p[0],x);
    if(n==3) {
        // Exact origin roots should not be manufactured by cancellation.
        if(p[0]==0) {x[0]={0,0};quadratic(p[2],p[1],x+1);}
        else {
            const double a=p[2],b=p[1];
            const double h=a/3, pp=(b-a*h)/3, qq=(2*h*h*h-h*b+p[0])/2;
            double d=qq*qq+pp*pp*pp;
            // A repeated root is an ill-conditioned arithmetic region; use
            // the repeated limit only within the discriminant roundoff envelope.
            const double tol=32*2.2204460492503131e-16*(fabs(qq*qq)+fabs(pp*pp*pp));
            if(fabs(d)<=tol) d=0;
            if(d<0) {
                constexpr double pi=3.1415926535897932384626433832795;
                const double m=sqrt(-pp);
                const double u=fmax(-1.0,fmin(1.0,-qq/(m*m*m)));
                const double theta=acos(u)/3;
                for(int k=0;k<3;++k) x[k]={2*m*cos(theta-2*pi*k/3)-h,0};
            } else {
                double u=cbrt(-qq+copysign(sqrt(d),-qq));
                const double v=u!=0?-pp/u:0;
                const double re=u+v;
                x[0]={re-h,0};
                const double im=.86602540378443864676372317075294*(u-v);
                x[1]={-.5*re-h,d==0?0:im};x[2]={-.5*re-h,d==0?0:-im};
            }
        }
    }
    // Refine only when the normalized derivative is reliable and the
    // residual decreases. This matters for a small real cubic root.
    double deriv[4]={0,0,0,0};
    for(int j=1;j<=n;++j)deriv[j-1]=j*p[j];
    for(int i=0;i<n;++i) {
        for(int k=0;k<4;++k) {
            const Cx e=evaluate(p,n,x[i]),s=evaluate(deriv,n-1,x[i]);
            if(cmag(s)<1e-11) break;
            const Cx dx=div(e,s),trial={x[i].r-dx.r,x[i].i-dx.i};
            if(cmag(evaluate(p,n,trial))>=cmag(e)) break;
            x[i]=trial;
        }
    }
    // Deflate by a well-separated large real root using the low-order
    // coefficients, not subtracting nearly equal high-order coefficients.
    // This recovers tiny real/complex pairs that the depressed cubic may
    // collapse to zero at double precision (for example s^3+s^2-1e-20*s-1e-20).
    if(n==3) {
        int best=-1;
        for(int i=0;i<3;++i)
            if(x[i].i==0 && (best<0||fabs(x[i].r)>fabs(x[best].r)))best=i;
        if(best>=0 && fabs(x[best].r)>=.25) {
            const double r=x[best].r, qb=-p[0]/r, qa=(qb-p[1])/r;
            Cx pair[2];quadratic(qa,qb,pair);
            x[0]={r,0}; x[1]=pair[0];x[2]=pair[1];
        }
    }
    for(int i=0;i<n;++i) {
        double z=cmag(x[i]),bound=1;
        for(int j=n-1;j>=0;--j)bound=bound*z+fabs(p[j]);
        if(!isfinite(z)||cmag(evaluate(p,n,x[i]))>2e-10*bound) return false;
    }
    // All roots must reproduce the original coefficients, not just pass
    // an individual residual (which could miss a root near a repeated one).
    Cx c[4]={{1,0},{0,0},{0,0},{0,0}};
    for(int i=0;i<n;++i) {
        for(int j=i+1;j>=0;--j) {
            Cx t=mul(c[j],x[i]);c[j]={ (j?c[j-1].r:0)-t.r,(j?c[j-1].i:0)-t.i};
        }
    }
    for(int j=0;j<n;++j)
        if(hypot(c[j].r-p[j],c[j].i)>2e-8) return false;
    return true;
}
struct Mat {double v[4][4];};
inline Mat product(const Mat &a,const Mat &b,int n) {
    Mat c={};
    for(int i=0;i<n;++i)for(int k=0;k<n;++k) {
        const double x=a.v[i][k];if(!x)continue;
        for(int j=0;j<n;++j)c.v[i][j]+=x*b.v[k][j];
    }
    return c;
}
// Exact ZOH advancement, e^(A*dt), using a small augmented matrix and
// scaling/squaring. No partial-fraction division by differences of roots.
__attribute__((noinline)) inline bool exponential(Mat a,int n,Mat &e) {
    double norm=0;
    for(int i=0;i<n;++i) {
        double sum=0;for(int j=0;j<n;++j)sum+=fabs(a.v[i][j]);
        if(!isfinite(sum))return false;
        norm=fmax(norm,sum);
    }
    unsigned scale=0;
    while(norm>.5&&scale<16) {norm*=.5;++scale;}
    if(norm>.5)return false;
    const double factor=ldexp(1.,-int(scale));
    e={};Mat term={};
    for(int i=0;i<n;++i) {
        for(int j=0;j<n;++j)a.v[i][j]*=factor;
        e.v[i][i]=term.v[i][i]=1;
    }
    // Remaining Taylor tail < e^(.5)*(.5)^14/14! (about 1.2e-15).
    for(int k=1;k<=13;++k) {
        term=product(term,a,n);bool nonzero=false;
        for(int i=0;i<n;++i)for(int j=0;j<n;++j) {
            term.v[i][j]/=k;e.v[i][j]+=term.v[i][j];
            nonzero|=(term.v[i][j]!=0);
        }
        if(!nonzero)break;
    }
    while(scale--)e=product(e,e,n);
    for(int i=0;i<n;++i)for(int j=0;j<n;++j)
        if(!isfinite(e.v[i][j]))return false;
    return true;
}
} // namespace dyn

inline bool roots(const double (&coef)[4],Roots &out) {
    out.count=0;
    for(unsigned j=0;j<4;++j)if(!isfinite(coef[j]))return false;
    int n=dyn::degree(coef);
    if(n<0)return false;
    if(n==0)return true;
    double scale,q[4]={0,0,0,0};
    if(!dyn::normalize(coef,n,scale,q)||!dyn::solveMonic(q,n,out.value))return false;
    for(int j=0;j<n;++j) {
        out.value[j].r*=scale;out.value[j].i*=scale;
        if(!isfinite(out.value[j].r)||!isfinite(out.value[j].i))return false;
    }
    for(int i=1;i<n;++i) {
        Cx v=out.value[i];int j=i;
        while(j>0&&(out.value[j-1].r>v.r||
               (out.value[j-1].r==v.r&&out.value[j-1].i>v.i))) {
            out.value[j]=out.value[j-1];--j;
        }
        out.value[j]=v;
    }
    out.count=unsigned(n);
    return true;
}
inline bool poles(const Model &m,Roots &out) {out.count=0;return valid(m)&&roots(m.a,out);}
inline bool zeros(const Model &m,Roots &out) {out.count=0;return valid(m)&&roots(m.b,out);}
inline bool locus(const Model &m,double k,Roots &out) {
    out.count=0;
    if(!valid(m)||!isfinite(k)||k<0)return false;
    double p[4];
    for(int j=0;j<4;++j)p[j]=m.a[j]+k*m.b[j];
    // If D+kN loses a degree, a branch is at infinity. Refuse to display
    // fewer roots as if the missing branch were finite.
    if(dyn::degree(p)!=dyn::degree(m.a)) return false;
    return roots(p,out);
}
// count includes the direct feedthrough value at t=0+ and endpoint at T.
// Reject sampling that cannot resolve the fastest pole (including hidden
// cancelled modes) instead of silently skipping ringing or sharp transients.
inline bool stepRange(const Model &m,double T,double *samples,unsigned count,double *last) {
    if((!samples&&!last)||count<2||count>257||T<0||!isfinite(T)||!valid(m))return false;
    const int n=dyn::degree(m.a);
    if(n<0||dyn::degree(m.b)>n)return false;
    const double direct=m.b[n]/m.a[n];
    if(!isfinite(direct))return false;
    if(samples)samples[0]=direct;
    if(last)*last=direct;
    if(n==0||T==0) {
        if(samples)for(unsigned i=1;i<count;++i)samples[i]=direct;
        return true;
    }
    Roots p;
    if(!poles(m,p))return false;
    const double dt=T/double(count-1);
    if(dt==0||!isfinite(dt))return false;
    for(unsigned i=0;i<p.count;++i)
        if((samples&&(fabs(p.value[i].r)*dt>.75 || fabs(p.value[i].i)*dt>.4)) ||
           p.value[i].r*T>200) return false;
    double a[4]={},C[3]={},Cerr[3]={},scale;
    if(!dyn::normalize(m.a,n,scale,a))return false;
    // Normalize via s=scale*z, without huge powers of scale.
    for(int j=0;j<n;++j) {
        double b=m.b[j]/m.a[n];
        for(int k=j;k<n;++k)b/=scale;
        C[j]=b-direct*a[j];
        // Cancellation of unstable modes can amplify even coefficient
        // roundoff into misleading output digits. Retain the original
        // model (no approximate zero/pole cancellation), but refuse a
        // poorly conditioned readout. This conservative screen is not
        // a formal bound on all matrix-exponential roundoff.
        Cerr[j]=16*2.2204460492503131e-16*(fabs(b)+fabs(direct*a[j]));
        if(!isfinite(C[j])||(m.b[j]!=0 && b==0))return false;
    }
    const double h=dt*scale;
    if(!isfinite(h)||h==0)return false;
    dyn::Mat *mats=static_cast<dyn::Mat*>(calloc(2,sizeof(dyn::Mat)));
    if(!mats)return false;
    dyn::Mat &A=mats[0], &E=mats[1];
    for(int i=0;i<n-1;++i)A.v[i][i+1]=h;
    for(int j=0;j<n;++j)A.v[n-1][j]=-h*a[j];
    A.v[n-1][n]=h;
    const bool expOk=dyn::exponential(A,n+1,E);
    if(!expOk){free(mats);return false;}
    double x[3]={0,0,0};
    for(unsigned i=1;i<count;++i) {
        double next[3]={0,0,0},y=direct,uncertainty=0,components=fabs(direct);
        for(int j=0;j<n;++j) {
            next[j]=E.v[j][n];
            for(int k=0;k<n;++k)next[j]+=E.v[j][k]*x[k];
            if(!isfinite(next[j])){free(mats);return false;}
            const double component=C[j]*next[j];
            y+=component;components+=fabs(component);
            uncertainty+=Cerr[j]*fabs(next[j]);
        }
        // Point-only matrix advancement may span a much larger horizon
        // than chart sampling. Screen accumulated squaring/argument error
        // with an additional conservative norm-proportional allowance.
        const double pointScale=samples?1.:fmax(1.,fabs(h));
        uncertainty+=32*2.2204460492503131e-16*i*pointScale*components;
        if(!isfinite(y)||!isfinite(uncertainty)||
           uncertainty>1e-8*fmax(1.,fabs(y))){free(mats);return false;}
        for(int j=0;j<n;++j)x[j]=next[j];
        if(samples)samples[i]=y;
        if(last)*last=y;
    }
    free(mats);
    return true;
}
inline bool stepSamples(const Model &m,double T,double *samples,unsigned count) {
    return samples&&stepRange(m,T,samples,count,nullptr);
}
// A point has no plot-sampling constraint. Use the exact first-order
// expression (expm1 prevents early-time cancellation), otherwise the same
// normalized augmented matrix exponential over the full time interval.
// The chart still rejects undersampling; both paths reject unresolved
// conditioning and severe unstable growth.
inline bool stepPoint(const Model &m,double T,double &y) {
    if(T<0||!isfinite(T)||!valid(m))return false;
    const int n=dyn::degree(m.a);
    if(n==1&&dyn::degree(m.b)<=1){
        const double direct=m.b[1]/m.a[1],rate=m.a[0]/m.a[1],forced=m.b[0]/m.a[1];
        const double t=rate*T;
        if(!isfinite(direct)||!isfinite(rate)||!isfinite(forced)||!isfinite(t)||t<-200)return false;
        if(T==0){y=direct;return true;}
        const double response=t==0?T:-expm1(-t)/rate;
        // Separate the two physical contributions. A high-pass step
        // should decay to its tiny positive value, not lose it when
        // subtracting two rounded numbers near one.
        const double feed=direct*exp(-t), driven=forced*response;
        const double candidate=feed+driven;
        const double uncertainty=16*2.2204460492503131e-16*
            (fabs(feed)+fabs(driven));
        if(!isfinite(candidate)||!isfinite(uncertainty)||uncertainty>1e-8*fmax(1.,fabs(candidate)))return false;
        y=candidate;return true;
    }
    double candidate;
    if(!stepRange(m,T,nullptr,2,&candidate))return false;
    y=candidate;return true;
}
} }
