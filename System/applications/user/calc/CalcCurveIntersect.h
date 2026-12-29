#pragma once
// Bounded local intersections of a parametric path (explicit/polar included)
// with y=g(x). Sample values come from the actual user formulas, not pixels.
// Approximate isolated candidates in a finite parameter interval; not proof
// that all roots were found. No heap, no recursion, no global state.
#include <cmath>
#include <cfloat>
namespace calc_cross {
struct Point {double t,x,y,residual;};
struct Result {Point points[8]{};unsigned count=0, evaluations=0;bool more=false,overlap=false,cancelled=false,invalidRange=false;};
namespace detail {
struct S {double t=0,x=0,y=0,z=0,r=0;bool ok=false;};
inline bool opposite(double a,double b){return (a<0&&b>0)||(a>0&&b<0);}
inline double mid(double a,double b){return a+(b-a)*.5;}
inline double scale(double a,double b){return std::fmax(std::fabs(a),std::fabs(b));}
inline bool near(double a,double b,double s){return std::fabs(a-b)<=128*DBL_EPSILON*std::fmax(s,std::fmax(std::fabs(a),std::fabs(b)));}
struct EvalCtx {
 bool (*eval)(double,double&,double&,double&,void*);
 void *evalCtx;
 bool (*stop)(void*);
 void *stopCtx;
 Result *out;
 double lo,hi,width;
};
__attribute__((noinline)) inline S sampleAt(const EvalCtx &c,double t){
 S p;p.t=t;
 if(c.out->cancelled)return p;
 if((c.out->evaluations&7u)==0u&&c.stop(c.stopCtx)){c.out->cancelled=true;c.out->count=0;return p;}
 ++c.out->evaluations;
 p.ok=c.eval(t,p.x,p.y,p.z,c.evalCtx)&&std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z);
 if(p.ok){p.r=p.y-p.z;p.ok=std::isfinite(p.r);}return p;
}
__attribute__((noinline)) inline void acceptCandidate(const EvalCtx &c,S p,double tolerance){
 if(!p.ok||c.out->cancelled)return;
 const S v=sampleAt(c,p.t);if(!v.ok)return;
 const double mag=scale(v.y,v.z);
 if(std::fabs(v.r)>tolerance)return;
 // Equal rounded values on a patch do not resolve an isolated crossing.
 // A nearby probe on each available side must distinguish an exact zero
 // at the advertised numerical x/t resolution. This is not an analytic
 // proof, and near-tangent large offsets may remain unresolved.
 if(v.r==0.) {
   const double h=std::fmax(c.width*1e-8,8.*DBL_EPSILON*std::fabs(v.t));
   const double l=v.t-h,r=v.t+h;
   bool resolved=false,flat=false;
   if(l>=c.lo&&l<v.t){const S q=sampleAt(c,l);resolved|=q.ok&&q.r!=0.;flat|=q.ok&&q.r==0.;}
   if(r<=c.hi&&r>v.t){const S q=sampleAt(c,r);resolved|=q.ok&&q.r!=0.;flat|=q.ok&&q.r==0.;}
   if(!resolved||flat){c.out->overlap=true;return;}
 }
 if(c.out->cancelled)return;
 for(unsigned i=0;i<c.out->count;++i){
   Point &q=c.out->points[i];
   if(near(q.t,v.t,c.width)||
       (near(q.x,v.x,1e-14) && near(q.y,v.y,1e-14)) ||
       (near(q.t,c.lo,c.width)&&near(v.t,c.hi,c.width)&&near(q.x,v.x,mag)&&near(q.y,v.y,mag))){
     if(std::fabs(v.r)<std::fabs(q.residual))q={v.t,v.x,v.y,v.r};
     return;
   }
 }
 if(c.out->count<8)c.out->points[c.out->count++]={v.t,v.x,v.y,v.r};else c.out->more=true;
}
}
__attribute__((noinline)) inline void findCore(double lo,double hi,bool (*eval)(double,double&,double&,double&,void*),void *evalCtx,Result &out,bool (*stop)(void*),void *stopCtx){
 using namespace detail;
 out=Result{};
 const double width=hi-lo;
 if(!std::isfinite(lo)||!std::isfinite(hi)||!std::isfinite(width)||!(width>0)||!(mid(lo,hi)>lo&&mid(lo,hi)<hi)){out.invalidRange=true;return;}
 const EvalCtx ec{eval,evalCtx,stop,stopCtx,&out,lo,hi,width};
 const unsigned segments=128;
 S older,prev;unsigned exactRun=0;S oneZero;
 for(unsigned i=0;i<=segments&&!out.cancelled;++i){
   const double t=i==segments?hi:lo+width*(double(i)/segments);
   const S cur=sampleAt(ec,t);
   if(cur.ok&&cur.r==0.){
     if(!exactRun)oneZero=cur;
     ++exactRun;if(exactRun>1)out.overlap=true; // potentially nonisolated; don't list a string of fake crossings
   } else if(exactRun){if(exactRun==1)acceptCandidate(ec,oneZero,0.);exactRun=0;}
   if(prev.ok&&cur.ok&&opposite(prev.r,cur.r)){
     S a=prev,b=cur,best=std::fabs(a.r)<std::fabs(b.r)?a:b;
     const double local=std::fmax(scale(a.y,a.z),scale(b.y,b.z));
     // A large common y offset is not evidence that two distinct values
     // intersect. Demand improvement on the smaller, not the larger,
     // endpoint residual as well as the numerical y-scale tolerance. A
     // discontinuous jump with a small value on just one side fails this.
     const double tolerance=std::fmin(64.*DBL_EPSILON*local,
                          .01*std::fmin(std::fabs(a.r),std::fabs(b.r)));
     bool valid=true;
     for(unsigned it=0;it<58&&!out.cancelled;++it){
       const double t0=mid(a.t,b.t);if(t0==a.t||t0==b.t)break;
       const S m=sampleAt(ec,t0);if(!m.ok){valid=false;break;}
       if(std::fabs(m.r)<std::fabs(best.r))best=m;
       if(!m.r)break;
       if(opposite(a.r,m.r))b=m;else a=m;
     }
     if(valid)acceptCandidate(ec,best,tolerance);
   }
   if(older.ok&&prev.ok&&cur.ok&&older.r&&prev.r&&cur.r&&
      !opposite(older.r,prev.r)&&!opposite(prev.r,cur.r)&&
      std::fabs(prev.r)<=std::fabs(older.r)&&std::fabs(prev.r)<=std::fabs(cur.r)&&
      (std::fabs(prev.r)<std::fabs(older.r)||std::fabs(prev.r)<std::fabs(cur.r))){
     double a=older.t,b=cur.t;S best=prev;
     // Reuse one sample per contraction instead of evaluating two fresh
     // thirds. Refine to representable x/t, not a magic residual scale.
     constexpr double golden=0.3819660112501051;
     S u=sampleAt(ec,a+(b-a)*golden),v=sampleAt(ec,b-(b-a)*golden);
     bool valid=u.ok&&v.ok;
     for(unsigned it=0;valid&&it<96&&best.r!=0.&&!out.cancelled;++it){
       if(std::fabs(u.r)<std::fabs(best.r))best=u;
       if(std::fabs(v.r)<std::fabs(best.r))best=v;
       if(best.r==0.)break;
       if(std::fabs(u.r)<=std::fabs(v.r)){
         b=v.t;v=u;const double t=a+(b-a)*golden;
         if(!(a<t&&t<v.t))break;
         u=sampleAt(ec,t);valid=u.ok;
       }else{
         a=u.t;u=v;const double t=b-(b-a)*golden;
         if(!(u.t<t&&t<b))break;
         v=sampleAt(ec,t);valid=v.ok;
       }
     }
     if(valid&&best.r!=0.){
       const S m=sampleAt(ec,mid(a,b));if(m.ok&&m.r==0.)best=m;
     }
     // A same-sign contact has no bracket. Only an evaluated zero and
     // a resolved isolated neighbourhood qualify; residual magnitude on
     // either y scale cannot distinguish a true tangent from a near miss.
     if(valid&&best.r==0.)acceptCandidate(ec,best,0.);
   }
   older=prev;prev=cur;
 }
 if(exactRun==1&&!out.cancelled)acceptCandidate(ec,oneZero,0.);
 if(out.cancelled){out.count=0;out.more=out.overlap=false;}
 for(unsigned i=1;i<out.count;++i){const Point p=out.points[i];unsigned j=i;
   while(j&&out.points[j-1].t>p.t){out.points[j]=out.points[j-1];--j;}out.points[j]=p;}
}
template<class Eval,class Stop>
inline void find(double lo,double hi,Eval eval,Result &out,Stop stop){
 struct Thunk {
   static bool ev(double t,double &x,double &y,double &z,void *ctx){return (*static_cast<Eval*>(ctx))(t,x,y,z);}
   static bool st(void *ctx){return (*static_cast<Stop*>(ctx))();}
 };
 findCore(lo,hi,&Thunk::ev,&eval,out,&Thunk::st,&stop);
}
}
