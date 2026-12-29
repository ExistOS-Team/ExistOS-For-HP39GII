#pragma once
// Stronger fallback for weak pivots / vanishing residuals: use the same
// row-normalized Givens QR as Fit, but share each rotation among nested
// polynomials and all responses with the same X transform. R's leading
// blocks do not depend on later columns. Never subtract two SSE moments.
namespace lab_book {namespace compare_detail {
struct QrFamily {
 double r[4][6];unsigned outputs,p,last;bool raw,log;
};
struct Precise {
 QrFamily f[3];double c[7][4],sq[7],tiny[7],mid[2],span[3],ys[2],originX,originY;unsigned good;
};
template<class B> __attribute__((noinline)) bool precise(const B&b,const Extent&e,unsigned n,double norm,
                                  Comparison*out,bool(*stop)(),unsigned &mask){
 if(!mask||n<12||(mask&128u))return true;
 if(e.xmin<=0)mask&=~((1u<<Log)|(1u<<Power));if(e.ymin<=0)mask&=~((1u<<Exp)|(1u<<Power));
 const bool ux=(mask&((1u<<Log)|(1u<<Power)))!=0;
 void *raw=malloc(sizeof(Precise)+(ux?b.n*sizeof(double):0));if(!raw)return true;
 struct Free{void*p;~Free(){free(p);}} owner{raw};auto&w=*new(raw)Precise{};
 double*logged=reinterpret_cast<double*>(&w+1);
 for(unsigned j=0;j<2;++j){if(j&&!ux)break;
  double lo=j?log(e.xmin):e.xmin,hi=j?log(e.xmax):e.xmax;
  w.mid[j]=lo*.5+hi*.5;w.span[j]=fmax(fabs(lo-w.mid[j]),fabs(hi-w.mid[j]));
 }
 w.span[2]=fmax(fabs(e.xmin),fabs(e.xmax));w.ys[0]=fmax(fabs(e.ymin),fabs(e.ymax));if(!w.ys[0])w.ys[0]=1;
 if(e.ymin>0){w.ys[1]=fmax(fabs(log(e.ymin)),fabs(log(e.ymax)));if(!w.ys[1])w.ys[1]=1;}
 const unsigned bases[]={7,1u<<Log,1u<<Origin},logs[]={1u<<Exp,1u<<Power,0};
 for(unsigned g=0;g<3;++g){auto &f=w.f[g];if(!w.span[g])continue;
  f.outputs=mask&(bases[g]|logs[g]);f.raw=(f.outputs&bases[g])!=0;f.log=(f.outputs&logs[g])!=0;
  f.p=g==2?1u:bit(f.outputs,Cubic)?4u:bit(f.outputs,Quad)?3u:2u;f.last=f.p+(f.raw&&f.log);
 }
 // A nearly constant nonzero response and a wide range of X guarantee a
 // non-negligible through-origin residual. Its single normalized coefficient
 // is well-conditioned (some |X/max| = 1); keep QR for narrow axes/perfect fits.
 const bool lineOrigin=w.f[2].outputs&&w.ys[0]>=1e-120&&w.ys[0]<=1e120
   &&(e.ymax-e.ymin)<1e-5*w.ys[0]&&(e.xmax-e.xmin)>=.1*w.span[2];
 double diag=0;
 for(unsigned i=0;i<b.n;++i){
  if(!(i&31)&&stop&&stop())return false;if(lab_model::rowExcluded(b,i,false))continue;
  const double x=b.value(i,b.xcol),y=b.value(i,b.ycol);if(!std::isfinite(x)||!std::isfinite(y))continue;
  const double v=y/w.ys[0],z=w.f[0].log||w.f[1].log?log(y)/w.ys[1]:0;
  double c=0,s=0;if(w.f[0].outputs||w.f[1].outputs){const double h=hypot(diag,1.0);
   c=diag/h;s=1./h;diag=c*diag+s;}
  for(unsigned g=0;g<3;++g){auto&f=w.f[g];if(!f.outputs)continue;
   const double t=g==2?x/w.span[2]:((g?log(x):x)-w.mid[g])/w.span[g];
   if(g==1)logged[i]=t;
   if(g==2&&lineOrigin){w.originX+=t*t;w.originY+=t*v;continue;}
   double a[6];a[0]=g==2?t:1;for(unsigned j=1;j<f.p;++j)a[j]=a[j-1]*t;
   if(f.raw)a[f.p]=v;if(f.log)a[f.last]=z;
   if(g!=2){f.r[0][0]=diag;
    for(unsigned k=1;k<=f.last;++k){double q=f.r[0][k],v0=a[k];f.r[0][k]=c*q+s*v0;a[k]=-s*q+c*v0;}
   }
   lab_model::qrPush(f.r,a,f.p,f.last+1,g<2);
  }
 }
 for(unsigned g=0;g<3;++g){auto&f=w.f[g];
  for(unsigned m=0;m<7;++m)if(bit(f.outputs,m)){
   if(m==Origin&&lineOrigin){w.c[m][0]=w.originY/w.originX;w.good|=1u<<m;continue;}
   const unsigned nr=lab_model::parameterCount(Model(m)),rhs=bit(logs[g],m)?f.last:f.p;
   if(lab_model::qrSolve(f.r,nr,rhs,w.c[m]))w.good|=1u<<m;
  }
 }
 for(unsigned i=0;i<b.n;++i){
  if(!(i&31)&&stop&&stop())return false;
  if(lab_model::rowExcluded(b,i,false))continue;double x=b.value(i,b.xcol),y=b.value(i,b.ycol);
  if(!std::isfinite(x)||!std::isfinite(y))continue;
  double t=w.span[0]?(x-w.mid[0])/w.span[0]:0;
  double u=w.good&((1u<<Log)|(1u<<Power))?logged[i]:0;
  for(unsigned m=0;m<7;++m)if(bit(w.good,m)){
   const double*coef=w.c[m];double z;
   if(m==Origin)z=coef[0]*(x/w.span[2]);else{const double v=m==Log||m==Power?u:t;
    unsigned d=degree(m);z=coef[d];while(d--)z=z*v+coef[d];}
   z=m==Power||m==Exp?exp(z*w.ys[1]):z*w.ys[0];
   if(!lab_model::admissible(z)){w.good&=~(1u<<m);continue;}
   const double err=y-z;if(err&&fabs(err)<1e-140)w.tiny[m]=hypot(w.tiny[m],err);else w.sq[m]+=err*err;
  }
 }
 const double nn=sqrt(double(n));
 for(unsigned m=0;m<7;++m)if(bit(w.good,m)){
  const double en=hypot(sqrt(w.sq[m]),w.tiny[m]);const double rm=en/nn;
  const double ratio=norm>0?(m==Origin?rm/norm*nn:en/norm):NAN;
  out[m].valid=true;out[m].r2=1-ratio*ratio;out[m].rmse=rm;
 }
 mask=0;return true;
}
}}
