#include "../../System/applications/user/workbench/AnalysisDynamics.h"
#include <cassert>
#include <cstdio>
#include <cmath>
#include <algorithm>
using namespace study::sys;
static unsigned checks=0;
static void near(double x,double y,double tol=2e-9) {
    if(std::fabs(x-y)>tol*std::max(1.,std::fabs(y))||!std::isfinite(x)){
        std::fprintf(stderr,"mismatch %.17g vs %.17g, tol %.3g\n",x,y,tol);std::abort();
    } ++checks;
}
static void rootcheck(const double (&a)[4],const Cx *target,unsigned n,double tol=2e-7) {
    Roots r; if(!roots(a,r)||r.count!=n){std::fprintf(stderr,"root failure %.17g %.17g %.17g %.17g\n",a[0],a[1],a[2],a[3]);std::abort();}
    bool used[3]={};
    for(unsigned i=0;i<n;++i){
        int best=-1;double e=1e100;
        for(unsigned j=0;j<n;++j) if(!used[j]) {
            const double q=hypot(r.value[j].r-target[i].r,r.value[j].i-target[i].i);
            if(q<e){e=q;best=j;}
        }
        assert(best>=0);used[best]=true;
        near(r.value[best].r,target[i].r,tol);near(r.value[best].i,target[i].i,tol);
    }
}
// Independent cont. ODE RK4 integration over small steps; canonical
// direct coefficient equations independently computed without matrix exp.
static void rk4compare(Model m,double T) {
    const int n=order(m.a);
    const double feed=m.b[n]/m.a[n],dt=T/(80*80.);
    double x[3]={},y[81];
    assert(stepSamples(m,T,y,81));
    auto output=[&](){
        double z=feed;for(int j=0;j<n;++j)z+=((m.b[j]-feed*m.a[j])/m.a[n])*x[j];
        return z;
    };
    auto dx=[&](const double *v,double *q) {
        for(int j=0;j<n-1;++j)q[j]=v[j+1];
        q[n-1]=1;
        for(int j=0;j<n;++j)q[n-1]-=(m.a[j]/m.a[n])*v[j];
    };
    near(y[0],output());
    for(unsigned i=1;i<=80*80;++i){
        double k[4][3]={},v[3]={};
        dx(x,k[0]);
        for(int j=0;j<n;++j)v[j]=x[j]+.5*dt*k[0][j];
        dx(v,k[1]);
        for(int j=0;j<n;++j)v[j]=x[j]+.5*dt*k[1][j];
        dx(v,k[2]);
        for(int j=0;j<n;++j)v[j]=x[j]+dt*k[2][j];
        dx(v,k[3]);
        for(int j=0;j<n;++j)x[j]+=dt*(k[0][j]+2*k[1][j]+2*k[2][j]+k[3][j])/6;
        if(i%80==0)near(y[i/80],output(),1e-8);
    }
}
int main(){
    double a[4]={6,11,6,1};const Cx expected[3]={{-1,0},{-2,0},{-3,0}};
    rootcheck(a,expected,3);
    const double p[4]={1,3,3,1};const Cx repeated[3]={{-1,0},{-1,0},{-1,0}};
    rootcheck(p,repeated,3,1e-7);
    const double q[4]={0,-6,1,1};const Cx origin[3]={{0,0},{2,0},{-3,0}};
    rootcheck(q,origin,3);
    const double c[4]={8,8,4,1};const Cx complex[3]={{-2,0},{-1,sqrt(3.)},{-1,-sqrt(3.)}};
    rootcheck(c,complex,3);
    const double tiny[4]={-1e-20,-1e-20,1,1};const Cx tinyRoots[3]={{-1,0},{1e-10,0},{-1e-10,0}};
    rootcheck(tiny,tinyRoots,3,1e-14);
    for(int j=1;j<=12;++j)for(int k=1;k<=12;++k) {
        double u=-.1*j,v=-.2*k,w=.17*(j-k);
        const double a[4]={-u*v*w,u*v+u*w+v*w,-u-v-w,1};
        const Cx er[3]={{u,0},{v,0},{w,0}};rootcheck(a,er,3,2e-6);
        double im=.15*k;
        const double b[4]={-u*(v*v+im*im),v*v+im*im+2*u*v,-u-2*v,1};
        const Cx ec[3]={{u,0},{v,im},{v,-im}};rootcheck(b,ec,3);
    }
    Model m={{1,0,0,0},{1,1,0,0}};
    Roots z;assert(zeros(m,z)&&z.count==0);
    assert(locus(m,2,z)&&z.count==1);near(z.value[0].r,-3.);
    const Model cancel={{0,-1,0,0},{1,1,0,0}};assert(!locus(cancel,1,z));
    double y[81];assert(stepSamples(m,8.,y,81));
    for(int i=0;i<=80;++i)near(y[i],-expm1(-.1*i));
    const Model lp2={{1,0,0,0},{1,2,1,0}};
    assert(stepSamples(lp2,8,y,81));
    for(int i=0;i<=80;++i)near(y[i],1-(1+.1*i)*exp(-.1*i));
    const Model lp3={{1,0,0,0},{1,3,3,1}};
    assert(stepSamples(lp3,8,y,81));
    for(int i=0;i<=80;++i)near(y[i],1-(1+.1*i+.005*i*i)*exp(-.1*i));
    const Model hp={{0,1,0,0},{1,1,0,0}};
    assert(stepSamples(hp,8,y,81));
    for(int i=0;i<=80;++i)near(y[i],exp(-.1*i));
    const Model integral={{1,0,0,0},{0,0,1,0}};
    assert(stepSamples(integral,8,y,81));
    for(int i=0;i<=80;++i)near(y[i],.005*i*i);
    const Model unstable={{1,0,0,0},{-1,1,0,0}};
    assert(stepSamples(unstable,5,y,81));
    for(int i=0;i<=80;++i)near(y[i],expm1(5.*i/80));
    const Model oscill={{1,0,0,0},{1,0,1,0}};
    assert(stepSamples(oscill,20,y,81));
    for(int i=0;i<=80;++i)near(y[i],1-cos(.25*i));
    // Exact common factor (s-1) hides an open-loop unstable mode in
    // the I/O step, but poles and root locus are not silently reduced.
    const Model hidden={{-1,1,0,0},{-1,0,1,0}};
    assert(poles(hidden,z)&&z.count==2);near(z.value[0].r,-1);near(z.value[1].r,1);
    assert(zeros(hidden,z)&&z.count==1);near(z.value[0].r,1);
    assert(locus(hidden,2,z)&&z.count==2);near(z.value[0].r,-3);near(z.value[1].r,1);
    assert(stepSamples(hidden,8,y,81));
    for(int i=0;i<=80;++i)near(y[i],-expm1(-.1*i));
    const Model zero={{0,0,0,0},{1,1,0,0}};
    assert(!zeros(zero,z));assert(poles(zero,z)&&z.count==1);
    assert(stepSamples(zero,8,y,81));for(auto a:y)near(a,0);
    const Model stat={{3,0,0,0},{2,0,0,0}};
    assert(stepSamples(stat,0,y,81)); for(auto a:y)near(a,1.5);
    assert(!stepSamples(oscill,50,y,81));assert(!stepSamples(unstable,2000,y,81));
    assert(!stepSamples(m,0,nullptr,81));assert(!stepSamples(m,1,y,1));
    const Model improper={{1,1,0,0},{1,0,0,0}};assert(!stepSamples(improper,1,y,81));
    rk4compare(Model{{1,2,.5,0},{1,3,4,1}},8);
    rk4compare(Model{{-1,1,2,3},{2,3,1,1}},8);
    rk4compare(Model{{2,1,0,0},{0,1,1,0}},6);
    rk4compare(Model{{2,1,0,0},{-1,0,1,0}},5);
    rk4compare(Model{{1,0,0,0},{0,0,0,1}},6);
    std::printf("PASS dynamics: %u reference comparisons (closed-form roots/step, RK4)\n",checks);
}
