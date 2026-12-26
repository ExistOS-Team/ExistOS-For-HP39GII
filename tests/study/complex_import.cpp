#include "../../System/applications/user/workbench/ComplexImport.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
int main(){
    cpx_transfer::Pair p;
    auto ok=[&](const char*s,double x,double y){
        assert(cpx_transfer::read(s,p));assert(!strcmp(p.source,s));
        assert(fabs(p.z.x-x)<1e-12*fmax(1.,fabs(x))&&fabs(p.z.y-y)<1e-12*fmax(1.,fabs(y)));};
    ok("3+4*i",3,4);ok("-3-4*i",-3,-4);ok("i",0,1);ok("-i",0,-1);ok("i/3",0,1./3);
    ok("(7+6*i)/21",1./3,2./7);ok("(-7-6*i)/21",-1./3,-2./7);ok("7*i/3",0,7./3);
    ok("1/3+2/7*i",1./3,2./7);ok("0-3*i",0,-3);ok("0*i",0,0);ok("1e-3-2e-6*i",.001,-.000002);
    ok("i+3",3,1);ok("3+i",3,1);ok("(3+i)",3,1);ok("1e20+1e-15*i",1e20,1e-15);
    const char *bad[]={"sqrt(2)+i","i*sqrt(3)+1","1 2+i","3+i+i","(1+i)/0","i/1e3","i/","x+i","1e999+i","3+4*i;","3+4*i+","3+4*i*2","(i+i)/2","1+i/0","3+4*i/...","0+i*1e-100"};
    for(auto s:bad)assert(!cpx_transfer::read(s,p));
    assert(cpx_transfer::read("(7+6*i)/21",p));
    plane::Inspection f{};f.degrees=true;assert(cpx_transfer::load(f,p));
    char out[192];assert(f.write(out)&&!strcmp(out,"(7+6*i)/21"));
    auto number=[&](double expected){assert(f.write(out));double v;assert(study::parseDecimal(out,v));assert(fabs(v-expected)<=2e-14*fmax(1.,fabs(expected)));};
    f.select(false);number(1./3);f.select(false);number(2./7);
    f.select(false);number(hypot(1./3,2./7));f.select(false);number(atan2(2./7,1./3)*180/plane::pi);
    f.degrees=false;number(atan2(2./7,1./3));f.select(false);assert(f.write(out)&&!strcmp(out,"(7+6*i)/21"));
    f.select(true);f.select(false);assert(f.write(out)&&!strcmp(out,"(7+6*i)/21"));
    assert(cpx_transfer::read("0*i",p)&&cpx_transfer::load(f,p));f.select(true);assert(!f.write(out)&&f.why==plane::Why::NoArg);
    f.select(false);assert(f.write(out)&&!strcmp(out,"0*i"));f.visible=false;assert(!f.write(out));
    puts("PASS signed/rational complex inspection, refusal, exact source retention, components, phase DEG/RAD and undefined phase");
}
