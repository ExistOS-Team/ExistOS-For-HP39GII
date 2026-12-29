#pragma once
#include "CalcCenteredMoments.h"
#include <cmath>
#include <cfloat>
#include <cstdint>

// Column descriptions for up to 256 observations. Caller supplies the existing
// scratch vector of finite values; no extra heap, no recursion.
namespace lab_book {
struct ColumnSummary {
    unsigned n=0,missing=0;
    double mean=NAN,sd=NAN,low=NAN,q1=NAN,median=NAN,q3=NAN,high=NAN,sum=NAN;
};
namespace summary_detail {
inline void sift(double* a,unsigned root,unsigned size){
    double top=a[root];unsigned child=2*root+1;
    while(child<size){
        if(child+1<size && a[child]<a[child+1])++child;
        if(a[child]<=top)break;
        a[root]=a[child];root=child;child=2*root+1;
    }
    a[root]=top;
}
inline void sort(double* a,unsigned n){
    // Time, position, scan and calibration columns are often monotonic. On
    // ARM soft floats, heap-sorting an already ordered 256-row run costs far
    // more than checking it. Equal runs are sorted in either direction.
    unsigned i=1;while(i<n && a[i]==a[i-1])++i;
    if(i>=n)return;
    if(a[i]>a[i-1]){
        while(++i<n && a[i]>=a[i-1]){}
        if(i==n)return;
    }else{
        while(++i<n && a[i]<=a[i-1]){}
        if(i==n){
            for(unsigned j=0;j<n/2;++j){double v=a[j];a[j]=a[n-1-j];a[n-1-j]=v;}
            return;
        }
    }
    for(unsigned i=n/2;i;i--)sift(a,i-1,n);
    for(unsigned end=n;end>1;){
        --end;double t=a[0];a[0]=a[end];a[end]=t;
        sift(a,0,end);
    }
}
using calc_stats::Sum;
using calc_stats::midpoint;
template<bool Scaled> inline double sampleSD(const double *values,unsigned n,double center,double spread){
    calc_stats::CenteredMoments moments;
    for(unsigned i=0;i<n;++i){double x=values[i]-center;if(Scaled)x/=spread;moments.addDeviation(x);}
    moments.center(n);
    for(unsigned i=0;i<n;++i){double x=values[i]-center;if(Scaled)x/=spread;moments.addSquare(x);}
    const double sd=moments.sd(n);return Scaled?sd*spread:sd;
}
}
inline void describe(double* values,ColumnSummary& out){
    using namespace summary_detail;
    const unsigned n=out.n;if(!n)return;
    sort(values,n);
    out.low=values[0];out.high=values[n-1];out.q1=values[(n-1)/4];out.q3=values[(3*n-1)/4];
    out.median=midpoint(values[(n-1)/2],values[n/2]);
    // All x integral and |x|<=2^18, n<=256. Every intermediate n*sum(x²)
    // and sum(x)^2 is <=2^52, computed in signed int64 and exactly
    // representable as double before the final division and square root.
    if(n<=256 && out.low>=-262144. && out.high<=262144.){
        int64_t sum=0,squares=0;unsigned i=0;
        for(;i<n;++i){const int32_t x=static_cast<int32_t>(values[i]);if(double(x)!=values[i])break;sum+=x;squares+=int64_t(x)*x;}
        if(i==n){
            out.sum=double(sum);out.mean=double(sum)/n;
            if(n>=2){const int64_t numerator=int64_t(n)*squares-sum*sum;out.sd=sqrt(double(numerator)/double(n*(n-1)));}
            return;
        }
    }
    // Cancel opposite signs before large partial sums can overflow, while
    // retaining tiny observations (global scaling can round them to zero).
    Sum raw;unsigned l=0,r=n;bool overflow=false;
    if(n<=256 && out.low>=-DBL_MAX/512 && out.high<=DBL_MAX/512){
        while(l<r){double x=raw.value>0?values[l++]:values[--r];raw.add(x);}
    }else{
        while(l<r){double x=raw.value>0?values[l++]:values[--r];if(!raw.addChecked(x)){overflow=true;break;}}
    }
    if(!overflow && std::isfinite(raw.get())){out.sum=raw.get();out.mean=out.sum/n;}
    else{
        const double scale=fmax(fabs(out.low),fabs(out.high));
        Sum normalized;for(unsigned i=0;i<n;++i)normalized.addChecked(values[i]/scale);
        out.mean=(normalized.get()/n)*scale;
        out.sum=normalized.get()*scale; // inf is distinguished from missing in the view
    }
    if(n<2)return;
    const double center=midpoint(out.low,out.high);
    const double spread=fmax(fabs(out.low-center),fabs(out.high-center));
    if(!spread){out.sd=0;return;}
    // n<=256; |x-center|<=spread, |centered dev|<=2*spread. Even sum of
    // squared deviations at upper bound is <=2^1010. At lower bound,
    // the extreme observation separation ensures the dominant variance
    // remains normal (individual negligible contributions may underflow).
    // Outside these bounds preserve the normalized path for extremes.
    const double safeMin=3.0549363634996046821e-151; // 2^-500
    const double safeMax=3.2733906078961418700e150;  // 2^500
    if(n<=256 && spread>=safeMin && spread<=safeMax){
        out.sd=sampleSD<false>(values,n,center,spread);return;
    }
    out.sd=sampleSD<true>(values,n,center,spread);
    // For TWO observations SD is |hi-lo|/sqrt(2). Near binary64's upper
    // limit, rounding sqrt(2) first can falsely print OVF. Detect the
    // finite/overflow boundary exactly, without first subtracting hi-lo,
    // squaring large values or changing the hot ordinary/integer paths.
    // Any pair that can overflow must straddle zero with both magnitudes
    // >=2^1022. Here each magnitude is an exact integer in 2^970 units.
    // The binary64 rounding midpoint above DBL_MAX is (2^54-1)*2^970.
    // Its threshold span in those units is sqrt(2)*(2^54-1), irrational;
    // floor is isqrt(2*(2^54-1)^2) below. The positive sum fits in 55 bits.
    if(n==2 && out.low<=-0x1p1022 && out.high>=0x1p1022){
        const uint64_t units=uint64_t((-out.low)*0x1p-970)+uint64_t(out.high*0x1p-970);
        if(units>UINT64_C(25476206690103088))out.sd=HUGE_VAL;
        else if(!std::isfinite(out.sd))out.sd=DBL_MAX;
    }
}
}
