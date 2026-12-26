#pragma once
#include "EquationMath.h"
namespace study {
struct RootZ {
    double r,i;
    RootZ add(RootZ b)const{return {r+b.r,i+b.i};}
    RootZ sub(RootZ b)const{return {r-b.r,i-b.i};}
    RootZ mul(RootZ b)const{return {r*b.r-i*b.i,r*b.i+i*b.r};}
    double mag()const{return hypot(r,i);}
    bool divide(RootZ b,RootZ &a)const{
        const double d=b.r*b.r+b.i*b.i;
        if(!isfinite(d)||d<1e-28)return false;
        a={(r*b.r+i*b.i)/d,(i*b.r-r*b.i)/d};
        return isfinite(a.r)&&isfinite(a.i);
    }
};
inline RootZ rootPoly(const double *c,int n,RootZ x,double &norm) {
    RootZ y={c[0],0};norm=fabs(c[0]);const double m=x.mag();
    for(int i=1;i<=n;++i){y=y.mul(x).add({c[i],0});norm=norm*m+fabs(c[i]);}
    return y;
}
// Simultaneous numerical roots in scaled coordinates. A successful result
// must be separated, conjugate-paired, substitute correctly and reconstruct
// every monic coefficient. Repeated/ill-conditioned roots are not certified.
template<class Stop> Issue complexRoots(const double *a,int n,Answers &out,Stop stop){
    if(n<3||n>6||!a[0])return Issue::Lead;
    double hi=0,lo=DBL_MAX,s=0,b[7];
    for(int i=0;i<=n;++i){if(!sensible(a[i]))return Issue::Scale;if(a[i]){hi=fmax(hi,fabs(a[i]));lo=fmin(lo,fabs(a[i]));}
        if(i&&a[i])s=fmax(s,pow(fabs(a[i]/a[0]),1.0/i));}
    if(hi/lo>1e10||!isfinite(s)||s==0)return Issue::Sensitive;
    b[0]=1;
    for(int i=1;i<=n;++i){b[i]=a[i]/a[0];for(int k=0;k<i;++k)b[i]/=s;if(!isfinite(b[i]))return Issue::Scale;}
    RootZ x[6],next[6];
    for(int j=0;j<n;++j){const double t=6.283185307179586*(j+0.37)/n;x[j]={1.5*cos(t),1.5*sin(t)};}
    bool converged=false;
    for(int k=0;k<192;++k){
        if(stop())return Issue::Stopped;
        double change=0;
        for(int j=0;j<n;++j){
            double dummy;RootZ v=rootPoly(b,n,x[j],dummy),prod={1,0},delta;
            for(int l=0;l<n;++l)if(l!=j)prod=prod.mul(x[j].sub(x[l]));
            if(!v.divide(prod,delta))return Issue::Sensitive;
            next[j]=x[j].sub(delta);if(next[j].mag()>100)return Issue::Unstable;
            change=fmax(change,delta.mag());
        }
        memcpy(x,next,sizeof(RootZ)*n);
        if(change<2e-13){converged=true;break;}
    }
    if(!converged)return Issue::Sensitive;
    bool seen[6]={};
    for(int j=0;j<n;++j){
        if(seen[j])continue;
        seen[j]=true;
        if(fabs(x[j].i)<1e-9*(1+x[j].mag())){x[j].i=0;continue;}
        int best=-1;double d=DBL_MAX;
        for(int l=j+1;l<n;++l)if(!seen[l]){
            double z=hypot(x[j].r-x[l].r,x[j].i+x[l].i);if(z<d){d=z;best=l;}}
        if(best<0||d>1e-7*(1+x[j].mag())||x[j].i*x[best].i>=0)return Issue::Sensitive;
        const double re=(x[j].r+x[best].r)/2,im=(fabs(x[j].i)+fabs(x[best].i))/2;
        const bool negative=x[j].i<0;x[j]={re,negative?-im:im};x[best]={re,negative?im:-im};seen[best]=true;
    }
    RootZ reconstructed[7]{};reconstructed[0]={1,0};
    for(int j=0;j<n;++j){
        for(int l=j+1;l>0;--l)reconstructed[l]=reconstructed[l].sub(reconstructed[l-1].mul(x[j]));
        for(int l=0;l<j;++l)if(x[j].sub(x[l]).mag()<1e-7*(1+x[j].mag()))return Issue::Sensitive;
        double norm;
        const double residual=rootPoly(b,n,x[j],norm).mag();
        if(!isfinite(residual)||residual>1e-9*norm)return Issue::Sensitive;
    }
    for(int j=1;j<=n;++j)if(reconstructed[j].sub({b[j],0}).mag()>1e-8*(1+fabs(b[j])))return Issue::Sensitive;
    for(int j=1;j<n;++j){RootZ keep=x[j];int l=j;while(l&&(x[l-1].r>keep.r||(x[l-1].r==keep.r&&x[l-1].i>keep.i))){x[l]=x[l-1];--l;}x[l]=keep;}
    out.reset();
    for(int j=0;j<n;++j){
        RootZ actual={x[j].r*s,x[j].i*s};double scale;const double err=rootPoly(a,n,actual,scale).mag();
        if(!out.append(actual.r,err,actual.i))return Issue::Unstable;
    }
    return Issue::OK;
}
}
