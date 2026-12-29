#pragma once
#include <math.h>
#include <stdlib.h>
#include "CalcCurveIntersect.h"
// Finite-window, independently evaluated local candidates. Never returns
// interpolated sample data; discontinuities must pass residual/local checks.
namespace calc_local {
struct Point {double x,y,residual;};
__attribute__((noinline)) inline bool findRootCore(double lo,double hi,bool (*eval)(double,double&,void*),void *evalCtx,bool (*stop)(void*),void *stopCtx,Point &out,calc_cross::Result *scratch=nullptr){
    calc_cross::Result *roots=scratch;
    bool owned=false;
    if(roots){*roots=calc_cross::Result{};}
    else{roots=static_cast<calc_cross::Result*>(calloc(1,sizeof(calc_cross::Result)));if(!roots)return false;owned=true;}
    struct Wrap{bool (*eval)(double,double&,void*);void *ctx;} w{eval,evalCtx};
    auto crossEval=[](double t,double &x,double &y,double &target,void *vp)->bool{
        auto *wr=static_cast<Wrap*>(vp);x=t;target=0;return wr->eval(t,y,wr->ctx);
    };
    calc_cross::findCore(lo,hi,crossEval,&w,*roots,stop,stopCtx);
    bool ok=false;
    if(roots->count&&!roots->cancelled&&!roots->overlap){
        const double center=lo+(hi-lo)*.5;
        unsigned best=0;for(unsigned i=1;i<roots->count;++i)
            if(fabs(roots->points[i].x-center)<fabs(roots->points[best].x-center))best=i;
        const auto &r=roots->points[best];out={r.x,r.y,fabs(r.residual)};ok=!stop(stopCtx);
    }
    if(owned)free(roots);
    return ok;
}
__attribute__((noinline)) inline bool findCore(double lo,double hi,unsigned mode,bool (*eval)(double,double&,void*),void *evalCtx,bool (*stop)(void*),void *stopCtx,Point &out,unsigned n=64,calc_cross::Result *scratch=nullptr){
    if(!(hi>lo)||!isfinite(hi-lo)||mode>2)return false;
    if(n<8||n>64)return false; const double step=(hi-lo)/n;
    if(mode==0) return findRootCore(lo,hi,eval,evalCtx,stop,stopCtx,out,scratch);
    bool found=false;double best=INFINITY;const double center=lo+(hi-lo)*.5;
    auto add=[&](double x,double y,double r){
        double score=fabs(x-center);
        if(!found||score<best){out={x,y,r};best=score;found=true;}
    };
    static constexpr double kInvPhi=0.6180339887498949;
    static constexpr double kInvPhi2=0.3819660112501051;
    double a=lo,fa=NAN,b=lo,fb=NAN;
    for(unsigned i=0;i<=n;++i){
        if(stop(stopCtx))return false;
        double c=i==n?hi:lo+step*i,fc=NAN;
        if(!eval(c,fc,evalCtx)||!isfinite(fc)){a=b=c;fa=fb=NAN;continue;}
        if(i>=2&&isfinite(fa)&&isfinite(fb)){
            const double sign=mode==1?1.:-1.;
            if(sign*fb<=sign*fa&&sign*fb<=sign*fc&&(sign*fb<sign*fa||sign*fb<sign*fc)){
                double l=a,r=c,span=r-l;
                double u=l+kInvPhi2*span,v=l+kInvPhi*span,fu=NAN,fv=NAN;
                bool ok=eval(u,fu,evalCtx)&&eval(v,fv,evalCtx)&&isfinite(fu)&&isfinite(fv);
                const unsigned iters=(n<64?28u:40u);
                for(unsigned j=0;ok&&j<iters&&!stop(stopCtx);++j){
                    if(sign*fu<sign*fv){
                        r=v;v=u;fv=fu;span=r-l;u=l+kInvPhi2*span;
                        ok=eval(u,fu,evalCtx)&&isfinite(fu);
                    }else{
                        l=u;u=v;fu=fv;span=r-l;v=l+kInvPhi*span;
                        ok=eval(v,fv,evalCtx)&&isfinite(fv);
                    }
                }
                const double x=l+(r-l)*.5,h=step/1024;double f,fl,fr,fl2,fr2;
                if(ok&&eval(x,f,evalCtx)&&eval(x-h,fl,evalCtx)&&eval(x+h,fr,evalCtx)&&eval(x-h*.5,fl2,evalCtx)&&eval(x+h*.5,fr2,evalCtx)){
                    const double dl=sign*(fl-f),dr=sign*(fr-f),sl=sign*(fl2-f),sr=sign*(fr2-f);
                    if(dl>0&&dr>0&&sl>=0&&sr>=0&&sl<=.8*dl&&sr<=.8*dr&&
                      fabs(f)<=fmax(1.,fmax(fabs(fa),fabs(fc)))*1e4)
                        add(x,f,fmax(fabs(sl),fabs(sr)));
                }
            }
        }
        a=b;fa=fb;b=c;fb=fc;
    }
    return found&&!stop(stopCtx);
}
__attribute__((noinline)) inline bool implicitYCore(double x,double ymin,double ymax,bool (*eval)(double,double,double&,void*),void *evalCtx,bool (*stop)(void*),void *stopCtx,double &out){
    if(!(ymax>ymin))return false;
    const unsigned n=8;unsigned roots=0;double a=ymin,fa;
    if(!eval(x,a,fa,evalCtx)||!isfinite(fa))return false;
    if(fa==0){++roots;out=a;}
    for(unsigned i=1;i<=n;++i){
        if(stop(stopCtx))return false;
        double b=i==n?ymax:ymin+(ymax-ymin)*double(i)/n,fb;
        if(!eval(x,b,fb,evalCtx)||!isfinite(fb))return false;
        if(fb==0){if(++roots>1)return false;out=b;}
        else if(fa!=0&&((fa<0)!=(fb<0))){
            if(++roots>1)return false;
            double l=a,r=b,fl=fa,mid=0,f=NAN;
            // Demand improvement over BOTH endpoint residuals. A small
            // constant on just one side of a discontinuity is not a root.
            const double tolerance=fmin(1e-10*fmin(1.,fmax(fabs(fa),fabs(fb))),
                                        .01*fmin(fabs(fa),fabs(fb)));
            for(unsigned j=0;j<42&&!stop(stopCtx);++j){
                mid=l+(r-l)*.5;
                if(!eval(x,mid,f,evalCtx)||!isfinite(f))return false;
                if(f==0.||(j>=31&&fabs(f)<=tolerance))break;
                if((fl<0)==(f<0)){l=mid;fl=f;}else r=mid;
            }
            if(!isfinite(f)||fabs(f)>tolerance)return false;
            out=mid;
        }
        a=b;fa=fb;
    }
    return roots==1&&!stop(stopCtx);
}
template<class Eval,class Stop>
inline bool findRoot(double lo,double hi,Eval eval,Stop stop,Point &out,calc_cross::Result *scratch=nullptr){
    struct Thunk {
        static bool ev(double t,double &y,void *c){return (*static_cast<Eval*>(c))(t,y);}
        static bool st(void *c){return (*static_cast<Stop*>(c))();}
    };
    return findRootCore(lo,hi,&Thunk::ev,&eval,&Thunk::st,&stop,out,scratch);
}
template<class Eval,class Stop>
inline bool find(double lo,double hi,unsigned mode,Eval eval,Stop stop,Point &out,unsigned n=64,calc_cross::Result *scratch=nullptr){
    struct Thunk {
        static bool ev(double t,double &y,void *c){return (*static_cast<Eval*>(c))(t,y);}
        static bool st(void *c){return (*static_cast<Stop*>(c))();}
    };
    return findCore(lo,hi,mode,&Thunk::ev,&eval,&Thunk::st,&stop,out,n,scratch);
}
template<class Eval,class Stop>
inline bool implicitY(double x,double ymin,double ymax,Eval eval,Stop stop,double &out){
    struct Thunk {
        static bool ev(double px,double py,double &v,void *c){return (*static_cast<Eval*>(c))(px,py,v);}
        static bool st(void *c){return (*static_cast<Stop*>(c))();}
    };
    return implicitYCore(x,ymin,ymax,&Thunk::ev,&eval,&Thunk::st,&stop,out);
}
}
