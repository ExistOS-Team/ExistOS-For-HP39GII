#pragma once
#include "CalcLabModel.h"
#include "CalcLabSummary.h"
#include <new>
namespace lab_book {
struct Comparison {double r2=NAN,rmse=NAN;bool valid=false;};
struct StudyResults {
 Comparison fits[lab_model::modelCount]{}; ColumnSummary summary{};
 double unmaskedR2=NAN;
 uint16_t compareRev=0,summaryRev=0,unmaskedRev=0,paired=0;
 uint8_t summaryCol=255,unmaskedModel=255; bool compareReady=false,summaryReady=false,unmaskedReady=false;
};
} // lab_book
#include "CalcLabComparison.h"
#include "CalcLabQrComparison.h"
namespace lab_book {
// Compare the SAME finite X/Y pairs. Fit-space transformed models are still
// judged by prediction residuals in original Y. Origin uses centered SST here.
template<class B> bool compareFits(const B &b,StudyResults &s,bool (*stop)()){
 if(b.dirty||b.loadBlocked)return false;
 s.compareReady=false;lab_model::Moments common{};compare_detail::Extent extent;
 for(unsigned i=0;i<b.n;++i)if(!lab_model::rowExcluded(b,i,false)&&std::isfinite(b.value(i,b.xcol))&&std::isfinite(b.value(i,b.ycol))){
  const double x=b.value(i,b.xcol),y=b.value(i,b.ycol);if(!lab_model::admissible(x)||!lab_model::admissible(y))return false;common.add(y);extent.add(x,y);
 }
 const double norm=common.residualNorm();s.paired=common.used;
 for(auto &out:s.fits)out=Comparison{};
 unsigned fallback;if(!compare_detail::calculate(b,extent,common.used,norm,s.fits,stop,fallback)||!compare_detail::precise(b,extent,common.used,norm,s.fits,stop,fallback))return false;
 for(unsigned i=0;i<lab_model::modelCount;++i){
  if(stop&&stop())return false;
  if(!compare_detail::bit(fallback,i))continue;
  const auto m=lab_model::Model(i);auto f=lab_model::fit(b,b.xcol,b.ycol,m,false);auto &out=s.fits[i];out=Comparison{};
  if(!f.valid||f.used!=common.used)continue;
  out.r2=f.r2;
  if(lab_model::throughOrigin(m)){const double ratio=norm>0?f.rmse/norm*sqrt(double(f.used)):NAN;out.r2=1-ratio*ratio;}
  out.rmse=f.rmse;out.valid=true;
 }
 if(stop&&stop())return false;
 s.compareReady=true;s.compareRev=b.revision;return true;
}
// Missing pairs divide physical rows into independent continuous segments.
// Never sort, compact, interpolate across gaps, or overwrite a source column.
enum class CalculusStatus:uint8_t{Ready,Domain,Order,NoSamples,Stopped};
template<class B> CalculusStatus calculus(const B &b,unsigned xc,unsigned yc,bool integral,double *dst,unsigned &bad,unsigned &missing,bool (*stop)()){
 bad=missing=0;unsigned end=0;
 auto pair=[&](unsigned i){return std::isfinite(b.value(i,xc))&&std::isfinite(b.value(i,yc));};
 auto output=[&](unsigned i,double v){if(!lab_model::admissible(v)){bad=i+1;return false;}dst[i]=v;return true;};
 for(unsigned i=0;i<b.n;++i)dst[i]=NAN;
 while(end<b.n){
  if(stop&&stop())return CalculusStatus::Stopped;
  if(!pair(end)){++end;continue;}
  const unsigned first=end++;int sign=0;
  for(unsigned i=first;;++i){
   if(!lab_model::admissible(b.value(i,xc))||!lab_model::admissible(b.value(i,yc))){bad=i+1;return CalculusStatus::Domain;}
   if(i>first){const double h=b.value(i,xc)-b.value(i-1,xc);const int d=h>0?1:h<0?-1:0;if(!d||(sign&&d!=sign)){bad=i+1;return CalculusStatus::Order;}sign=d;}
   if(!(i&31)&&stop&&stop())return CalculusStatus::Stopped;
   if(end>=b.n||!pair(end))break;++end;
  }
  if(integral){
   summary_detail::Sum sum;dst[first]=0.;
   for(unsigned i=first+1;i<end;++i){
    if(!(i&31)&&stop&&stop())return CalculusStatus::Stopped;
    const double v=(b.value(i,xc)-b.value(i-1,xc))*(.5*b.value(i-1,yc)+.5*b.value(i,yc));
    if(!std::isfinite(v)||!sum.addChecked(v)||!output(i,sum.get())){bad=i+1;return CalculusStatus::Domain;}
   }
  }else if(end-first>1){
   auto slope=[&](unsigned i){return (b.value(i+1,yc)-b.value(i,yc))/(b.value(i+1,xc)-b.value(i,xc));};
   double left=slope(first);if(!output(first,left))return CalculusStatus::Domain;
   for(unsigned i=first+1;i+1<end;++i){
    if(!(i&31)&&stop&&stop())return CalculusStatus::Stopped;
    const double right=slope(i),h0=b.value(i,xc)-b.value(i-1,xc),h1=b.value(i+1,xc)-b.value(i,xc);
    const double v=(h1/(h0+h1))*left+(h0/(h0+h1))*right;if(!output(i,v))return CalculusStatus::Domain;left=right;
   }
   if(!output(end-1,left))return CalculusStatus::Domain;
  }
 }
 for(unsigned i=0;i<b.n;++i)if(!std::isfinite(dst[i]))++missing;
 return missing==b.n?CalculusStatus::NoSamples:CalculusStatus::Ready;
}
}
