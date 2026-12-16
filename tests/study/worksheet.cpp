#include "ComplexSheet.h"
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <cstdio>
#include <random>
using namespace plane;
struct Host {
    static bool parse(const char *t,double &v) {
        char *end=nullptr;v=std::strtod(t,&end);
        return end!=t && *end==0 && std::isfinite(v);
    }
    static void format(char (&buf)[32],double v) {
        const int n=std::snprintf(buf,sizeof(buf),"%.14g",v);
        assert(n>0 && unsigned(n)<sizeof(buf));
    }
};
using Form=Sheet<Host>;
static void enter(Form &s,const char *value) {
    assert(std::strlen(value)<sizeof(s.raw[0]));
    strcpy(s.raw[s.focus],value);s.changed();
}
static void result(Form &s,const char *expected) {
    s.run();assert(s.visible && s.why==Why::OK);
    char line[192];assert(s.write(line) && !strcmp(line,expected));
    s.visible=false;
}
static void check(bool deg) {
    Form s{};s.init(deg);
    result(s,"3+4*i");
    s.toggle();assert(s.src[0].polarInput && !strcmp(s.raw[0],"5"));
    s.toggle();result(s,"3+4*i");
    s.action(Action::Add);result(s,"4+2*i");
    s.action(Action::Subtract);result(s,"2+6*i");
    s.action(Action::Product);result(s,"11-2*i");
    s.action(Action::Divide);result(s,"-1+2*i");
    s.action(Action::Square);result(s,"-7+24*i");
    s.action(Action::Conjugate);result(s,"3-4*i");
    s.action(Action::Reciprocal);result(s,"0.12-0.16*i");
    s.action(Action::Root);result(s,"2+1*i");
    s.action(Action::Add);s.move(true);assert(s.focus==3);
    enter(s,"");s.run();assert(!s.visible && s.why==Why::Number && s.focus==3);
    s.toggle();assert(!s.src[1].polarInput && s.why==Why::Number && s.focus==3);
    s.action(Action::Convert);result(s,"3+4*i");assert(s.focus==0);
    s.action(Action::Divide);s.run();assert(!s.visible && s.focus==3);
    enter(s,"0");s.move(true);enter(s,"0");s.run();
    assert(!s.visible && s.focus==2 && s.why==Why::Zero);
    s.toggle();assert(s.src[1].polarInput);
    enter(s,"-2");s.run();assert(!s.visible && s.focus==2 && s.why==Why::Radius);
    enter(s,"1");s.move(false);enter(s,"999999");s.run();
    assert(!s.visible && s.focus==3 && s.why==Why::Angle);
    enter(s,deg?"90":"0");result(s,deg?"4-3*i":"3+4*i");
    s.action(Action::Convert);enter(s,"0");s.move(false);enter(s,"0");
    s.run();assert(s.visible && s.z.zero());
    char line[192]="unchanged";s.select(true);assert(!s.write(line));
    assert(s.why==Why::NoArg && !strcmp(line,"unchanged"));
    s.select(true);assert(s.write(line) && !strcmp(line,"0"));
    s.visible=false;s.action(Action::Reciprocal);s.run();
    assert(!s.visible && s.why==Why::Zero && s.focus==0);
    s.action(Action::Root);enter(s,"-16");result(s,"4*i");
    s.action(Action::Convert);s.run();s.select(true);assert(s.write(line));
    assert(!strcmp(line,deg?"180":"3.1415926535898"));
    s.visible=false;s.toggle();s.move(false);
    assert(s.focus==1);
    if (deg) {enter(s,"270");result(s,"-16*i");}
}
struct Wide:Host {
    static void format(char (&buf)[32],double v) {
        if (v==5) strcpy(buf,"12345678901234567890123456");else Host::format(buf,v);
    }
};
int main() {
    static_assert(sizeof(Form)<=256,"form must fit a small transient scratch");
    check(false);check(true);
    Sheet<Wide> wide{};wide.init(true);wide.toggle();
    assert(wide.why==Why::Scale && !wide.src[0].polarInput && !strcmp(wide.raw[0],"3"));
    wide.run();assert(wide.visible && wide.z.x==3 && wide.z.y==4);
    std::mt19937 rng(88319);unsigned n=0;
    for(int i=0;i<5000;++i) {
        const bool degrees=i&1;
        Form s{};s.init(degrees);
        const double x=(int(rng()%200000000)-100000000)*1e-6;
        const double y=(int(rng()%200000000)-100000000)*1e-6;
        snprintf(s.raw[0],sizeof(s.raw[0]),"%.6f",x);
        snprintf(s.raw[1],sizeof(s.raw[1]),"%.6f",y);
        s.run();assert(s.visible);const XY a=s.z;
        char original[192],next[192];assert(s.write(original));s.visible=false;
        for(int k=0;k<7;++k) {
            s.toggle();s.run();assert(s.visible && s.z.x==a.x && s.z.y==a.y);
            assert(s.write(next) && !strcmp(next,original));s.visible=false;++n;
        }
        const double theta=s.src[0].preview[1];enter(s,"7");s.run();assert(s.visible);
        const auto expected=polar(7,theta,degrees);
        assert(s.z.x==expected.x && s.z.y==expected.y);
    }
    printf("Sheet: %u stable complete text outputs, 5000 partial edits, both angle modes, size %zu\n",n,sizeof(Form));
}
