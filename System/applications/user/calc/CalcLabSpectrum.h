#pragma once
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <new>
// Real, single-sided rectangular-window amplitude spectrum. Units: cycles
// per X-unit, same amplitude units as Y. No automatic gap-fill/detrending.
namespace lab_spectrum {
enum class Status:uint8_t {OK,Count,Incomplete,Spacing,Range,Memory,Stopped};
enum class Window:uint8_t {Rect=0,Hann=1,Hamming=2};
struct alignas(double) View{
 double df;uint16_t n,peak,bin,revision;uint8_t xc,yc;bool ac;uint8_t win;
 double* values(){return reinterpret_cast<double*>(this+1);}
 const double* values()const{return reinterpret_cast<const double*>(this+1);}
 unsigned bins()const{return n/2+1;}
 double freq(unsigned k)const{return df*k;}
};
static_assert(sizeof(View)==24,"View size");
#if defined(HP39_SHARED_NUMERIC_KERNELS) && !defined(HP39_DEFINE_SPECTRUM_KERNEL)
double windowWeight(Window w,unsigned i,unsigned n);
Status computeRealFftInPlace(double *a,unsigned n,double scale,bool(*stop)(),unsigned *out_peak=nullptr);
#else
#ifdef HP39_DEFINE_SPECTRUM_KERNEL
#define HP39_SPEC_LINK
#else
#define HP39_SPEC_LINK inline
#endif
HP39_SPEC_LINK double windowWeight(Window w,unsigned i,unsigned n){
 if(w==Window::Rect)return 1.0;
 const double c=cos(6.28318530717958647692528676656*double(i)/double(n));
 return w==Window::Hann?(1.0-c):(1.0-(0.46/0.54)*c); // coherent-gain normalized
}
// Real-input half-length radix-2 FFT operating in-place on M=n/2 complex pairs
// (n doubles total: a[2*j]=y[2*i]/scale, a[2*j+1]=y[2*i+1]/scale, bit-reversed).
// Writes n/2+1 single-sided amplitudes into a[0..n/2].
__attribute__((noinline)) HP39_SPEC_LINK Status computeRealFftInPlace(double *a,unsigned n,double scale,bool(*stop)(),unsigned *out_peak=nullptr){
 const unsigned m=n/2;
 for(unsigned len=2;len<=m;len*=2){
  if(stop&&stop())return Status::Stopped;
  const unsigned half=len/2;const double angle=-6.28318530717958647692528676656/double(len);
  const double wr=cos(angle),wi=sin(angle);double cr=1.0,ci=0.0;
  for(unsigned j=0;j<half;++j){
   for(unsigned i=j;i<m;i+=len){
    const unsigned f=2*i,g=2*(i+half);const double ar=a[f],ai=a[f+1],br=a[g],bi=a[g+1];
    const double tr=cr*br-ci*bi,ti=ci*br+cr*bi;
    a[f]=ar+tr;a[f+1]=ai+ti;a[g]=ar-tr;a[g+1]=ai-ti;
   }
   const double nr=cr*wr-ci*wi;ci=ci*wr+cr*wi;cr=nr;
  }
 }
 if(stop&&stop())return Status::Stopped;
 const double invN=1.0/double(n),invN2=2.0*invN;
 const double dc_amp=fabs(a[0]+a[1])*invN*scale;
 const double nyq_amp=fabs(a[0]-a[1])*invN*scale;
 const double half_re=a[m],half_im=a[m+1];
 const double half_amp=sqrt(half_re*half_re+half_im*half_im)*invN2*scale;
 const double angle=-6.28318530717958647692528676656/double(n);
 const double wr=cos(angle),wi=sin(angle);double cr=wr,ci=wi;
 for(unsigned k=1;k<m/2;++k){
  const unsigned f=2*k,g=2*(m-k);
  const double zr1=a[f],zi1=a[f+1],zr2=a[g],zi2=a[g+1];
  const double er=0.5*(zr1+zr2),ei=0.5*(zi1-zi2);
  const double or_=0.5*(zi1+zi2),oi=0.5*(zr2-zr1);
  const double tr=cr*or_-ci*oi,ti=cr*oi+ci*or_;
  const double xr1=er+tr,xi1=ei+ti,xr2=er-tr,xi2=ti-ei;
  a[f]=sqrt(xr1*xr1+xi1*xi1)*invN2*scale;
  a[g]=sqrt(xr2*xr2+xi2*xi2)*invN2*scale;
  const double nr=cr*wr-ci*wi;ci=ci*wr+cr*wi;cr=nr;
 }
 a[m]=half_amp;
 for(unsigned k=1;k<m;++k)a[k]=a[2*k];
 a[0]=dc_amp;a[m]=nyq_amp;
 double maxAC=0.0;unsigned peak=0;
 for(unsigned k=0;k<=m;++k){
  if(!std::isfinite(a[k]))return Status::Range;
  if(k&&a[k]>maxAC){peak=k;maxAC=a[k];}
 }
 if(out_peak)*out_peak=peak;
 return Status::OK;
}
#undef HP39_SPEC_LINK
#endif
template<class B> __attribute__((noinline)) Status analyze(const B& b,View*&out,unsigned &bad,bool(*stop)(),Window win=Window::Rect){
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
 const unsigned m=n/2;
 for(unsigned i=0,j=0;i<m;++i){
  const double y0=scale?(b.value(2*i,b.ycol)*windowWeight(win,2*i,n))/scale:0.0;
  const double y1=scale?(b.value(2*i+1,b.ycol)*windowWeight(win,2*i+1,n))/scale:0.0;
  a[2*j]=y0;a[2*j+1]=y1;
  unsigned h=m/2;while(h&&(j&h)){j^=h;h>>=1;}j^=h;
 }
 unsigned peak=0;
 const Status st=computeRealFftInPlace(a,n,scale,stop,&peak);
 if(st!=Status::OK){free(v);return st;}
 v->df=df;v->n=n;v->revision=b.revision;v->xc=b.xcol;v->yc=b.ycol;v->win=uint8_t(win);
 v->peak=uint16_t(peak);v->ac=v->peak!=0;v->bin=v->peak;
 // The magnitude bins overwrite the already-consumed complex values.
 // A failing shrink does not discard a valid transform or its owner.
 if(void*q=realloc(v,sizeof(View)+v->bins()*sizeof(double)))v=static_cast<View*>(q);
 out=v;return Status::OK;
}
}
