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
// Ideal resonant -3 dB bandwidth. A series circuit with constant voltage
// excitation has I/I_peak=1/sqrt(2) at |wL-1/(wC)|=R; a parallel circuit
// with constant current excitation has V/V_peak=1/sqrt(2) at
// |wC-1/(wL)|=1/R. These are not loaded-circuit measurements.
// Frequency outputs are in Hz, R in ohms, L in mH and C in uF, as above.
// Keep BW independent of subtraction: the two cutoffs can coincide after
// floating-point/display rounding even though the ideal BW is nonzero.
inline bool rlcBand(double r,double lh,double cu,bool parallel,Result &o) {
    o=Result{};
    if(!positive(r)||!positive(lh)||!positive(cu))return false;
    const double l=lh*1e-3,c=cu*1e-6;
    const double f0=1/(2*pi*sqrt(l*c));
    const double bw=parallel?1/(2*pi*r*c):r/(2*pi*l);
    const double high=.5*(hypot(bw,2*f0)+bw);
    const double low=f0*(f0/high); // product of roots is f0^2
    o.put(0,f0);o.put(3,bw);o.put(4,f0/bw);
    // Fourteen significant digits fit the dedicated result page. Do not
    // present/copy essentially coincident absolute cutoffs at extreme Q.
    // The separately computed bandwidth and Q remain valid.
    if(bw>1e-12*f0&&low<f0&&high>f0&&low>0){
        o.put(1,low);o.put(2,high);
    }
    return o.valid(0)&&o.valid(3)&&o.valid(4)&&f0>0&&bw>0;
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
// Frequency sweep spans +/-2 decades about the actual LC resonance,
// clipped to the point-query domain. Anchor the selectable resonance at its
// true ideal value instead of evaluating subtraction of nearly equal terms
// at a rounded logarithmic approximation (very high Q can amplify the error).
struct SweepPlan {
    static constexpr unsigned last=40;
    double r,lh,cu,center,lo,hi;
    bool parallel;
    unsigned resonance;
    bool prepare(double rv,double lv,double cv,bool par) {
        if(!positive(rv)||!positive(lv)||!positive(cv))return false;
        r=rv;lh=lv;cu=cv;parallel=par;
        center=1/(2*pi*sqrt(lh*1e-3*cu*1e-6));
        const double logCenter=log10(center);
        lo=fmax(-12.,logCenter-2);hi=fmin(12.,logCenter+2);
        if(!(lo<hi))return false;
        resonance=unsigned(fmax(0.,fmin(double(last),floor(last*(logCenter-lo)/(hi-lo)+.5))));
        if(logCenter>lo&&logCenter<hi)
            resonance=unsigned(fmax(1.,fmin(double(last-1),resonance)));
        return true;
    }
    bool at(unsigned point,Result &out,double &f)const {
        if(point>last)return false;
        if(point==resonance&&positive(center)){
            f=center;out=Result{};
            out.put(0,r);out.put(1,0);out.put(2,r);out.put(3,0);
            out.put(4,f);const double ratio=sqrt(lh*1e-3/(cu*1e-6));
            out.put(5,parallel?r/ratio:ratio/r);
            return true;
        }
        f=fmax(1e-12,fmin(1e12,pow(10.,lo+(hi-lo)*point/last)));
        return rlc(r,lh,cu,f,parallel,out);
    }
    int plotX(unsigned point,int width)const{
        if(point==resonance&&positive(center))
            return int(fmax(0.,fmin(double(width),floor(.5+width*(log10(center)-lo)/(hi-lo)))));
        return int(point*unsigned(width)/last);
    }
};
inline bool sweep(double r,double lh,double cu,bool parallel,unsigned point,Result &out,double &f) {
    SweepPlan p;
    return p.prepare(r,lh,cu,parallel)&&p.at(point,out,f);
}
// Cached chart geometry, not a framebuffer or persistent sample archive.
// Binary64 ordinates are temporary during projection so nearly flat and
// high-Q curves cannot render outside the graph because of float rounding.
struct SweepChart {
    SweepPlan plan;
    double lo,hi,flo,fhi;
    uint8_t y[SweepPlan::last+1],x[SweepPlan::last+1];
    bool phase,valid;
    struct Marker {uint8_t x,y,point,pixels[25];bool valid,zh;};
    mutable Marker marker;
    bool render(bool nextPhase) {
        if(valid&&phase==nextPhase)return true;
        phase=nextPhase;valid=false;marker.valid=false;
        double values[SweepPlan::last+1];lo=INFINITY;hi=-INFINITY;
        for(unsigned i=0;i<=SweepPlan::last;++i){
            Result sample;double f;
            if(!plan.at(i,sample,f))return false;
            if(i==0)flo=f;
            if(i==SweepPlan::last)fhi=f;
            const double v=phase?sample.v[3]:log10(sample.v[2]);
            if(!isfinite(v))return false;
            values[i]=v;lo=fmin(lo,v);hi=fmax(hi,v);
            x[i]=uint8_t(plan.plotX(i,190));
        }
        if(hi==lo){hi+=1;lo-=1;}
        for(unsigned i=0;i<=SweepPlan::last;++i)
            y[i]=uint8_t(fmin(60.,fmax(0.,floor(.5+60*(values[i]-lo)/(hi-lo)))));
        valid=true;return true;
    }
    int yAt(double value)const{return int(fmin(60.,fmax(0.,floor(.5+60*(value-lo)/(hi-lo)))));}
};
struct E24Pair {double r1,r2,target,actual,error;};
inline double gainFor(double ratio,unsigned mode){return mode==0?ratio/(1+ratio):mode==1?-ratio:1+ratio;}
// Nominal E24 resistors represented by exact integer tenths of ohms, 1 .. 10 M.
// The 7 complete decades contain 24 values each; the last is 10 M.
// For fixed R1, each of the three gain functions is monotonic in R2;
// therefore only the predecessor and successor of the ideal R2 can
// minimize gain error. Likewise series and parallel are monotonic.
static constexpr unsigned e24Series[]={10,11,12,13,15,16,18,20,22,24,27,30,33,36,39,43,47,51,56,62,68,75,82,91};
struct E24Grid {
    static constexpr unsigned count=169;
    static double resistance(unsigned i){
        static constexpr unsigned scale[]={1,10,100,1000,10000,100000};
        if(i==count-1)return 1e7;
        if(i<24)return e24Series[i]/10.;
        return e24Series[i%24]*scale[i/24-1];
    }
    static unsigned lower(double target,unsigned first=0){
        unsigned end=count;
        while(first<end){
            unsigned mid=first+(end-first)/2;
            if(resistance(mid)<target)first=mid+1;else end=mid;
        }
        return first;
    }
    static void neighbors(unsigned hi,unsigned first,unsigned (&choices)[2]){
        if(hi<first)hi=first;
        choices[0]=hi>first?hi-1:first;
        choices[1]=hi<count?hi:count-1;
    }
    static void bracket(double target,unsigned first,unsigned (&choices)[2]){
        neighbors(lower(target,first),first,choices);
    }
    // Targets move monotonically with the enumerated outer resistor.
    // Advance/retreat the lower-bound cursor rather than binary-searching
    // the same decade repeatedly.
    static void increasing(double target,unsigned &cursor,unsigned (&choices)[2]){
        while(cursor<count&&resistance(cursor)<target)++cursor;
        neighbors(cursor,0,choices);
    }
    static void decreasing(double target,unsigned first,unsigned &cursor,unsigned (&choices)[2]){
        while(cursor&&resistance(cursor-1)>=target)--cursor;
        neighbors(cursor,first,choices);
    }
};
// Minimize actual relative gain error; ties prefer the original resistance
// scale. Only two candidates per R1, independent of the target's decade.
inline bool recommend(double r1,double r2,unsigned mode,E24Pair &o) {
    if(!positive(r1)||!positive(r2)||mode>2||r1<.001||r1>10000||r2<.001||r2>10000)return false;
    const double ratio=r2/r1,target=gainFor(ratio,mode);
    double best=INFINITY,tie=INFINITY;
    if(!isfinite(target)||target==0)return false;
    unsigned lower=0;
    for(unsigned i=0;i<E24Grid::count;++i){
        const double ohm=E24Grid::resistance(i),x=ohm*.001;
        unsigned choices[2];E24Grid::increasing(ohm*ratio,lower,choices);
        for(unsigned j:choices){
            const double y=E24Grid::resistance(j)*.001;
            const double actual=gainFor(y/x,mode),error=(actual-target)/target,score=fabs(error);
            if(score>best+1e-13)continue;
            const double distance=fabs(log(x/r1))+fabs(log(y/r2));
            if(score<best-1e-13||distance<tie){best=score;tie=distance;o={x,y,target,actual,100*error};}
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
// True closest achievable values, including boundary pairs when the
// requested target lies outside the achievable 2-resistor range.
inline bool matchE24(double targetOhm,E24Match &out) {
    out=E24Match{};
    if(!positive(targetOhm)||targetOhm<1.||targetOhm>1e7)return false;
    unsigned choices[2];E24Grid::bracket(targetOhm,0,choices);
    const double a=E24Grid::resistance(choices[0]),b=E24Grid::resistance(choices[1]);
    out.single=fabs(a-targetOhm)<=fabs(b-targetOhm)?a:b;
    out.singleErr=100*(out.single-targetOhm)/targetOhm;out.hasSingle=true;
    double bestS=INFINITY,bestP=INFINITY;
    unsigned seriesLower=E24Grid::count,parallelLower=E24Grid::count;
    for(unsigned i=0;i<E24Grid::count;++i){
        const double ra=E24Grid::resistance(i);
        // Enforce ra<=rb to avoid duplicate pairs. The lower bound clamps
        // targets below the first achievable pair or above the last.
        E24Grid::decreasing(targetOhm-ra,i,seriesLower,choices);
        for(unsigned j:choices){
            const double rb=E24Grid::resistance(j),val=ra+rb,e=fabs(val-targetOhm);
            if(e<bestS){bestS=e;out.sA=ra;out.sB=rb;out.sVal=val;out.sErr=100*(val-targetOhm)/targetOhm;out.hasSeries=true;}
        }
        const double ideal=targetOhm>=ra?INFINITY:ra*targetOhm/(ra-targetOhm);
        E24Grid::decreasing(ideal,i,parallelLower,choices);
        for(unsigned j:choices){
            const double rb=E24Grid::resistance(j),val=(ra*rb)/(ra+rb),e=fabs(val-targetOhm);
            if(e<bestP){bestP=e;out.pA=ra;out.pB=rb;out.pVal=val;out.pErr=100*(val-targetOhm)/targetOhm;out.hasParallel=true;}
        }
    }
    return true;
}
} }
