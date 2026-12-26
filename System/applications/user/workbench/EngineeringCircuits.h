#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>
#include <float.h>
#include "ComplexMath.h"
namespace study { namespace circuits {
enum Kind:uint8_t { Rlc, Levels, Divider, Impedance, Count };
struct Draft {
    char raw[4][16];
    uint8_t mode;
    void init(Kind k) {
        memset(this,0,sizeof(*this));
        const char *const r[]={"100","10","1","1000"};
        const char *const l[]={"1","50","0","0"};
        const char *const d[]={"1","1","1","0"};
        const char *const z[]={"10","5","20","-5"};
        const char *const *a=k==Rlc?r:k==Levels?l:k==Impedance?z:d;
        for(unsigned i=0;i<4;++i)strcpy(raw[i],a[i]);
    }
};
constexpr double pi=3.14159265358979323846;
inline bool finiteBound(double v){return isfinite(v)&&fabs(v)<=1e100;}
inline bool positive(double v){return isfinite(v)&&v>=1e-12&&v<=1e12;}
struct Result {
    double v[7];uint8_t defined;
    bool valid(unsigned i)const{return i<7&&(defined&(1u<<i))&&finiteBound(v[i]);}
    void put(unsigned i,double x){if(finiteBound(x)){v[i]=x;defined|=1u<<i;}}
};
// Two impedances, in ohms. Bits 1 and 2 select the input coordinate
// system of each independent operand; bit 0 selects parallel.
enum class ZStatus : uint8_t { Input, Finite, Open, Uncertain };
inline bool impedanceOperand(double x,double y,bool polar,plane::XY &z) {
    if(!plane::valid(x)||!plane::valid(y))return false;
    if(polar&&(x<0||fabs(y)>360000.))return false;
    z=polar?plane::polar(x,y,true):plane::XY{x,y};
    z.normalize();return true;
}
inline ZStatus impedanceXY(plane::XY a,plane::XY b,unsigned mode,Result &out) {
    out=Result{};
    plane::XY z;
    plane::XY sum={a.x+b.x,a.y+b.y};
    if(!(mode&1))z=sum;
    else if(a.zero()||b.zero())z={0,0};  // an ideal short in parallel
    else if(sum.zero())return ZStatus::Open;
    else {
        // Reject a nearly cancelling denominator when rounding can dominate
        // the result; do not masquerade as a valid open/short calculation.
        if(sum.modulus()<=((mode&0x78)?1e-12:64*DBL_EPSILON)*fmax(a.modulus(),b.modulus()))
            return ZStatus::Uncertain;
        plane::XY product;
        if(plane::eval(plane::Action::Product,a,b,product)!=plane::Why::OK||
           plane::eval(plane::Action::Divide,product,sum,z)!=plane::Why::OK)
            return ZStatus::Uncertain;
    }
    z.normalize();
    const double mag=z.modulus();
    out.put(0,z.x);out.put(1,z.y);out.put(2,mag);
    if(mag>0)out.put(3,z.phase(true));
    return out.valid(0)&&out.valid(1)&&out.valid(2)?ZStatus::Finite:ZStatus::Uncertain;
}
inline ZStatus impedance(const double (&p)[4],unsigned mode,Result &out) {
    out=Result{};
    plane::XY a,b;
    if(!impedanceOperand(p[0],p[1],mode&2,a)||!impedanceOperand(p[2],p[3],mode&4,b))
        return ZStatus::Input;
    return impedanceXY(a,b,mode,out);
}
// RLC: strict positive finite ideal element values; L mH, C uF, f Hz.
// Z of a parallel circuit is computed by admittance, not the series formula.
// f0 and Q are ideal resonator quantities, not a measured bandwidth.
inline bool rlc(double r,double lh,double cu,double f,bool parallel,Result &o) {
    o=Result{};
    if(!positive(r)||!positive(lh)||!positive(cu)||!positive(f))return false;
    const double l=lh*1e-3,c=cu*1e-6,w=2*pi*f;
    const double w0=1/sqrt(l*c),ratio=sqrt(l/c);
    double re,im;
    if(!parallel){re=r;im=w*l-1/(w*c);}
    else {
        const double g=1/r,b=w*c-1/(w*l),scale=fmax(fabs(g),fabs(b));
        const double gr=g/scale,br=b/scale,den=(gr*gr+br*br)*scale;
        re=gr/den;im=-br/den;
    }
    const double mag=hypot(re,im);
    o.put(0,re);o.put(1,im);o.put(2,mag);
    if(mag>0)o.put(3,atan2(im,re)*180/pi);
    o.put(4,w0/(2*pi));o.put(5,parallel?r/ratio:ratio/r);
    return o.valid(0)&&o.valid(1)&&o.valid(2)&&o.valid(4)&&o.valid(5);
}
// Sine amplitude conversions. Power assumes purely real resistive load R.
// dBV is voltage relative to 1 Vrms; dBm is power relative to 1 mW.
inline bool levels(double x,double r,unsigned mode,Result &o) {
    o=Result{};
    if(!positive(r)||mode>3||!isfinite(x))return false;
    if(mode<2&&!(x>=0&&x<=1e50))return false;
    if(mode>=2&&fabs(x)>600)return false;
    double vr=mode==0?x:mode==1?x/(2*sqrt(2.)):mode==2?sqrt(.001*r)*pow(10.,x/20):pow(10.,x/20);
    if(!finiteBound(vr))return false;
    double p=vr*vr/r;
    o.put(0,vr);o.put(1,2*sqrt(2.)*vr);o.put(2,p);
    if(p>0)o.put(3,10*log10(p)+30);
    if(vr>0)o.put(4,20*log10(vr));
    return o.valid(0)&&o.valid(1)&&o.valid(2);
}
// Ideal resistor voltage divider and ideal op-amp gain. No output swing,
// current ratings, bandwidth or supply rails are inferred.
inline bool divider(double vin,double r1,double r2,unsigned mode,Result &o) {
    o=Result{};
    if(!finiteBound(vin)||!positive(r1)||!positive(r2)||mode>2)return false;
    const double gain=mode==0?r2/(r1+r2):mode==1?-r2/r1:1+r2/r1;
    o.put(0,gain);o.put(1,vin*gain);
    return o.valid(0)&&o.valid(1);
}
// Frequency sweep is centered on the actual LC resonance, +/-2 decades,
// clipped to the same positive finite frequency domain as the point query.
inline bool sweep(double r,double lh,double cu,bool parallel,unsigned point,Result &out,double &f) {
    if(point>40||!positive(r)||!positive(lh)||!positive(cu))return false;
    const double center=1/(2*pi*sqrt(lh*1e-3*cu*1e-6));
    const double lo=fmax(-12.,log10(center)-2),hi=fmin(12.,log10(center)+2);
    if(!(lo<hi))return false;
    f=pow(10.,lo+(hi-lo)*point/40.);f=fmax(1e-12,fmin(1e12,f));
    return rlc(r,lh,cu,f,parallel,out);
}
struct E24Pair {double r1,r2,target,actual,error;};
inline double gainFor(double ratio,unsigned mode){return mode==0?ratio/(1+ratio):mode==1?-ratio:1+ratio;}
// Nominal E24 pairs, 1 ohm to 10 Mohm (form units kOhm). Optimize
// relative gain error; equal scores prefer the original resistance scale.
static constexpr unsigned e24Series[]={10,11,12,13,15,16,18,20,22,24,27,30,33,36,39,43,47,51,56,62,68,75,82,91};
inline bool recommend(double r1,double r2,unsigned mode,E24Pair &o) {
    if(!positive(r1)||!positive(r2)||mode>2||r1<.001||r1>10000||r2<.001||r2>10000)return false;
    double ratio=r2/r1,target=gainFor(ratio,mode),best=INFINITY,tie=INFINITY;
    if(!isfinite(target)||target==0)return false;
    double scale=.0001;
    for(int decade=0;decade<=7;++decade,scale*=10)for(unsigned a:e24Series) {
        double x=a*scale;if(x>10000.000001)continue;
        const double desired=x*ratio;
        if(desired<.001/10||desired>100000)continue;
        double dscale=pow(10.,floor(log10(desired))-1);
        for(int step=-1;step<=1;++step) {
            double ys=dscale*(step<0?.1:step>0?10.:1.);
            for(unsigned b:e24Series){double y=b*ys;if(y<.001-1e-15||y>10000.000001)continue;
                double actual=gainFor(y/x,mode),error=(actual-target)/target,score=fabs(error);
                if(score>best+1e-13)continue;
                double distance=fabs(log(x/r1))+fabs(log(y/r2));
                if(score<best-1e-13||distance<tie){best=score;tie=distance;o={x,y,target,actual,100*error};}
            }
        }
    }
    return isfinite(best);
}
struct E24Match {
    double single,singleErr;
    double sA,sB,sVal,sErr;
    double pA,pB,pVal,pErr;
    bool hasSingle,hasSeries,hasParallel;
};
// Find nearest single E24 value, best 2-R series pair, and best 2-R parallel pair
// inside [1 ohm, 10 Mohm] using O(192) log-indexed neighbor search.
inline bool matchE24(double targetOhm,E24Match &out) {
    out=E24Match{};
    if(!positive(targetOhm)||targetOhm<1.||targetOhm>1e7)return false;
    auto nearest=[&](double want,double &best){
        best=0;
        if(!positive(want)||want<0.999||want>1.00001e7)return false;
        double dec=pow(10.,floor(log10(want))-1.);
        double err=INFINITY;
        for(int step=-1;step<=1;++step){
            const double sc=dec*(step<0?.1:step>0?10.:1.);
            for(unsigned m:e24Series){
                const double v=m*sc;
                if(v<1.-1e-9||v>1e7+1e-3)continue;
                const double e=fabs(v-want)/want;
                if(e<err){err=e;best=v;}
            }
        }
        return best>0;
    };
    double single=0;
    if(nearest(targetOhm,single)){
        out.single=single;out.singleErr=100.*(single-targetOhm)/targetOhm;out.hasSingle=true;
    }
    double bestS=INFINITY,bestP=INFINITY;
    double scale=0.1;
    for(int d=0;d<=6;++d,scale*=10.)for(unsigned ma:e24Series){
        const double ra=ma*scale;
        if(ra<1.-1e-9||ra>1e7+1e-3)continue;
        if(ra<targetOhm){
            double rb=0;
            if(nearest(targetOhm-ra,rb)&&ra<=rb+1e-9){
                const double val=ra+rb,e=fabs(val-targetOhm)/targetOhm;
                if(e<bestS){bestS=e;out.sA=ra;out.sB=rb;out.sVal=val;out.sErr=100.*(val-targetOhm)/targetOhm;out.hasSeries=true;}
            }
        }
        if(ra>targetOhm){
            const double need=1./(1./targetOhm-1./ra);
            double rb=0;
            if(nearest(need,rb)&&ra<=rb+1e-9){
                const double val=(ra*rb)/(ra+rb),e=fabs(val-targetOhm)/targetOhm;
                if(e<bestP){bestP=e;out.pA=ra;out.pB=rb;out.pVal=val;out.pErr=100.*(val-targetOhm)/targetOhm;out.hasParallel=true;}
            }
        }
    }
    return out.hasSingle||out.hasSeries||out.hasParallel;
}
} }
