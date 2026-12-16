#include "PlotMeasure.h"
#include "ComplexMath.h"
#include <initializer_list>
#include <cassert>
#include <cmath>
#include <cstdio>
using namespace track;
using plane::pi;
enum Family {Circle,Reverse,Ellipse,Offset,Segment1,Spiral,Cardioid,Double,Loop,Negative,
             Sharp,Odd,Jump,Cross,Flat,Abs,Asym,Invalid,Astroid,Rose,Aliased};
struct Source {
    Family which;
    double height;
    unsigned steps,polls,until;
    void reset(Family f,unsigned stop=0,double r=1) {
        which=f;steps=polls=0;until=stop;height=r;
    }
    bool stop() {return ++polls==until;}
    bool eval(double t,Point &p) {
        ++steps;
        const double a=height;
        switch(which) {
        case Circle:p={a*cos(t),a*sin(t)};break;
        case Reverse:p={a*cos(t),-a*sin(t)};break;
        case Ellipse:p={2*a*cos(t),a*sin(t)};break;
        case Offset:p={a+3*cos(t),a+3*sin(t)};break;
        case Segment1:p={3*t,4*t};break;
        case Spiral:p={a*t*cos(t),a*t*sin(t)};break;
        case Cardioid:p={(1+cos(t))*cos(t),(1+cos(t))*sin(t)};break;
        case Double:p={cos(2*t),sin(2*t)};break;
        case Loop:p={sin(t),sin(2*t)};break;
        case Negative:p={-a*cos(t),-a*sin(t)};break;
        case Sharp:p={t*t,t*t*t};break;
        case Odd:p={t*t*t,t*t*t*t};break;
        case Jump:p={t,t<0?-2.:2.};break;
        case Cross:p={t*t,t};break;
        case Flat:p={1,3};break;
        case Abs:p={t,fabs(t)};break;
        case Asym:if (!t) return false;p={t,1/t};break;
        case Invalid:p={NAN,t};break;
        case Astroid:{double x=cos(t),y=sin(t);p={x*x*x,y*y*y};break;}
        case Rose:{double r=cos(4*t);p={r*cos(t),r*sin(t)};break;}
        case Aliased:p={cos(252*t),sin(252*t)};break;
        }
        return true;
    }
};
static void results() {
    Span loop{0,2*pi};
    Measure report{};Source s{};
    for (auto shape:{Circle,Reverse,Negative,Double,Offset}) {
        for(double scale:{1.e-20,1.,123.45,1.e17}) {
            if (shape==Offset && scale>1.e8) continue;
            s.reset(shape,0,scale);
            const auto w=measure(s,loop,report);
            assert(w==Status::OK && s.steps==514 && report.closed);
            const double r=shape==Double?1.:shape==Offset?3.:scale;
            const double length=2*pi*r*(shape==Double?2:1);
            const double area=pi*r*r*(shape==Double?2:shape==Reverse?-1:1);
            assert(fabs(report.length-length)<fabs(length)*1.e-6);
            assert(fabs(report.area-area)<fabs(area)*1.e-5);
        }
    }
    for(auto shape:{Ellipse,Cardioid,Loop,Spiral,Segment1}) {
        s.reset(shape);
        const auto w=measure(s,loop,report);
        printf("shape %d status %u eval %u L %.12g A %.12g closed %d\n",int(shape),unsigned(w),s.steps,
               report.length,report.area,int(report.closed));fflush(stdout);
        assert(w==Status::OK);
        if(shape==Spiral || shape==Segment1) {
            assert(!report.closed && report.area==0);
            const double b=loop.hi;
            const double want=shape==Spiral?.5*(b*sqrt(1+b*b)+asinh(b)):5*b;
            assert(fabs(report.length-want)<want*1.e-6);
        } else {
            assert(report.closed);
            const double a=shape==Ellipse?2*pi:shape==Loop?0:1.5*pi;
            const double l=shape==Ellipse?9.688448220547676:shape==Loop?9.42943129694392:8;
            assert(fabs(report.area-a)<1.e-5 && fabs(report.length-l)<1.e-4);
        }
    }
    for(auto shape:{Astroid,Rose}) {
        s.reset(shape);assert(measure(s,loop,report)==Status::OK && report.closed);
        assert(s.steps<=1652);
        if (shape==Astroid) {
            assert(s.steps>514 && fabs(report.length-6.)<1.e-6 && fabs(report.area-3*pi/8)<1.e-6);
            const unsigned polls=s.polls;
            for(unsigned i=1;i<=polls;++i) {
                s.reset(shape,i);Measure unchanged{3,4,true};
                assert(measure(s,loop,unchanged)==Status::Stopped);
                assert(unchanged.length==3 && unchanged.area==4 && unchanged.closed);
            }
            printf("Refined cusp: %u cancellation checkpoints\n",polls);
        } else assert(fabs(report.area-pi/2)<4.e-5);
    }
    for(auto shape:{Jump,Flat,Invalid,Aliased,Asym}) {
        s.reset(shape);const auto old=report;const auto w=measure(s,{-pi,pi},report);
        assert(w!=Status::OK && old.length==report.length && old.area==report.area);
    }
    s.reset(Circle);assert(measure(s,loop,report)==Status::OK);const auto m=s.polls;
    for(unsigned i=1;i<=m;++i) {
        s.reset(Circle,i);Measure unchanged{3,4,true};
        assert(measure(s,loop,unchanged)==Status::Stopped);
        assert(s.steps<=(i-1)*8 && unchanged.length==3 && unchanged.area==4 && unchanged.closed);
    }
    printf("Measures: %u successful cancellation checkpoints\n",m);
}
static void gradients(){
    Source s{};Span loop{0,2*pi};Tangent t{};Segment segment{};
    const View v{0,0,.04,248,87};
    for(unsigned j=0;j<=2000;++j) {
        const double theta=loop.at(j,2000);
        s.reset(Circle);assert(slope(s,loop,theta,t)==Status::OK);
        assert(s.steps<=5 && t.line(v,segment));
        assert(fabs(t.rate.x+sin(theta))<2.e-8 && fabs(t.rate.y-cos(theta))<2.e-8);
        if (j==0 || j==1000 || j==2000) assert(t.vertical());
        if (j==500 || j==1500) assert(!t.vertical() && fabs(t.rate.y/t.rate.x)<1.e-8);
        s.reset(Segment1);assert(slope(s,loop,theta,t)==Status::OK);
        assert(fabs(t.rate.x-3)<1.e-9 && fabs(t.rate.y-4)<1.e-9);
    }
    for(auto shape:{Sharp,Odd,Jump,Flat,Invalid,Abs,Asym}) {
        s.reset(shape);const auto a=t;
        assert(slope(s,{-1,1},0,t)!=Status::OK);
        assert(t.rate.x==a.rate.x && t.rate.y==a.rate.y);
    }
    s.reset(Cross);assert(slope(s,{-1,1},0,t)==Status::OK && t.vertical());
    s.reset(Circle);assert(slope(s,loop,pi,t)==Status::OK);const auto m=s.polls;
    for(unsigned i=1;i<=m;++i) {
        s.reset(Circle,i);assert(slope(s,loop,pi,t)==Status::Stopped);
    }
    printf("Tangents: 4002 analytic checks, %u successful cancellation checkpoints\n",m);
}
int main(){gradients();results();}

