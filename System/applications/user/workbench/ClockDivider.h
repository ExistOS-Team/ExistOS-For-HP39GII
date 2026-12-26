#pragma once
#include <math.h>
#include <stdint.h>
namespace study { namespace clock_divider {
// Search in *frequency error*, not distance to the ideal counter.
// With n<=d<=n+1 the crossover is n+n/(2n+1). Equal errors choose n.
struct Result {uint32_t ticks,high; double actual,error;};
inline bool best(double base,double hz,uint32_t max,bool clampLow,Result &r){
    if(!(base>0&&hz>0)||!isfinite(base)||!isfinite(hz)||!max)return false;
    const double d=base/hz;
    if(!isfinite(d)||d>double(max)||(!clampLow&&d<1))return false;
    uint32_t n=d<1?1:static_cast<uint32_t>(d);
    if(n<max&&d-double(n)>double(n)/(2.*n+1.))++n;
    const double actual=base/double(n),error=100.*((actual-hz)/hz);
    if(!(actual>0)||!isfinite(actual)||!isfinite(error))return false;
    r={n,0,actual,error};return true;
}
inline bool uart(double mhz,double baud,bool over8,Result &r){
    return best(mhz*1e6/(over8?8.:16.),baud,UINT32_MAX,true,r);
}
// Generic 16-bit edge-aligned up-counter, one period = TOP+1 ticks.
// High ticks == period denotes always-high, not a claim that every MCU
// accepts that value in a 16-bit compare register. No automatic PSC search.
inline bool timer(double mhz,double hz,double prescale,double duty,Result &r){
    if(!(prescale>=1&&prescale<=65536)||floor(prescale)!=prescale||!(duty>=0&&duty<=100))return false;
    if(!best(mhz*1e6/prescale,hz,65536U,false,r))return false;
    r.high=static_cast<uint32_t>(floor(double(r.ticks)*duty*.01+.5));return true;
}
} }
