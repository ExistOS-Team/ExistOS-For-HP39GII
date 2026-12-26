#pragma once
#include "CalcDataOverlay.h"
#include <cmath>
#include <stdint.h>
namespace calc_toolplot {
enum class Kind:uint8_t{Histogram,Box,ODE,Phase};
struct Snapshot {
 Kind kind=Kind::Histogram;
 bool active=false,trace=true;
 uint8_t page=0,previous=0,point=0,count=0,col=0;
 uint16_t n=0,missing=0,revision=0;
 calc_data::Bounds fit{},view{};
 // Mutually exclusive geometry: at most 24 actual RK4 points or 16
 // histogram bins and a five-number box. No user graph object is replaced.
 union {struct{float x[24],y[24];} path;struct{double low,high,quantile[5];uint16_t bins[16];} distribution;};
 Snapshot():distribution{}{}
 unsigned rows() const{return kind==Kind::Box?5:count;}
 bool pathKind()const{return kind==Kind::ODE||kind==Kind::Phase;}
 bool locate(unsigned i,double &x,double &y)const{
  if(i>=rows())return false;
  if(pathKind()){x=path.x[i];y=path.y[i];}
  else if(kind==Kind::Box){x=distribution.quantile[i];y=0.5;}
  else{x=distribution.low+(distribution.high-distribution.low)*(double(i)+.5)/count;y=distribution.bins[i];}
  return std::isfinite(x)&&std::isfinite(y);
 }
 bool fitPath(const float *x,const float*y,unsigned n0,bool phase){
  if(!x||!y||n0<2||n0>24)return false;
  double xl=INFINITY,xh=-INFINITY,yl=INFINITY,yh=-INFINITY;
  for(unsigned i=0;i<n0;++i){
   if(!std::isfinite(x[i])||!std::isfinite(y[i]))return false;
   xl=std::fmin(xl,x[i]);xh=std::fmax(xh,x[i]);yl=std::fmin(yl,y[i]);yh=std::fmax(yh,y[i]);
  }
  if(!calc_data::fitAxis(xl,xh,256,fit.xmin,fit.xmax)||!calc_data::fitAxis(yl,yh,98,fit.ymin,fit.ymax))return false;
  kind=phase?Kind::Phase:Kind::ODE;count=uint8_t(n0);n=n0;
  for(unsigned i=0;i<n0;++i){path.x[i]=x[i];path.y[i]=y[i];}
  view=fit;return true;
 }
 double edge(unsigned i)const{return distribution.low+(distribution.high-distribution.low)*double(i)/count;}
 bool fitDistribution(bool box,unsigned c,unsigned used,unsigned miss,double low,double q1,double median,double q3,double high){
  if(!used||used>256||c>=4||!std::isfinite(low)||!std::isfinite(high)||!(high>=low))return false;
  kind=box?Kind::Box:Kind::Histogram;col=c;n=used;missing=miss;
  if(!calc_data::fitAxis(low,high,256,fit.xmin,fit.xmax))return false;
  distribution.low=low;distribution.high=high;
  distribution.quantile[0]=low;distribution.quantile[1]=q1;distribution.quantile[2]=median;distribution.quantile[3]=q3;distribution.quantile[4]=high;
  if(box){count=5;fit.ymin=0;fit.ymax=1;view=fit;return true;}
  // Equal-bin histogram; the last bin includes its upper endpoint.
  if(!(high>low)){distribution.low=fit.xmin;distribution.high=fit.xmax;count=1;}
  else count=uint8_t(std::fmin(16.,std::ceil(std::sqrt(double(used)))));
  for(unsigned i=0;i<16;++i)distribution.bins[i]=0;
  return count&&std::isfinite(distribution.high-distribution.low);
 }
 bool push(double v){
  if(kind!=Kind::Histogram||!std::isfinite(v)||v<distribution.low||v>distribution.high)return false;
  unsigned i=unsigned((v-distribution.low)/(distribution.high-distribution.low)*count);
  if(i>=count)i=count-1;
  ++distribution.bins[i];return true;
 }
 bool finishHistogram(){
  if(kind!=Kind::Histogram||!count)return false;
  unsigned peak=0,total=0;
  for(unsigned i=0;i<count;++i){if(distribution.bins[i]>peak)peak=distribution.bins[i];total+=distribution.bins[i];}
  if(total!=n||!peak)return false;
  // Frequency is integral: use an integral upper axis mark, not 2.3 counts.
  fit.ymin=0;fit.ymax=std::ceil(peak*1.15);view=fit;return true;
 }
};
static_assert(sizeof(Snapshot)<=320,"one bounded tool graph snapshot");
}
