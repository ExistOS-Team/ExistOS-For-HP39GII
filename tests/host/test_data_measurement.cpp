// The Data workspace is the sole owner of experimental measurements.
// This gate uses its actual streaming moments, not a second worksheet UI.
#include "CalcLabModel.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <initializer_list>
using namespace lab_model;
static void close(double a,double b,double r=1e-12) {
    if (!(std::abs(a-b)<=r*std::max(1e-300,std::abs(b)))) fprintf(stderr,"value %.17g expected %.17g\n",a,b);
    assert(std::abs(a-b)<=r*std::max(1e-300,std::abs(b)));
}
static Measure measure(std::initializer_list<double> xs,double ub=NAN){
    Moments a;for(double x:xs)a.add(x);return a.finish(ub);
}
static double sd(const Measure &m){return sqrt(m.m2/(m.used-1));}
int main(){
    auto v=measure({1,2,3,4});assert(v.used==4&&!v.missing);
    close(v.mean,2.5);close(sd(v),sqrt(5./3));close(v.uA,sqrt(5./3)/2);
    assert(std::isnan(v.uB)&&std::isnan(v.combined));
    v=measure({1,2,3,4},0);close(v.combined,v.uA);
    v=measure({1,2,3,4},.5);close(v.combined,sqrt(2./3));
    v=measure({7},0);assert(v.mean==7&&std::isnan(v.uA)&&std::isnan(v.combined));
    v=measure({9,9,9},1);close(sd(v),0);close(v.combined,1);
    v=measure({1e14,1e14+.5,1e14+1});assert(v.mean==1e14+.5);close(sd(v),.5);
    v=measure({1e-150,2e-150,3e-150});close(sd(v),1e-150);
    v=measure({1e150,3,-1e150},1e150);close(v.mean,1);close(sd(v),1e150);
    v=measure({1,NAN,3});assert(v.used==2&&v.missing==1&&v.mean==2);
    v=measure({0,0},0);assert(v.mean==0&&v.uA==0&&v.combined==0);
    v=measure({NAN,NAN});assert(v.used==0&&v.missing==2&&std::isnan(v.uA));
    assert(!admissible(1e151)&&!admissible(1e-151)&&!admissible(INFINITY));
    puts("PASS Data moments: offset, cancellation, tiny values, SD/uA, missing and exact-zero uB, finite domain");
}
