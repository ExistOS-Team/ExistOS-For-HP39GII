// Independent classroom coordinate and field checks against actual mixed-layer
// implementation. Ordinary formulae only; no physical device or user files.
#include "CalcMixedPlot.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>
#include <array>
#include <algorithm>

namespace {
using namespace calc_mixed;
using P=std::array<long double,2>;
constexpr long double PI=3.14159265358979323846264338327950288L;
struct Draw {
    std::vector<track::Segment> lines;
    void line(track::Segment s){ lines.push_back(s); }
};
P screen(const View &v,P p) {
    return {(p[0]-v.xmin)*(v.w-1)/(v.xmax-v.xmin),
            (v.ymax-p[1])*(v.h-1)/(v.ymax-v.ymin)};
}
P world(const View &v,long double px,long double py) {
    return {v.xmin+(v.xmax-v.xmin)*px/(v.w-1),
            v.ymax-(v.ymax-v.ymin)*py/(v.h-1)};
}
long double distance(P p,const track::Segment &q) {
    long double dx=int(q.u)-int(q.x),dy=int(q.v)-int(q.y);
    long double n=dx*dx+dy*dy;
    long double a=n?((p[0]-q.x)*dx+(p[1]-q.y)*dy)/n:0;
    a=std::max(0.L,std::min(1.L,a));
    return hypotl(p[0]-q.x-a*dx,p[1]-q.y-a*dy);
}
Draw replay(const track::Tape<tapeBytes> &tape) {
    Draw d;
    assert(tape.complete && tape.replay(d));
    return d;
}
void point_check(const Layer &l,Kind kind,double t,bool deg,P p) {
    track::Point got{};
    assert(l.position(kind,t,deg,got));
    assert(fabsl(got.x-p[0])<2e-11L && fabsl(got.y-p[1])<2e-11L);
}
void curves(){
    const View v{-4,4,-3,3,256,98};
    for(bool deg:{false,true}) {
        for(int shape=0;shape<4;++shape){
            Kind kind=shape<2?Kind::Param:Kind::Polar;
            Draft d;d.preset(kind,deg);
            if(shape==1)std::strcpy(d.raw[0],"2*cos(t)");
            if(shape==3)std::strcpy(d.raw[0],"-1");
            Layer l{};track::Tape<tapeBytes> tape{};
            assert(l.commit(kind,d,deg)==Status::Ready);
            l.sample(kind,v,deg,nullptr,tape);
            assert(l.status==Status::Ready);
            const Draw drawn=replay(tape);
            assert(drawn.lines.size()>25);
            std::vector<P> ideal;
            for(int i=0;i<=720;++i) {
                const long double q=2*PI*i/720;
                double input=deg?double(i)/2:double(q);
                long double r=shape==2?1-cosl(q):shape==3?-1:1;
                P p=shape==1?P{2*cosl(q),sinl(q)}:P{r*cosl(q),r*sinl(q)};
                point_check(l,kind,input,deg,p);
                P projected=screen(v,p);
                ideal.push_back(projected);
                long double nearest=1e6L;
                for(const auto &line:drawn.lines) nearest=std::min(nearest,distance(projected,line));
                if(nearest>2)std::printf("miss shape=%d deg=%d q=%Lg near=%Lg\n",shape,int(deg),q,nearest);
                assert(nearest<=2);
            }
            for(const auto &line:drawn.lines){
                // Endpoints of each emitted segment must lie on the true
                // curve within normal one/two-pixel approximation.
                for(const P p:{P{static_cast<long double>(line.x),static_cast<long double>(line.y)},P{static_cast<long double>(line.u),static_cast<long double>(line.v)}}) {
                    long double nearest=1e6L;
                    for(const P &q:ideal) nearest=std::min(nearest,hypotl(p[0]-q[0],p[1]-q[1]));
                    assert(nearest<=2);
                }
            }
            printf("PASS curve %d DEG=%d: 721 independent points; %zu segments\n",shape,int(deg),drawn.lines.size());
        }
    }
    for(const char *formula:{"1/t","sqrt(t)"}) {
        Layer l{};track::Tape<tapeBytes> tape{}; Draft d;d.preset(Kind::Param,false);
        strcpy(d.raw[0],"t");strcpy(d.raw[1],formula);
        strcpy(d.bound[0],"-2");strcpy(d.bound[1],"2");
        assert(l.commit(Kind::Param,d,false)==Status::Ready);
        track::Point x{};
        if(!strcmp(formula,"1/t")) assert(!l.position(Kind::Param,0,false,x));
        else assert(!l.position(Kind::Param,-1,false,x));
        l.sample(Kind::Param,v,false,nullptr,tape);
        assert(l.status==Status::Ready);
        auto drew=replay(tape);
        assert(drew.lines.size()>10);
        unsigned left=0,right=0;
        for(auto s:drew.lines){
            if(!strcmp(formula,"1/t")){
                // Poles cannot bridge the two disconnected branches.
                assert((s.x<127.5)==(s.u<127.5));
                left+=s.x<127.5;right+=s.x>127.5;
            } else { assert(s.x>=127 && s.u>=127);right++; }
        }
        assert(right>5);
        if(!strcmp(formula,"1/t")) assert(left>5);
        printf("PASS invalid/discontinuous param %s: %zu segments\n",formula,drew.lines.size());
    }
}
enum F { East,West,North,South,Rot,Diagonal,Saddle,Zero,Pole,SqrtDomain };
const char *formulas[][2]={{"1","0"},{"-1","0"},{"0","1"},{"0","-1"},{"-y","x"},
                          {"1","1"},{"x","-y"},{"0","0"},{"1/x","0"},{"sqrt(x)","0"}};
P field(F f,long double x,long double y) {
    switch(f){
        case East:return {1,0};case West:return {-1,0};
        case North:return {0,1};case South:return {0,-1};
        case Rot:return {-y,x};case Diagonal:return {1,1};
        case Saddle:return {x,-y};case Zero:return {0,0};
        case Pole:return {x==0?NAN:1/x,0};
        case SqrtDomain:return {x<0?NAN:sqrtl(x),0};
    }
    assert(false);return {NAN,NAN};
}
void shaft(const View &v,long double x,long double y,P uv,const track::Segment &s,
           const track::Segment &h1,const track::Segment &h2){
    assert(s.u<v.w && s.x<v.w && s.v<v.h && s.y<v.h);
    assert(h1.u<v.w&&h2.u<v.w&&h1.v<v.h&&h2.v<v.h);
    const long double dx=int(s.u)-int(s.x),dy=int(s.v)-int(s.y);
    const long double len=hypotl(dx,dy);
    const long double ex=uv[0]*(v.w-1)/(v.xmax-v.xmin);
    const long double ey=-uv[1]*(v.h-1)/(v.ymax-v.ymin);
    const long double el=hypotl(ex,ey);
    assert(len>=8.5L&&len<=11.5L&&el>0);
    assert((dx*ex+dy*ey)/(len*el)>.97L);
    assert(fabsl((int(s.u)+int(s.x))*.5L-x)<=.51L);
    assert(fabsl((int(s.v)+int(s.y))*.5L-y)<=.51L);
    assert(h1.x==s.u && h2.x==s.u && h1.y==s.v && h2.y==s.v);
    P a{static_cast<long double>(int(h1.u)-int(h1.x)),static_cast<long double>(int(h1.v)-int(h1.y))};
    P b{static_cast<long double>(int(h2.u)-int(h2.x)),static_cast<long double>(int(h2.v)-int(h2.y))};
    assert(a[0]*dx+a[1]*dy<0 && b[0]*dx+b[1]*dy<0);
    assert((a[0]*dy-a[1]*dx)*(b[0]*dy-b[1]*dx)<0);
}
bool stop_now(){return true;}
void vectors(){
    for(const View v:{View{-4,4,-3,3,256,98},View{-2,6,-4,2,256,98},
                      View{-10,30,-1,3,256,98}}){
        for(int f=East;f<=SqrtDomain;++f){
            Draft d;d.preset(Kind::Field,false);
            strcpy(d.raw[0],formulas[f][0]);strcpy(d.raw[1],formulas[f][1]);
            Layer l{};track::Tape<tapeBytes> tape{};
            assert(l.commit(Kind::Field,d,false)==Status::Ready);
            l.sample(Kind::Field,v,false,nullptr,tape);
            assert(l.status==Status::Ready);
            auto drawn=replay(tape);
            unsigned direction=0,zero=0,invalid=0,cursor=0;
            // Independent expected sample centres based on specified rule.
            for(unsigned row=0;row<5;++row) for(unsigned col=0;col<13;++col){
                const long double x=(v.w-1)/2.L+(int(col)-6)*20;
                const long double y=(v.h-1)/2.L+(int(row)-2)*20;
                auto xy=world(v,x,y);
                P uv=field(F(f),xy[0],xy[1]);
                if(!std::isfinite(uv[0])||!std::isfinite(uv[1])) {invalid++;continue;}
                assert(cursor<drawn.lines.size());
                auto a=drawn.lines[cursor++];
                if(uv[0]==0&&uv[1]==0){
                    ++zero;
                    assert(a.x==a.u && a.y==a.v);
                    assert(fabsl(a.x-x)<=.5L&&fabsl(a.y-y)<=.5L);
                } else {
                    ++direction;
                    assert(cursor+1<drawn.lines.size());
                    const auto h1=drawn.lines[cursor++],h2=drawn.lines[cursor++];
                    shaft(v,x,y,uv,a,h1,h2);
                }
            }
            assert(cursor==drawn.lines.size() && invalid+zero+direction==65);
            printf("PASS field=%d window=[%g,%g]x[%g,%g] dir=%u zero=%u invalid=%u\n",
                   f,v.xmin,v.xmax,v.ymin,v.ymax,direction,zero,invalid);
            l.sample(Kind::Field,v,false,stop_now,tape);
            Draw stopped;
            assert(l.status==Status::Stopped&&!tape.complete&&!tape.replay(stopped));
        }
    }
}
void transactions(){
    const View view{-4,4,-3,3,256,98};
    Layers s(false);
    for(Kind k:{Kind::Param,Kind::Polar,Kind::Field}){assert(s.add(k,false));s.toggle(false);}
    assert(s.active()&&s.size==3);
    auto validate=[&](const View &v,bool deg){s.prepare(v,deg,nullptr);
        for(unsigned i=0;i<s.size;++i){auto *t=s.getTape(i,nullptr);assert(t&&t->complete&&s.at(i).prepared&&s.at(i).status==Status::Ready);}
    };
    validate(view,false);
    for(unsigned i=0;i<3;++i){
        assert(s.at(i).defaultRange);s.selected=i;s.beginEdit();
        Draft accepted{};s.at(i).draft.load(accepted);const auto id=s.ids[i];
        std::strcpy(s.edit.raw[0],"(");assert(!s.save(false));
        Draft after{};s.at(i).draft.load(after);
        assert(s.ids[i]==id&&s.at(i).enabled&&s.at(i).prepared&&!std::memcmp(&accepted,&after,sizeof(accepted)));
        s.leaveEdit();
    }
    s.syncAngle(true);assert(s.at(0).span.hi==360 && s.at(1).span.hi==360);
    validate(view,true);s.selected=0;s.beginEdit();s.customRange=true;
    strcpy(s.edit.bound[0],"10");strcpy(s.edit.bound[1],"20");assert(s.save(true));
    s.syncAngle(false);assert(s.at(0).span.lo==10 && s.at(0).span.hi==20);
    assert(fabs(s.at(1).span.hi-2*double(PI))<1e-12);
    validate(View{-2,6,-4,2,256,98},false);
    puts("PASS three independent layers, bad edit rollback, default angle range vs custom, view preparation");
}
}
int main(){ curves();vectors();transactions(); }
