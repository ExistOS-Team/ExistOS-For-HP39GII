#pragma once
// Real positive beta distribution. The complete beta normalizer may
// underflow even when a density, tail or quantile is entirely ordinary.
// Do not construct it in a symbolic derivative of a regularized integral.
namespace hp39beta {
static inline bool supported(double a,double b){
  return a>=1e-12 && b>=1e-12 && a<=1e6 && b<=1e6;
}
// r=(x-center)/center, ratio=x/center. Never form 1+r when x is
// close to zero; avoid loss of the quadratic term near the mean.
static double logminus(double r,double ratio){
  if (std::fabs(r)>.03125) return (r>-.5?std::log1p(r):std::log(ratio))-r;
  return -r*r*(.5-r*(1./3.-r*(1./4.-r*(1./5.-r*(1./6.-r*
    (1./7.-r*(1./8.-r*(1./9.-r*(1./10.-r*(1./11.-r*(1./12.-r/13.)))))))))));
}
// log(x^a*(1-x)^b/B(a,b)). For large shapes, cancel the two
// linear terms analytically and evaluate the Stirling remainders.
static double pairWeight(double a,double b,double x,double y,double lb){
  if (a<16. || b<16.) return (x<y ? a*std::log(x)+b*std::log1p(-x)
                                   : a*std::log1p(-y)+b*std::log(y))-lb;
  const double s=a+b,u=a/s,v=b/s;
  const double delta=a<=b?x-u:v-y;
  return (a*logminus(delta/u,x/u)+b*logminus(-delta/v,y/v))+
    (.5*std::log(a*v)-.91893853320467274178+hpStirling(s)-hpStirling(a)-hpStirling(b));
}
static double weight(double a,double b,double x,double lb){
  return pairWeight(a,b,x,1.-x,lb);
}
// Pair the even and odd steps of the modified Lentz fraction. With
// q_e=u and q_o=t-1, each reciprocal C,D becomes (1+u*C)/(t+u*C);
// combining the two scale factors avoids near-one cancellation for
// an extremely skewed distribution. Evaluate t using the complement.
static bool pairCdf(double a,double b,double x,double y,double mass,double &value){
  if (x<=0.){value=0.;return true;}
  if (y<=0.){value=1.;return true;}
  if (x==.5 && y==.5 && a==b){value=.5;return true;}
  if (b==1.){value=std::exp(a*(x<y?std::log(x):std::log1p(-y)));return true;}
  if (a==1.){value=-std::expm1(b*(x<y?std::log1p(-x):std::log(y)));return true;}
  const bool rev=x>(a+1.)/(a+b+2.);
  if (rev){const double t=b;b=a;a=t;const double z=x;x=y;y=z;}
  const double t=((a+1.)*y-(b-1.)*x)/(a+1.);
  if (!(t>0.)) return false;
  double c=1.,d=1./t,h=d;
  for (int i=1;;++i){
    if (i>768 || ctrl_c || interrupted) return false;
    const double m=double(i),z=a+2.*m;
    const double u=m*(b-m)*x/((z-1.)*z);
    const double v=y+x*((2.*m+1.-b)*(a+m)+m*(m+1.))/(z*(z+1.));
    const double uc=u*c,ud=u*d,tc=v+uc,td=v+ud;
    if (!(tc>0.) || !(td>0.)) return false;
    h*=tc/td;
    if (std::fabs(tc-td)<=3.6e-15*td) break;
    c=(1.+uc)/tc;d=(1.+ud)/td;
  }
  if (!(h>0.)) return false;
  const double l=mass+std::log(h/a);
  value=rev?-std::expm1(l):std::exp(l);
  return value>=0. && value<=1.;

}
static bool cdf(double a,double b,double x,double mass,double &value){
  return pairCdf(a,b,x,1.-x,mass,value);
}
// Solve on u=log(x/(1-x)). Retain both x and its complement:
// subtracting a near-one iterate would wipe out a very small quantile.
// The log-CDF slope is exp(weight)/F. Its log derivative is
// a*(1-x)-b*x-slope, giving bounded safeguarded Halley updates.
static bool quantile(double a,double b,double p,double &result){
  if (p==.5 && a==b){result=.5;return true;}
  if (a==1.){result=-std::expm1(std::log1p(-p)/b);return result>0. && result<1.;}
  if (b==1.){result=std::exp(std::log(p)/a);return result>0. && result<1.;}
  // Very small shapes can turn one ulp of CDF error into many
  // significant digits of quantile error. Handle analytic cases above.
  if (!supported(a,b) || a<1./128. || b<1./128.) return false;
  const bool rev=p>.5;
  if (rev){const double t=b;b=a;a=t;p=1.-p;}
  const double lb=(a<16. || b<16.) ? hpLogPositiveBeta(a,b) : 0.;
  double u=std::log(a/b);
  if (a>=16. && b>=16.){
    // Normal seed only, not a stopping test. A logit skewness correction
    // keeps the first fraction away from the slow center in long tails.
    const double t=std::sqrt(-2.*std::log(p));
    const double z=t-((.010328*t+.802853)*t+2.515517)/
      (((.001308*t+.189269)*t+1.432788)*t+1.);
    u+=(1./b-1./a)*(z*z+2.)/6.-z*std::sqrt(1./a+1./b);
  }
  else if (a<1. || b<1.){
    const double left=(std::log(p)+std::log(a)+lb)/a;
    const double right=(std::log1p(-p)+std::log(b)+lb)/b;
    if (left<-2. && left<-2.-std::log(b)) u=left-std::log1p(-std::exp(left));
    else if (right<-2. && right<-2.-std::log(a)) u=std::log1p(-std::exp(right))-right;
  }
  double lo=-715.,hi=715.,span=1.;
  for (int i=0;i<64 && !ctrl_c && !interrupted;++i){
    if (!(u>=lo && u<=hi)) return false;
    const double z=std::exp(-std::fabs(u)),v=1./(1.+z);
    const double x=u<0.?z*v:v,y=u<0.?v:z*v;
    const double mass=pairWeight(a,b,x,y,lb);
    double f=0.;
    if (!pairCdf(a,b,x,y,mass,f)) return false;
    if (f<p) lo=u;else hi=u;
    const double slope=f>0.?std::exp(mass)/f:0.;
    const double tol=2e-14+1e-15*std::fabs(u);
    if (f==p || hi-lo<=tol ||
        (slope>0. && std::isfinite(slope) && std::fabs(f-p)<=tol*f*slope)){
      result=rev?y:x;
      return result>0. && result<1.;
    }
    double next=(lo+hi)*.5;
    if (lo==-715. && u-span>lo) next=u-span;
    if (hi==715. && u+span<hi) next=u+span;
    if (span<512.) span*=2.;
    if (slope>0. && std::isfinite(slope)){
      double move=std::log(f/p)/slope;
      const double den=1.-.5*move*(a*y-b*x-slope);
      if (den>.25 && den<4.) move/=den;
      const double t=u-move;
      if (t>lo && t<hi) next=t;
    }
    if (next==u || next<=lo || next>=hi) return false;
    u=next;
  }
  return false;
}
} // namespace hp39beta
