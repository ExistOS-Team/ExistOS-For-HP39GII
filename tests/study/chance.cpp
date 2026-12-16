#include "ChanceChart.h"
#include <cassert>
#include <cstdio>
#include <cmath>
#include <algorithm>
#include <limits>
using namespace chance;
static int cases=0,graphics=0,checks=0;
static bool same(double a,double b) {
    return std::isfinite(a)&&std::isfinite(b)&&fabs(a-b)<=2e-10*std::max(1e-260,fabs(b));
}
static void verify(Distribution &d,Query q,double x,double y,double want) {
    double value;
    d.status=Status::OK;
    bool ok=d.ask(q,x,y,value);
    if (!ok || !same(value,want))
        fprintf(stderr,"Mismatch %d/%d %.12g %.12g %.12g %.12g: %.17g vs %.17g status=%d\n",
                int(d.law),int(q),d.a,d.b,x,y,value,want,int(d.status));
    assert(ok&&same(value,want));
    ++cases;
}
static void reject(Distribution &d,Query q,double x,double y,Status why) {
    double z;
    d.status=Status::OK;
    assert(!d.ask(q,x,y,z) && d.status==why);++checks;
}
static int ticks,limit;
static bool stop() {return ++ticks>=limit;}
static void chart(Distribution &d,Query q,double x,double y) {
    Chart a{};
    d.status=Status::OK;
    assert(a.draw(d,q,x,y));
    assert(a.count>0&&a.count<=Chart::span&&a.hi>a.lo && a.bars==d.discrete());
    assert(a.x==(q==Query::Inverse ? a.value:x));
    bool left=a.x<a.lo,right=a.x>a.hi;
    if (q==Query::Range) {left|=y<a.lo;right|=y>a.hi;}
    assert(left==a.clipLeft && right==a.clipRight);
    for (int j:a.marks) assert(j>=-1 && j<Chart::span);
    unsigned maxh=0;
    for(int i=0;i<a.count;++i) {
        const double t=a.bars ? a.lo+i : a.lo+((a.hi-a.lo)/a.count)*(i+.5);
        assert((a.cols[i]&63)<=Chart::high);
        bool fill=q==Query::Range ? x<=t&&t<=y : q==Query::Right ? t>=x :
                   q==Query::Density ? t==x : t<=a.x;
        assert(bool(a.cols[i]&Chart::fill)==fill);
        maxh=std::max(maxh,a.cols[i]&63u);
        if (a.bars) {
            const double mode=d.law==Law::Binomial ? fmin(d.a,floor((d.a+1)*d.b)) : floor(d.a);
            double p,r;
            assert(d.density(t,p)&&d.density(mode,r)&&r>0);
            assert(fabs(double(a.cols[i]&63)-p/r*Chart::high)<.500001);
        }
    }
    assert(maxh>=32);
    ++graphics;
}
int main() {
    Distribution d{};
    assert(!d.init(Law::Normal,0,0) && d.status==Status::Spread);
    assert(!d.init(Law::Normal,INFINITY,2));
    assert(!d.init(Law::Student,2.5,0) && !d.init(Law::Chi2,0,0));
    assert(!d.init(Law::Fisher,1001,2)&&!d.init(Law::Fisher,2,0));
    assert(!d.init(Law::Binomial,0,.5)&&!d.init(Law::Binomial,2,1.1));
    assert(!d.init(Law::Poisson,-1,0)&&!d.init(Law::Poisson,NAN,0));
    assert(d.init(Law::Normal,0,1));
    reject(d,Query::Range,2,1,Status::Order);
    reject(d,Query::Left,INFINITY,0,Status::Domain);
    reject(d,Query::Right,50,0,Status::Precision);
    reject(d,Query::Inverse,1,0,Status::Target);
    reject(d,Query::Inverse,.5e-9,0,Status::Target);
    verify(d,Query::Inverse,.5,0,0);
    verify(d,Query::Density,0,0,1/sqrt(2*M_PI));
    verify(d,Query::Range,-1e-12,1e-12,2e-12/sqrt(2*M_PI));
    for (int i=-100;i<=100;++i) {
        double x=i/10.;
        verify(d,Query::Left,x,0,.5*erfc(-x/sqrt(2.)));
        verify(d,Query::Right,x,0,.5*erfc(x/sqrt(2.)));
        verify(d,Query::Density,x,0,exp(-x*x/2)/sqrt(2*M_PI));
        verify(d,Query::Range,x,x+.25,.5*(x>0?erfc(x/sqrt(2.))-erfc((x+.25)/sqrt(2.)):
                                         erfc(-(x+.25)/sqrt(2.))-erfc(-x/sqrt(2.))));
    }
    assert(d.init(Law::Student,1,0));
    for(int i=-100;i<=100;++i) {
        const double x=i*.25;
        verify(d,Query::Left,x,0,.5+atan(x)/M_PI);
        verify(d,Query::Density,x,0,1/(M_PI*(1+x*x)));
    }
    assert(d.init(Law::Chi2,1,0));reject(d,Query::Density,0,0,Status::Infinite);
    assert(d.init(Law::Chi2,2,0));
    for(int i=0;i<=200;++i) {
        const double x=i*.25;
        verify(d,Query::Left,x,0,-expm1(-x/2));
        verify(d,Query::Right,x,0,exp(-x/2));
        verify(d,Query::Density,x,0,exp(-x/2)/2);
    }
    verify(d,Query::Range,-2,-1,0);verify(d,Query::Range,-2,1,-expm1(-.5));
    assert(d.init(Law::Fisher,2,2));
    for (int i=0;i<=200;++i) {
        double x=i*.25;
        verify(d,Query::Left,x,0,x/(1+x));
        verify(d,Query::Right,x,0,1/(1+x));
        verify(d,Query::Density,x,0,1/((1+x)*(1+x)));
    }
    for (int n=1;n<=28;++n) {
        assert(d.init(Law::Binomial,n,.5));
        uint64_t c=1,sum=0,scale=UINT64_C(1)<<n;
        for(int k=0;k<=n;++k) {
            const double upper=double(scale-sum)/double(scale);sum+=c;
            const double lower=double(sum)/double(scale);
            verify(d,Query::Left,k,0,lower);
            verify(d,Query::Right,k,0,upper);
            verify(d,Query::Range,k,k,double(c)/double(scale));
            verify(d,Query::Density,k,0,double(c)/double(scale));
            if (lower>=1e-9&&lower<=1-1e-9) verify(d,Query::Inverse,lower,0,k);
            c=c*(n-k)/(k+1);
        }
        assert(sum==scale);
    }
    reject(d,Query::Left,1.5,0,Status::Integer);
    verify(d,Query::Right,0,0,1);verify(d,Query::Left,-1,0,0);
    verify(d,Query::Right,29,0,0);verify(d,Query::Range,29,31,0);
    assert(d.init(Law::Binomial,1000,1));
    verify(d,Query::Right,1000,0,1);verify(d,Query::Inverse,.1,0,1000);
    verify(d,Query::Density,999,0,0);
    assert(d.init(Law::Poisson,0,0));verify(d,Query::Density,0,0,1);
    verify(d,Query::Inverse,.25,0,0);
    for (double rate:{.1,.5,1.,4.,24.}) {
        assert(d.init(Law::Poisson,rate,0));
        double m=exp(-rate),s=0;
        for(int k=0;k<=55;++k) {
            s+=m;
            verify(d,Query::Density,k,0,m);
            verify(d,Query::Left,k,0,s);
            m*=rate/(k+1);
        }
    }
    for (Law l:{Law::Normal,Law::Student,Law::Chi2,Law::Fisher,Law::Binomial,Law::Poisson}) {
        for (int k:{1,2,5,11,40,75,100,320,1000}) {
            double a=k,b=l==Law::Binomial?.5:4;
            assert(d.init(l,a,b));
            const double x=l==Law::Student || l==Law::Fisher?1:l==Law::Binomial?floor(a*b):a;
            for (Query q:{Query::Left,Query::Right,Query::Range,Query::Density}) chart(d,q,x,x+2);
            for (double p:{.0001,.01,.125,.5,.975,.9999}) chart(d,Query::Inverse,p,0);
        }
    }
    for (double p:{0.,.0001,.01,.2,.499,.5,.99,.9999,1.}) {
        assert(d.init(Law::Binomial,2000,p));chart(d,Query::Inverse,.95,0);
    }
    assert(d.init(Law::Normal,0,1));chart(d,Query::Left,-20,0);chart(d,Query::Range,8,9);
    for (int at=1;at<=12;++at) {
        ticks=0;limit=at;
        Chart a{};
        assert((!d.init(Law::Fisher,200,300,stop)||!a.draw(d,Query::Inverse,.95,0))
               && d.status==Status::Interrupted);
    }
    printf("Chance: %d independent values, %d profile/shade gates, %d numerical refusals + 12 ON checks\n",cases,graphics,checks);
}
