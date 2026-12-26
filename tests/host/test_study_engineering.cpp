#include "EngineeringDesk.h"
#include <cassert>
#include <cmath>
#include <complex>
#include <cstring>
#include <cstdio>
#include <limits>
#include <initializer_list>
using namespace study::eng;
static void near(double a,double b,double tol=1e-10) {
    assert(std::abs(a-b)<=tol*(1+std::abs(b)));
}
int main() {
    // The retired logic desk has no live entry. Verify the two current RLC
    // topologies against independent long-double complex impedances, not the
    // implementation's real-component/scaled admittance formulas.
    State state{};state.init();
    for (double R:{1.,100.,1000000.})for(double L:{.01,10.,100.})for(double C:{.01,1.,100.})
    for (double f:{.01,1000.,1e6})for(bool par:{false,true}) {
        study::circuits::Result got{};assert(study::circuits::rlc(R,L,C,f,par,got));
        const long double w=2*acosl(-1.L)*f;
        const std::complex<long double> zr(R,0),zl(0,w*L/1000),zc(0,-1/(w*C*1e-6L));
        const auto z=par?1.L/(1.L/zr+1.L/zl+1.L/zc):zr+zl+zc;
        near(got.v[0],double(z.real()));near(got.v[1],double(z.imag()));near(got.v[2],double(std::abs(z)));
        near(got.v[3],double(std::arg(z)*180/acosl(-1.L)));
        near(got.v[4],double(1/(2*acosl(-1.L)*sqrtl(L*C*1e-9L))));
        for(unsigned i=0;i<6;++i)assert(got.valid(i));
    }

    RCResult r{};assert(rcResponse(1,1,0,false,r));
    assert(r.gain==1&&r.db==0&&r.phaseDefined&&r.phase==0);
    assert(rcResponse(1,1,0,true,r));
    assert(r.gain==0&&!r.phaseDefined&&std::isinf(r.db)&&r.db<0);
    assert(rcResponse(1,1,1/(2*pi*.001),false,r));
    near(r.gain,std::sqrt(.5));near(r.db,-10*std::log10(2.));near(r.phase,-45);
    assert(rcResponse(1,1,1/(2*pi*.001),true,r));near(r.gain,std::sqrt(.5));near(r.phase,45);
    assert(rcResponse(1e6,1e6,1e9,true,r));
    assert(r.phase>0&&r.phase<1e-12&&r.db<0&&std::isfinite(r.db));
    assert(rcResponse(1e-6,1e-6,1e-9,false,r));
    assert(r.phase<0&&r.db<0&&std::isfinite(r.db));
    assert(!rcResponse(0,1,1,false,r));assert(!rcResponse(1,0,1,false,r));
    assert(!rcResponse(1,1,-1,true,r));
    assert(!rcResponse(NAN,1,1,false,r));assert(!rcResponse(1,INFINITY,1,false,r));

    // Independent cutoff reconstruction and refusal without overwriting output.
    double part=42;
    for(double known: {0.1,1.,2.2,10.,100.})for(double f:{10.,100.,1000.,10000.}) {
        assert(rcSize(known,f,part));
        near(1/(2*pi*0.001*known*part),f);
    }
    part=42;
    assert(!rcSize(0,100,part)&&part==42);
    assert(!rcSize(1,0,part)&&part==42);
    assert(!rcSize(1,NAN,part)&&part==42);
    assert(!rcSize(1e6,1e9,part)&&part==42);
    assert(!rcSize(1e-6,1e-9,part)&&part==42);
    auto &rc=state.rc;
    rc.openDesign();strcpy(rc.designText[0],"2");strcpy(rc.designText[1],"100");
    double actual,deviation;
    assert(rc.designValue(part,actual,deviation));near(part,1000/(2*pi*2*100));
    rc.e12=true;assert(rc.designValue(part,actual,deviation));near(part,.82);
    near(actual,1000/(2*pi*.82*2));near(deviation,100*(actual/100-1));
    // Test the decade join, tie convention, endpoints and inverse monotonicity.
    for(double d:{1e-5,1e-2,1.,100.,1e4}) {
        for(double v:{1.,1.19,1.49,1.79,2.19,2.69,3.29,3.89,4.69,5.59,6.79,8.19,9.9}) {
            const double n[]={1.,1.2,1.5,1.8,2.2,2.7,3.3,3.9,4.7,5.6,6.8,8.2,10.};
            unsigned idx=0;
            for(unsigned j=1;j<13;++j)if(fabs(v-n[j])<fabs(v-n[idx]))idx=j;
            assert(rcNominalE12(v*d,part));near(part,n[idx]*d);
        }
    }
    for(double d:{1e-6,1e-5,1e-2,1.,100.,1e5}) {
        const double n[]={1.,1.2,1.5,1.8,2.2,2.7,3.3,3.9,4.7,5.6,6.8,8.2,10.};
        for(unsigned j=0;j<12;++j){
            double midpoint=(n[j]+n[j+1])*.5*d;
            assert(rcNominalE12(midpoint,part));near(part,n[j]*d);
            assert(rcNominalE12(midpoint*(1+1e-10),part));near(part,n[j+1]*d);
        }
    }
    assert(rcNominalE12(1.1,part));near(part,1.);
    assert(rcNominalE12(1e-6,part));near(part,1e-6);
    assert(rcNominalE12(1e6,part));near(part,1e6);
    assert(!rcNominalE12(1e7,part));
    assert(!rcNominalE12(0,part));
    assert(rcDesign(2,100,true,part,actual,deviation));near(part,.82);assert(deviation<0);
    assert(rcDesign(2,120,true,part,actual,deviation));near(part,.68);assert(deviation<0);
    assert(rcDesign(2,90,true,part,actual,deviation));near(part,.82);assert(deviation>0);
    assert(!strcmp(rc.text[1],"1")&&!strcmp(rc.text[2],"159.154943"));
    assert(rc.readMetric(RCMetric::Cutoff,part));near(part,1000/(2*pi));
    strcpy(rc.text[2],"0");rc.high=true;
    assert(!rc.readMetric(RCMetric::Phase,part)&&!rc.readMetric(RCMetric::Decibels,part));

    double y;
    ControlParams p{2,1,0,8,false};assert(stepResponse(p,0,y));assert(y==0);
    assert(stepResponse(p,1,y));near(y,2*(1-std::exp(-1.)));
    p.second=true;p.damping=1;assert(stepResponse(p,1,y));near(y,2*(1-2/std::exp(1.)));
    p.damping=0;assert(stepResponse(p,3,y));near(y,2*(1-std::cos(3.)));
    assert(overshootFraction(p)==1);
    p.damping=1-1e-10;assert(stepResponse(p,1,y));near(y,2*(1-2/std::exp(1.)),1e-9);
    p.damping=1+1e-10;assert(stepResponse(p,1,y));near(y,2*(1-2/std::exp(1.)),1e-9);
    p.damping=20;assert(stepResponse(p,.00001,y));assert(y>0&&y<1e-9);
    p.gain=-2;assert(stepResponse(p,1,y)&&y<0);
    p.gain=0;assert(stepResponse(p,1,y)&&y==0);
    p.scale=0;assert(!stepResponse(p,1,y));p.scale=1;p.damping=-1;assert(!stepResponse(p,1,y));
    p.damping=1;assert(!stepResponse(p,-1,y));assert(!stepResponse(p,9,y));
    // The Step preset links to the same Systems cache that physical F5 uses.
    // Check all 61 samples, not obsolete display-space unsigned ordinates.
    auto &s=state.response;study::analysis::State panel{};panel.init();
    auto plot=[&](){ControlParams cfg{};assert(s.params(cfg));
        const auto m=ControlState::modelFor(cfg);
        const double w=cfg.second?cfg.scale:1/cfg.scale;
        assert(panel.assignLinked(m,.01*w,100*w,cfg.duration,study::analysis::Source::Step,study::analysis::Step));
        return panel.prepare(study::analysis::Step);};
    for(const char *gain:{"1","-2","0"}){
        strcpy(s.text[0],gain);assert(plot()&&panel.cache.valid);
        for(unsigned i=0;i<study::analysis::samples;++i){
            const double t=8.*i/(study::analysis::samples-1);
            near(panel.cache.step[i],strtod(gain,nullptr)*(-std::expm1(-t)));
        }
    }
    s.second=true;strcpy(s.text[0],"2");strcpy(s.text[2],"2");strcpy(s.text[3],"1");assert(plot());
    for(unsigned i=0;i<study::analysis::samples;++i){
        const double t=8.*i/(study::analysis::samples-1);
        near(panel.cache.step[i],2*(1-(1+2*t)*std::exp(-2*t)));
    }
    s.second=false;strcpy(s.text[0],"0");strcpy(s.text[4],"1000");
    assert(!plot()&&!panel.cache.valid); // 61 samples cannot resolve this pole.
    ControlParams current;double t;
    assert(s.current(current,t,y)&&t==1000&&y==0); // exact endpoint remains available.
    printf("PASS 162 independent complex RLC rows, RC endpoints/extremes, step critical limit, signed 61-point linked cache, endpoint and unresolved window; Engineering state=%zu bytes\n",sizeof(State));
}
