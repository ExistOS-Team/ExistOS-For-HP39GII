#pragma once
// Shared normalized sufficient statistics for the comparison (not the
// editable, high-precision QR/SE/replicate report). Only the small batch
// scratch is owned here. Never cache transformed worksheet values in Book.
namespace lab_book { namespace compare_detail {
using lab_model::Model;
enum : unsigned { Lin=0, Quad=1, Cubic=2, Log=3, Exp=4, Power=5, Origin=6, All=127 };
struct Extent {
 double xmin=HUGE_VAL,xmax=-HUGE_VAL,ymin=HUGE_VAL,ymax=-HUGE_VAL;
 void add(double x,double y){if(x<xmin)xmin=x;if(x>xmax)xmax=x;if(y<ymin)ymin=y;if(y>ymax)ymax=y;}
};
struct Axis {
 double mid,inv;
 void init(double lo,double hi){mid=lo*.5+hi*.5;const double span=fmax(mid-lo,hi-mid);inv=span>0?1/span:0;}
 double map(double x)const{return (x-mid)*inv;}
};
struct Batch {
 Axis x,lx;double ys,yi,xi,lnymid;
 double coef[7][4],ss[7];
 // <= 14 input moments beyond the four polynomial cross-products.
 double power[7],y[4],u,u2,uy,z,tz,uz,ox2,oxy;
 unsigned valid,fallback;
};
inline bool bit(unsigned bits,unsigned k){return (bits&(1u<<k))!=0;}
inline void ref(Batch &w,unsigned k){w.fallback|=1u<<k;w.valid&=~(1u<<k);}
inline unsigned degree(unsigned k){return k==Cubic?3:k==Quad?2:1;}
// One LDL^T factorization for the three nested polynomial spaces. We never
// classify a weak pivot as an invalid model: independently rank-revealing
// QR still gets the final say. No explicit matrix inverse or SSE subtraction.
__attribute__((noinline)) inline void polys(Batch &w,unsigned n){
 double l[4][4]{},d[4],rhs[4];unsigned rank=0;
 for(unsigned i=0;i<4;++i){
  double di=w.power[2*i],v=w.y[i];
  for(unsigned k=0;k<i;++k){di-=l[i][k]*l[i][k]*d[k];v-=l[i][k]*rhs[k];}
  if(!(di>=n*.00025))break;
  d[i]=di;rhs[i]=v;++rank;
  for(unsigned j=i+1;j<4;++j){
   double t=w.power[i+j];for(unsigned k=0;k<i;++k)t-=l[i][k]*l[j][k]*d[k];
   l[j][i]=t/di;
  }
 }
 for(unsigned m=0;m<=Cubic;++m){
  unsigned p=degree(m)+1;
  if(p>rank){ref(w,m);continue;}
  for(int j=int(p)-1;j>=0;--j){double t=rhs[j]/d[j];for(unsigned k=j+1;k<p;++k)t-=l[k][j]*w.coef[m][k];w.coef[m][j]=t;}
 }
}
inline void line(Batch &w,unsigned k,unsigned n,double x,double xx,double y,double xy){
 const double xm=x/n,den=xx-x*xm;
 if(!(den>=n*.00025)){ref(w,k);return;}
 const double b=(xy-xm*y)/den;w.coef[k][0]=(y-b*x)/n;w.coef[k][1]=b;
}
// Return false only on cancellation. 'fallback' is a per-model decision;
// missing/invalid domains are NOT eligible for selective row deletion.
template<class B> __attribute__((noinline)) bool calculate(const B &b,const Extent &e,unsigned n,
        double norm,Comparison *out,bool (*stop)(),unsigned &fallback){
 fallback=All;
 const double ys=fmax(fabs(e.ymin),fabs(e.ymax));
 if(n<12||!(e.xmax>e.xmin)||!(ys>=1e-120&&ys<=1e120)||(e.ymax-e.ymin)<1e-5*ys||
    (e.xmin>0&&e.xmin<e.xmax*1e-12))return true;
 const bool lx=e.xmin>0,ly=e.ymin>0;
 // Only while F2 is running: one bounded 400-ish byte record and, for
 // positive X, one binary64 transform per physical row. OOM takes QR.
 void *raw=malloc(sizeof(Batch)+(lx?b.n*sizeof(double):0));
 if(!raw){fallback|=128u;return true;} // no scratch: retain streaming QR and its exact rounding
 struct Free{void *p;~Free(){free(p);}} owner{raw};
 Batch &w=*new(raw) Batch{};
 double*cache=reinterpret_cast<double*>(&w+1);
 w.ys=ys;w.yi=1/ys;w.xi=1/fmax(fabs(e.xmin),fabs(e.xmax));
 w.x.init(e.xmin,e.xmax);if(lx)w.lx.init(log(e.xmin),log(e.xmax));
 if(ly)w.lnymid=.5*log(e.ymin)+.5*log(e.ymax);
 w.valid=7|(1u<<Origin)|(ly?1u<<Exp:0)|(lx&&w.lx.inv?1u<<Log:0)|(lx&&ly&&w.lx.inv?1u<<Power:0);
 for(unsigned i=0;i<b.n;++i){
  if(!(i&31)&&stop&&stop())return false;
  if(lab_model::rowExcluded(b,i,false))continue;
  const double x=b.value(i,b.xcol),y=b.value(i,b.ycol);
  if(!std::isfinite(x)||!std::isfinite(y))continue;
  const double t=w.x.map(x),v=y*w.yi,ox=x*w.xi;
  w.ox2+=ox*ox;w.oxy+=ox*v;
  double p=t;w.y[0]+=v;
  for(unsigned j=1;j<=6;++j){w.power[j]+=p;if(j<4)w.y[j]+=p*v;if(j!=6)p*=t;}
  double u=0;if(lx){u=w.lx.map(log(x));cache[i]=u;w.u+=u;w.u2+=u*u;w.uy+=u*v;}
  if(ly){const double z=log(y)-w.lnymid;w.z+=z;w.tz+=t*z;if(lx)w.uz+=u*z;}
 }
 w.power[0]=n;polys(w,n);
 if(bit(w.valid,Log))line(w,Log,n,w.u,w.u2,w.y[0],w.uy);
 if(ly)line(w,Exp,n,w.power[1],w.power[2],w.z,w.tz);
 if(bit(w.valid,Power))line(w,Power,n,w.u,w.u2,w.z,w.uz);
 if(w.ox2>0)w.coef[Origin][1]=w.oxy/w.ox2;else ref(w,Origin);
 for(unsigned i=0;i<b.n;++i){
  if(!(i&31)&&stop&&stop())return false;
  if(lab_model::rowExcluded(b,i,false))continue;
  const double x=b.value(i,b.xcol),y=b.value(i,b.ycol);
  if(!std::isfinite(x)||!std::isfinite(y))continue;
  const double t=w.x.map(x),u=lx?cache[i]:0;
  for(unsigned m=0;m<7;++m){
   if(!bit(w.valid,m))continue;
   const double *a=w.coef[m];double f=0;
   if(m==Origin)f=(a[1]*(x*w.xi))*w.ys;
   else{
    const double v=(m==Log||m==Power)?u:t;
    unsigned j=degree(m);f=a[j];while(j--)f=f*v+a[j];
    f=m==Exp||m==Power?exp(f+w.lnymid):f*w.ys;
   }
   const double er=y-f;
   // A boundary rounded by these moments must not independently decide
   // admissibility. Defer borderline predictions and subnormal squares.
   if(!std::isfinite(f)||fabs(f)>=1e150*(1-1e-12)||(!f&&w.ys<1e-100)||
      (f&&fabs(f)<=1e-150*(1+1e-12))||(er&&fabs(er)<1e-150)){ref(w,m);continue;}
   w.ss[m]+=er*er;
  }
 }
 const double sqrtN=sqrt(double(n));
 for(unsigned m=0;m<7;++m)if(bit(w.valid,m)){
  const double err=sqrt(w.ss[m]);
  // Below the resolution of normal equations, even rounding noise in a
  // perfect fit would be displayed as a real RMSE. Retain QR's answer.
  if(err<=w.ys*sqrtN*1e-10){ref(w,m);continue;}
  const double ratio=norm>0?err/norm:NAN;out[m].r2=1-ratio*ratio;
  out[m].rmse=err/sqrtN;out[m].valid=true;
 }
 fallback=w.fallback;return true;
}
} }
