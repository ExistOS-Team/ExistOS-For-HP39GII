#pragma once
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <new>
// Real, single-sided rectangular-window amplitude spectrum. Units: cycles
// per X-unit, same amplitude units as Y. No automatic gap-fill/detrending.
namespace lab_spectrum {
enum class Status:uint8_t {OK,Count,Incomplete,Spacing,Range,Memory,Stopped};
struct alignas(double) View{
 double df;uint16_t n,peak,bin,revision;uint8_t xc,yc;bool ac;
 double* values(){return reinterpret_cast<double*>(this+1);}
 const double* values()const{return reinterpret_cast<const double*>(this+1);}
 unsigned bins()const{return n/2+1;}
 double freq(unsigned k)const{return df*k;}
};
__attribute__((noinline)) inline Status computeRealFftInPlace(double *a,unsigned n,double scale,bool(*stop)(),unsigned *out_peak=nullptr){
 for(unsigned len=2;len<=n;len*=2){
  if(stop&&stop())return Status::Stopped;
  const unsigned half=len/2;const double angle=-6.28318530717958647692528676656/len;
  const double wr=cos(angle),wi=sin(angle);double cr=1,ci=0;
  for(unsigned j=0;j<half;++j){
   for(unsigned i=j;i<n;i+=len){
    const unsigned f=2*i,g=2*(i+half);const double ar=a[f],ai=a[f+1],br=a[g],bi=a[g+1];
    const double tr=cr*br-ci*bi,ti=ci*br+cr*bi;
    a[f]=ar+tr;a[f+1]=ai+ti;a[g]=ar-tr;a[g+1]=ai-ti;
   }
   const double nr=cr*wr-ci*wi;ci=ci*wr+cr*wi;cr=nr;
  }
 }
 double maxAC=0;unsigned peak=0;
 for(unsigned k=0;k<=n/2;++k){
  const double amp=hypot(a[2*k],a[2*k+1])*(k&&k<n/2?2./n:1./n)*scale;
  if(!std::isfinite(amp))return Status::Range;
  a[k]=amp;if(k&&amp>maxAC){peak=k;maxAC=amp;}
 }
 if(out_peak)*out_peak=peak;
 return Status::OK;
}
template<class B> __attribute__((noinline)) Status analyze(const B& b,View*&out,unsigned &bad,bool(*stop)()){
 out=nullptr;bad=0;const unsigned n=b.n;
 if(n<8||n>256||(n&(n-1)))return Status::Count;
 double scale=0;
 for(unsigned i=0;i<n;++i){
  if(!(i&15)&&stop&&stop())return Status::Stopped;
  const double x=b.value(i,b.xcol),y=b.value(i,b.ycol);bad=i+1;
  if(!std::isfinite(x)||!std::isfinite(y))return Status::Incomplete;
  if(fabs(x)>1e150||fabs(y)>1e150||(x&&fabs(x)<1e-150)||(y&&fabs(y)<1e-150))return Status::Range;
  scale=fmax(scale,fabs(y));
 }
 double prev=b.value(0,b.xcol);const double dt=(b.value(n-1,b.xcol)-prev)/(n-1);
 for(unsigned i=1;i<n;++i){const double x=b.value(i,b.xcol);
  if(!(x>prev)||!(dt>0)||fabs((x-prev)-dt)>dt*1e-6){bad=i+1;return Status::Spacing;}prev=x;
 }
 bad=0;const double df=(1./n)/dt;
 if(!std::isfinite(df)||df<=0||!std::isfinite(df*(n/2)))return Status::Range;
 void *mem=malloc(sizeof(View)+2*n*sizeof(double));if(!mem)return Status::Memory;
 View *v=new(mem)View{};double *a=v->values();
 for(unsigned i=0,j=0;i<n;++i){
  a[2*j]=scale?b.value(i,b.ycol)/scale:0.;a[2*j+1]=0;
  unsigned h=n/2;while(h&&(j&h)){j^=h;h>>=1;}j^=h;
 }
 unsigned peak=0;
 const Status st=computeRealFftInPlace(a,n,scale,stop,&peak);
 if(st!=Status::OK){free(v);return st;}
 v->df=df;v->n=n;v->revision=b.revision;v->xc=b.xcol;v->yc=b.ycol;
 v->peak=uint16_t(peak);v->ac=v->peak!=0;v->bin=v->peak;
 // The magnitude bins overwrite the already-consumed complex values.
 // A failing shrink does not discard a valid transform or its owner.
 if(void*q=realloc(v,sizeof(View)+v->bins()*sizeof(double)))v=static_cast<View*>(q);
 out=v;return Status::OK;
}
}
