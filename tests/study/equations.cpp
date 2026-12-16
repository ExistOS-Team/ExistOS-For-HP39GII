#include "Numeric.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#include <random>
#include <vector>
using namespace study;
static bool go() { return false; }
static bool stop() { return true; }
static bool close(double a,double b,double eps=1e-10) {
    return fabs(a-b)<=eps*(1+fabs(a)+fabs(b));
}
static void poly() {
    EquationWork w{};Answers out{};
    auto check=[&](std::initializer_list<double> p,Issue why) {
        const auto q=polynomial(p.begin(),int(p.size()-1),w,out,go);
        if (why!=q) {
            fprintf(stderr,"poly expected %d got %d: ",int(why),int(q));
            for (auto k:p) fprintf(stderr,"%.17g ",k);
             fputc('\n',stderr);
        }
        assert(why==q);
    };
    check({0,1,2},Issue::Lead);check({1,2},Issue::Lead);
    check({1,nan(""),2},Issue::Scale);
    check({1.,INFINITY,2},Issue::Scale);
    check({1e-12,1,1e12},Issue::Scale);
    check({1.,2.,1.+1e-15},Issue::Sensitive);
    check({1.,-100000000.,1.},Issue::OK);
    assert(out.n==2 && fabs(out.x[0]-1e-8)<1e-22 && close(out.x[1],1e8));
    check({1,2,5},Issue::OK);assert(out.n==2 && out.x[0]==-1 && out.im[0]==2 && out.im[1]==-2);
    check({-1,-2,-5},Issue::OK);assert(out.n==2 && out.x[0]==-1 && out.im[0]==2 && out.im[1]==-2);
    check({1,2,1},Issue::OK);assert(out.n==1 && out.x[0]==-1);
    check({0.1,0,0},Issue::OK);assert(out.n==1 && out.x[0]==0);
    check({1,0,0,0,1},Issue::NoReal);
    check({1,0,2,0,1},Issue::NoReal);
    check({1,-1,0,0,0},Issue::OK);assert(out.n==2 && out.x[0]==0 && close(out.x[1],1));
    check({1.,-6.,15.,-20.,15.,-6.,1.},Issue::OK);assert(out.n==1 && close(out.x[0],1));
    check({1.,0.,0.,0.,0.,0.,-1.},Issue::OK);assert(out.n==2 && close(out.x[0],-1)&&close(out.x[1],1));
    check({1.,0.,0.,0.,-1.},Issue::OK);assert(out.n==2 && close(out.x[0],-1)&&close(out.x[1],1));
    check({1.,-1.,0.,0.,1e-9},Issue::OK);assert(out.n==2);
    double xyz[4]={1,0,0,-2};
    assert(polynomial(xyz,3,w,out,stop)==Issue::Stopped);
    assert(polynomial(xyz,3,w,out,go)==Issue::OK&&out.n==1&&close(out.x[0],cbrt(2)));
    std::mt19937 rng(90123);int bad=0,total=0;
    for (int n=2;n<=6;++n) for (int rep=0;rep<5000;++rep) {
        std::vector<int> roots;
        double p[7]={1};
        for (int j=0;j<n;++j) {
            const int k=int(rng()%19)-9;
            roots.push_back(k);
            for (int i=j+1;i;--i) p[i]-=k*p[i-1];
        }
        std::sort(roots.begin(),roots.end());
        roots.erase(std::unique(roots.begin(),roots.end()),roots.end());
        auto e=polynomial(p,n,w,out,go);
        if (e==Issue::Sensitive) { ++bad;continue; }
        if (e!=Issue::OK || out.n!=roots.size()) {
            fprintf(stderr,"poly code %d n=%d/%d: ",int(e),int(out.n),int(roots.size()));
            for (int i=0;i<=n;++i) fprintf(stderr,"%.17g ",p[i]);
             fputc('\n',stderr);
            for (int i=0;i<out.n;++i) fprintf(stderr,"%.17g ",out.x[i]);
             fputc('\n',stderr);
        }
        assert(e==Issue::OK && out.n==roots.size());
        for (int j=0;j<out.n;++j) {
            assert(close(out.x[j],roots[j]) && out.im[j]==0 && isfinite(out.error[j]));++total;
        }
    }
    printf("Polynomial: %d verified roots from 25000 integer-factor inputs (%d referred); cancellation and complex pair\n",total,bad);
    assert(bad<100);
}
static void linears() {
    EquationWork w{};Answers out{};
    double p[4][5]={{0,1,2},{1,0,4}};
    assert(linear(p,2,w,out)==Issue::OK&&out.n==2&&out.x[0]==4&&out.x[1]==2);
    p[1][0]=0;assert(linear(p,2,w,out)==Issue::Rank);
    p[1][0]=NAN;assert(linear(p,2,w,out)==Issue::Scale);
    p[0][0]=p[1][0]=p[1][1]=1;p[1][1]+=1e-13;assert(linear(p,2,w,out)==Issue::Rank);
    std::mt19937 rng(2112);
    for (int n=2;n<=4;++n) for (int rep=0;rep<5000;++rep) {
        double x[4];for (int i=0;i<n;++i) x[i]=int(rng()%31)-15;
        for (int i=0;i<n;++i) {
            double k=(i%2?0.0001:10000.);
            int a=0,b=0;
            for (int j=0;j<n;++j) {
                const int v=int(rng()%11)-5;
                a+=abs(v);if (j!=i) b+=v*int(x[j]);
                p[i][j]=k*v;
            }
            p[i][i]=k*(a+1);p[i][n]=k*(b+(a+1)*x[i]);
        }
        auto got=linear(p,n,w,out);
        if (got!=Issue::OK) {
            for (int i=0;i<n;++i) {for(int j=0;j<=n;++j) fprintf(stderr,"%.17g ",p[i][j]);fputc('\n',stderr);}
        }
        assert(got==Issue::OK&&out.n==n);
        for (int j=0;j<n;++j) assert(close(out.x[j],x[j]) && out.im[j]==0 && isfinite(out.error[j]));
    }
    puts("Linear: 15000 independently constructed, mixed-scale systems; singular and invalid cases");
}
template<class F> struct Fn {
    F raw;
    bool operator()(int i,double x,double y,double &out) {
        out=raw(i,x,y);return std::isfinite(out);
    }
};
template<class F> static Fn<F> wrap(F f) { return {f}; }
static void roots() {
    auto input=wrap([](int,double x,double){return (x-2)*(x+1)*(x-3.5);});
    Answers out{};
    assert(searchX(input,-10,10,0,out,stop)==Issue::Stopped);
    assert(searchX(input,-10,10,20,out,go)==Issue::Interval);
    assert(searchX(input,-10,-10,-10,out,go)==Issue::Interval);
    assert(searchX(input,-10,10,0,out,go)==Issue::OK && out.n==3 && close(out.x[0],-1)&&close(out.x[1],2)&&close(out.x[2],3.5));
    auto test=[&](double(*fn)(double),double a,double b,double guess,std::initializer_list<double> t,bool limited=false){
        auto eval=wrap([&](int,double x,double){return fn(x);});
        auto issue=searchX(eval,a,b,guess,out,go);
        if (out.n!=t.size()) {
            fprintf(stderr,"X[%g,%g] seed=%g expected %d got %d\n",a,b,guess,int(t.size()),int(out.n));
            for (int i=0;i<out.n;++i) fprintf(stderr,"%.17g : %.17g\n",out.x[i],out.error[i]);
        }
        assert(issue==(t.size()?Issue::OK:Issue::NoRoot) && out.n==t.size() && out.limited==limited);
        for (int i=0;i<out.n;++i) assert(close(out.x[i],t.begin()[i]));
    };
    test([](double x){return x*x-2;},-2,2,0,{-sqrt(2),sqrt(2)});
    test([](double x){return sqrt(x);},-2,2,-1,{0});
    test([](double x){return sqrt(x)-1;},-2,2,-1,{1});
    test([](double x){return exp(x)-2;},-3,3,1,{log(2)});
    test([](double x){return (x-1.312)*(x-1.312);},0,2,1.2,{1.312});
    test([](double x){return (x-1.312)*(x-1.312)+1e-30;},0,2,1.2,{});
    test([](double x){return (x-1.312)*(x-1.312)+1e-20;},0,2,1.2,{});
    test([](double x){return x*x+1e-30;},-1,1,0,{});
    test([](double x){return 1/(x-1.237);},0,2,0,{});
    test([](double x){return atan(1/(x-1.237));},0,2,0,{});
    test([](double x){return tan(x);},-5,5,2,{-M_PI,0,M_PI});
    test([](double x){return sin(x);},-8,8,0,{-2*M_PI,-M_PI,0,M_PI,2*M_PI});
    test([](double x){return sin(x);},0,24,1,{0,M_PI,2*M_PI,3*M_PI,4*M_PI,5*M_PI},true);
    test([](double x){return 1/x;},-1,1,0,{});
    test([](double x){return x-x;},-1,1,0,{});
    test([](double x){return x-fabs(x);},-1,1,0,{});
    test([](double x){return x*x-1;},-1,1,0,{-1,1});
    test([](double x){return exp(x);},-60,0,0,{});
    auto xy=wrap([](int i,double x,double y){return i?x-y:x*x+y*y-2;});
    assert(searchPair(xy,-4,4,2,1,out,go)==Issue::OK&&out.n==2&&close(out.x[0],1)&&close(out.x[1],1));
    assert(searchPair(xy,-4,4,-2,-1,out,go)==Issue::OK&&out.n==2&&close(out.x[0],-1)&&close(out.x[1],-1));
    assert(searchPair(xy,-4,4,0,0,out,go)==Issue::Rank);
    assert(searchPair(xy,-4,4,0,0,out,stop)==Issue::Stopped);
    assert(searchPair(xy,-4,4,5,0,out,go)==Issue::Interval);
    auto nil=wrap([](int i,double x,double y){return i?x-y:x*x+y*y+2;});
    assert(searchPair(nil,-4,4,2,0,out,go)!=Issue::OK);
    auto pole=wrap([](int i,double x,double y){return i?x-y:1./(x-1.23);});
    assert(searchPair(pole,-4,4,2,0,out,go)!=Issue::OK);
    std::mt19937 rng(762);
    for (int i=0;i<1200;++i) {
        int a=int(rng()%19)-9,b=int(rng()%19)-9;
        auto s=wrap([a,b](int k,double x,double y){return k ? (x-a)+3*(y-b) : 2*(x-a)-(y-b);});
        assert(searchPair(s,-10,10,0,0,out,go)==Issue::OK && out.n==2&&close(out.x[0],a)&&close(out.x[1],b));
    }
    puts("Numeric: finite sign and residual checks, isolated contacts, gaps, bounds, cap, 1200 labelled pairs");
}
int main() {
    static_assert(sizeof(Answers)<=160 && sizeof(EquationWork)<=288,"modal budget");
    poly();linears();roots();puts("PASS Equation workstation");
}
