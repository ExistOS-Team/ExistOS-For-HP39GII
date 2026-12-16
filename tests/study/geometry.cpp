#include "PlotTrace.h"
#include "ComplexMath.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <random>
using namespace track;
struct Sink {
    Segment expected;unsigned count;
    void line(Segment got) {
        assert(got.x==expected.x && got.y==expected.y && got.u==expected.u && got.v==expected.v);
        ++count;
    }
};
static void packets(){
    unsigned n[3]={};
    for(int dx=-255;dx<=255;++dx) for(int dy=-126;dy<=126;++dy) {
        const uint8_t x=uint8_t(dx<0?-dx:0),y=uint8_t(dy<0?-dy:0);
        const Segment s={x,y,uint8_t(x+dx),uint8_t(y+dy)};
        Tape<6> t{};t.reset();
        Sink sink{s,0};t.append(s);assert(!t.replay(sink));
        t.finish(true);assert(t.replay(sink) && sink.count==1 && t.used>=4 && t.used<=6);
        ++n[t.used-4];
        t.reset();t.append(s);t.append(Segment{250,120,1,1});t.finish(true);
        assert(t.full && !t.replay(sink) && sink.count==1);
    }
    printf("Tape: %u + %u + %u short / medium / long displacements, all overflow replays declined\n",n[0],n[1],n[2]);
}
static int bits(long double x,long double y) {
    return (x<0)+2*(x>247)+4*(y<0)+8*(y>86);
}
static bool reference(long double &x,long double &y,long double &u,long double &v) {
    for (int i=0;i<12;++i) {
        const int a=bits(x,y),b=bits(u,v);
        if (!(a|b)) return true;
        if (a&b) return false;
        const int side=a?a:b;
        long double px,py;
        if (side&3) {
            px=side&1?0:247;
            py=y+(v-y)*(px-x)/(u-x);
        } else {
            py=side&4?0:86;
            px=x+(u-x)*(py-y)/(v-y);
        }
        if (a) {x=px;y=py;} else {u=px;v=py;}
    }
    assert(false);return false;
}
static void clipping(){
    View panel{0,0,1,248,87};
    std::mt19937 rng(232319);
    unsigned ok=0,miss=0,ties=0;
    for(int i=0;i<200000;++i) {
        int scale=i%3?1:200000;
        Point p{(int(rng()%820)-300)*double(scale),(int(rng()%300)-105)*double(scale)};
        Point q{(int(rng()%820)-300)*double(scale),(int(rng()%300)-105)*double(scale)};
        if(i%11==0) q.y=p.y;
        if(i%17==0) q.x=p.x;
        long double x=p.x,y=p.y,u=q.x,v=q.y;
        Segment s{};
        const bool hit=clip(panel,p,q,s),valid=reference(x,y,u,v);
        if (hit!=valid) {
            if (hit && s.x==s.u && s.y==s.v && !bits(s.x,s.y)) ++ties;
            else {printf("clip %g,%g->%g,%g %d/%d\n",p.x,p.y,q.x,q.y,int(hit),int(valid));fflush(stdout);assert(false);}
        } else if (hit) {
            assert(fabsl(x-s.x)<.500001L && fabsl(y-s.y)<.500001L &&
                   fabsl(u-s.u)<.500001L && fabsl(v-s.v)<.500001L);
            ++ok;
        } else ++miss;
    }
    printf("Clipping: %u intersected, %u outside, %u single-pixel corner ties\n",ok,miss,ties);
}
struct Test {
    unsigned k,calls,lo,hi;bool stopped;
    bool eval(double t,Point &z) {++calls;z={t,sin(t*k)};return true;}
    bool stop() const {return stopped;}
    void line(Segment a) {
        lo=std::min(lo,unsigned(std::min(a.y,a.v)));hi=std::max(hi,unsigned(std::max(a.y,a.v)));
    }
};
static void aliases() {
    unsigned n=0,mins=87,skips=0;
    for(unsigned panels:{53u,127u}) for (unsigned wave:{1u,2u,3u,5u,11u,13u,31u,53u,61u,64u,67u,106u,127u,128u,254u}) {
        Test t{wave,0,87,0,false};View v{0,0,.025,248,87};
        Plot<Test> p{t,{0,2*plane::pi},{}};
        assert(p.fit(v));
        assert(p.scan(v,panels));
        assert(t.lo<t.hi);
        mins=std::min(mins,t.hi-t.lo);skips+=p.report.omitted;
        if (t.hi-t.lo<50) {
            printf("alias warning: panels %u k%u amplitude %u\n",panels,wave,t.hi-t.lo);
            fflush(stdout);assert(false);
        }
        ++n;
    }
    printf("Sampling: %u waves, min vertical extent %u pixels (%u unjoined leaves)\n",n,mins,skips);
}
static void schedules(){
    unsigned n=0;
    for(unsigned panels=1;panels<=128;++panels) for(unsigned depth=0;depth<=3;++depth) {
        Test src{253,0,87,0,false};View v{0,0,.035,248,87};
        Plot<Test> p{src,{-plane::pi,plane::pi},{}};
        assert(p.scan(v,panels,depth) && p.report.calls==src.calls && p.report.calls<=panels*(2u<<depth)+1);
        ++n;
    }
    printf("Sampler bounds: all %u panel/depth settings\n",n);
}
int main(){packets();clipping();aliases();schedules();}
