// Host arithmetic stress. Firmware entry-path evidence is separate.
#include "../../System/applications/user/calc/CalcCalibration.h"
#include <cassert>
#include <cstdio>
#include <limits>
#include <random>
using calc_stats::CalStatus;
static void check(double *x,double*y,unsigned n,bool reverse,double q,CalStatus want,double expected=0,double rel=2e-13) {
    CalcStats s{};
    assert(calc_stats::summarize(x,y,n,1,s));
    double got=NAN;
    auto status=calc_stats::calibrate(s,reverse,q,got);
    assert(status==want);
    if(status==CalStatus::Ok||status==CalStatus::Outside)
        assert(got==expected || fabs((got-expected)/(expected?expected:1))<rel);
}
int main() {
    double a[]={1,2,3,4},b[]={2.8,5.2,7.2,8.8};
    check(a,b,4,true,6.8,CalStatus::Ok,2.9);
    double x1[]={1e14,1e14+.25,1e14+.5,1e14+.75}, y1[]={2.0,2.5,3,3.5};
    check(x1,y1,4,false,1e14+.375,CalStatus::Ok,2.75);
    double x2[]={1e-200,2e-200,3e-200}, y2[]={1e200,2e200,3e200};
    check(x2,y2,3,true,2.5e200,CalStatus::Ok,2.5e-200);
    double x3[]={-1e200,0,1e200}, y3[]={-1e-200,0,1e-200};
    check(x3,y3,3,false,5e199,CalStatus::Ok,5e-201);
    double x4[]={1,2,3,4}, y4[]={2,4,4,2};
    check(x4,y4,4,true,3,CalStatus::NoInverse);
    double x5[]={1,1,1},y5[]={1,2,3};
    check(x5,y5,3,false,1,CalStatus::NoFit);
    double x6[]={1,2,3},y6[]={7,7,7};
    check(x6,y6,3,false,5,CalStatus::Outside,7);
    std::mt19937 g(47);
    std::uniform_real_distribution<double> d(-4,4);
    unsigned passed=0;
    for(unsigned i=0;i<400;i++) {
        const unsigned n=3+i%22;
        double x[24],y[24];
        long double xm=0,ym=0;
        for(unsigned j=0;j<n;j++) {
            x[j]=d(g)+j*.1; y[j]=(i%2?-3:3)*x[j]+d(g)*.01;
            xm+=x[j];ym+=y[j];
        }
        xm/=n;ym/=n;
        long double xx=0,xy=0;
        for(unsigned j=0;j<n;j++) {xx+=(x[j]-xm)*(x[j]-xm);xy+=(x[j]-xm)*(y[j]-ym);}
        const double q=double(xm+.01L),want=double(ym+(q-xm)*xy/xx);
        const double r=double(ym+.01L),rev=double(xm+(r-ym)*xx/xy);
        CalcStats s;assert(calc_stats::summarize(x,y,n,1,s));
        for(bool reverse:{false,true}) {
            double got;
            assert(calc_stats::calibrate(s,reverse,reverse?r:q,got)==CalStatus::Ok);
            assert(fabs(got-(reverse?rev:want))<2e-12);
            passed++;
        }
    }
    printf("PASS 7 edge + %u randomized bidirectional comparisons to long double OLS\n",passed);
}
