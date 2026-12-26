#pragma once
#include "CalcResidual.h"
#include "../workbench/ChanceMath.h"
namespace calc_stats {
// Independent replicated observations at exactly equal, known X levels.
// Fit remains the ordinary least-squares line on ALL observed points.
enum class RepStatus:uint8_t { Ok,Levels,Repeats,NoNoise,Near,Range };
struct RepFit {
 double noise=NAN,lack=NAN,f=NAN,p=NAN;
 static constexpr uint16_t noRow=256;
 uint16_t groups=0,rows=0,worst=noRow; // 0..255 are all actual worksheet rows
 uint8_t from=0,focus=2,parameters=2;
 RepStatus state=RepStatus::Range;
 bool help=false;
 double selected()const{return focus==0?noise:focus==1?lack:focus==2?f:p;}
};
static_assert(sizeof(RepFit)<=sizeof(ResidualMap),"diagnostic shares residual scratch");
inline RepFit replicateFit(const CalcStats &s){
 RepFit v;v.rows=s.n;
 if(!s.ySlot||!s.n||s.n>24)return v;
 // Same conservative magnitude domain as the measurement instrument; do
 // not report a spurious zero variance for unrepresentable squared units.
 for(unsigned i=0;i<s.n;++i){double a=std::fabs(s.pair[i][1]);
   if(!std::isfinite(a)||!std::isfinite(s.pair[i][0])||(a&&(a<1e-150||a>1e150)))return v;}
 ResidualMap r{};const bool line=residualBasis(s,r,nullptr);
 double noiseNorm=0,lackNorm=0,worst=-1;
 bool nonzero=false,reliable=false;
 uint32_t visited=0;
 for(unsigned i=0;i<s.n;++i){
  if(visited&(uint32_t(1)<<i))continue;
  ++v.groups;unsigned n=0;double span=0,base=s.pair[i][1];Sum residual{};
  for(unsigned j=i;j<s.n;++j)if(s.pair[i][0]==s.pair[j][0]){
    ++n;visited|=uint32_t(1)<<j;span=std::fmax(span,std::fabs(s.pair[j][1]-base));
    if(line)residual.add(r.at(s,j));}
  if(span){
    Sum change,squares;
    for(unsigned j=i;j<s.n;++j)if(s.pair[i][0]==s.pair[j][0])change.add((s.pair[j][1]-base)/span);
    const double center=change.get()/n;
    for(unsigned j=i;j<s.n;++j)if(s.pair[i][0]==s.pair[j][0]){
       const double d=(s.pair[j][1]-base)/span-center;squares.add(d*d);}
    noiseNorm=std::hypot(noiseNorm,span*std::sqrt(squares.get()));}
  if(line){
    const double mean=residual.get()/n;
    const double size=std::fabs(r.unscale(mean))*std::sqrt(double(n));
    if(!std::isfinite(size))return v;
    lackNorm=std::hypot(lackNorm,size);nonzero|=mean!=0;
    if(mean&&!r.near(mean)&&size>0){reliable=true;if(size>worst){worst=size;v.worst=uint8_t(i);}}
  }
 }
 const int d1=int(v.groups)-2,d2=s.n-v.groups;
 if(d2)v.noise=noiseNorm/std::sqrt(double(d2));
 if(d1>0&&line)v.lack=lackNorm/std::sqrt(double(d1));
 if(d1<=0||!line){v.state=RepStatus::Levels;return v;}
 if(!d2){v.state=RepStatus::Repeats;return v;}
 if(!v.noise){v.state=RepStatus::NoNoise;return v;}
 if((nonzero&&!reliable)||(!r.denominator&&!reliable&&s.y.low!=s.y.high)){
    v.state=RepStatus::Near;return v;}
 const double z=v.lack/v.noise,f=z*z;
 if(!std::isfinite(f)||f>1e290||(!f&&v.lack))return v;
 v.f=f;chance::Distribution law;chance::Tails tails;
 if(!law.init(chance::Law::Fisher,d1,d2)||!law.tails(f,tails)||!(tails.upper>0))return v;
 v.p=tails.upper;v.state=RepStatus::Ok;return v;
}
}
