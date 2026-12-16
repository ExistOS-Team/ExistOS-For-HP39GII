#include "PlotTrace.h"
#include "ComplexMath.h"
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <random>
#include <cstring>
#include <algorithm>
#include <vector>
using namespace track;
using plane::pi;
struct Raster {
    static constexpr int w=248,h=87;
    unsigned char bits[w*h];
    void clear() {std::memset(bits,0,sizeof(bits));}
    void line(Segment s) {
        int x=s.x,y=s.y,u=s.u,v=s.v;
        int ax=abs(x-u),ay=-abs(y-v),e=ax+ay,dx=x<u?1:-1,dy=y<v?1:-1;
        for (;;) {
            assert(x>=0 && x<w && y>=0 && y<h);
            bits[w*y+x]=1;
            if (x==u && y==v) break;
            const int z=e*2;
            if (z>=ay) {e+=ay;x+=dx;}
            if (z<=ax) {e+=ax;y+=dy;}
        }
    }
    bool near(int x,int y,int d) const {
        for(int j=std::max(0,y-d);j<=std::min(y+d,h-1);++j)
            for(int i=std::max(0,x-d);i<=std::min(x+d,w-1);++i)
                if (bits[j*w+i]) return true;
        return false;
    }
};
static View frame(){return {0,0,.05,Raster::w,Raster::h};}
enum Shape {Circle,Ellipse,Lissa,Cardioid,Spiral,Rose,Cusp,Spokes,Wave,Flat,Line,Invalid,Deg,Depth,Gap,Jump,Inv,Tan};
struct Source {
    Raster raw;Tape<824> tape;
    Shape type;
    unsigned calls,stops,at;
    double origin;
    void clear(Shape which,unsigned when=0) {
        type=which;raw.clear();tape.reset();calls=stops=0;at=when;
    }
    bool stop() {return ++stops==at;}
    bool eval(double t,Point &p) {
        ++calls;
        const double x=t-origin;
        switch (type) {
        case Circle:p={cos(t),sin(t)};break;
        case Ellipse:p={3*cos(t),sin(t)};break;
        case Lissa:p={sin(3*t),sin(4*t+.5)};break;
        case Cardioid:case Spiral:case Rose:case Spokes:case Deg:{
            const double r=type==Cardioid?1+cos(t):type==Spiral?t:type==Rose?sin(5*t):
                           type==Deg?1:cos(21*t);
            const auto z=plane::polar(r,t,type==Deg);
            p={z.x,z.y};break;
        }
        case Cusp:p={cos(t)*cos(t)*cos(t),sin(t)*sin(t)*sin(t)};break;
        case Wave:p={t,sin(t)};break;
        case Flat:p={1,3};break;
        case Line:p={t,.3*t+.2};break;
        case Invalid:return false;
        case Depth:p={cos(t),sin(128*t)};break;
        case Gap:if(fabs(x)<.4) return false;p={t,sin(t)};break;
        case Jump:p={t,x<0?-1.5:1.5};break;
        case Inv:if (!x) return false;p={t,1./x};break;
        case Tan:p={t,tan(x)};break;
        }
        return true;
    }
    void line(Segment s) {raw.line(s);tape.append(s);}
    void compare(bool want=true) {
        tape.finish(want);
        Raster restored{};const auto n=calls;
        const bool ok=tape.replay(restored);
        if (want && !tape.full) assert(ok && !std::memcmp(raw.bits,restored.bits,sizeof(raw.bits)));
        else assert(!ok);
        assert(calls==n);
    }
};
static Point reference(Shape k,long double t) {
    long double x=0,y=0;
    switch(k) {
    case Deg:t=t*acosl(-1.L)/180;
        // fall through
    case Circle:x=cosl(t);y=sinl(t);break;
    case Ellipse:x=3*cosl(t);y=sinl(t);break;
    case Lissa:x=sinl(3*t);y=sinl(4*t+.5L);break;
    case Cardioid:case Spiral:case Rose:case Spokes:{
        const long double r=k==Cardioid?1+cosl(t):k==Spiral?t:k==Rose?sinl(5*t):cosl(21*t);
        x=r*cosl(t);y=r*sinl(t);break;
    }
    case Cusp:x=powl(cosl(t),3);y=powl(sinl(t),3);break;
    case Wave:x=t;y=sinl(t);break;
    case Flat:x=1;y=3;break;
    case Line:x=t;y=.3L*t+.2L;break;
    default:assert(false);
    }
    return {double(x),double(y)};
}
static void curves() {
    Source s{};
    unsigned total=0,clipped=0;
    for(auto k:{Circle,Ellipse,Lissa,Cardioid,Spiral,Rose,Cusp,Spokes,Wave,Flat,Line,Deg}) {
        s.clear(k);
        Span range={0,2*pi};
        if (k==Spiral) range.hi*=3;
        if (k==Deg) range.hi=360;
        if (k==Line || k==Wave) range={-7,7};
        if (k==Flat) range={1,3};
        Plot<Source> model{s,range,{}};
        View v=frame();
        assert(model.fit(v) && model.report.calls==131 && v.good());
        s.clear(k);
        const int panels=k==Spokes?127:53;
        assert(model.scan(v,panels,3));
        assert(s.calls==model.report.calls && s.calls<=unsigned(16*panels+1));
        s.compare();unsigned far=0,out=0,near=0;
        for(int i=0;i<=5000;++i) {
            Point p=v.project(reference(k,range.at(i,5000)));
            if (v.side(p)) {++out;continue;}
            int x=int(p.x+.5),y=int(p.y+.5);
            if (!s.raw.near(x,y,2)) ++far;
            if (!s.raw.near(x,y,1)) ++near;
        }
        printf("shape %-2d calls %4u lines %4u bytes %4u sat=%d omit=%u ideal misses 1px=%u 2px=%u outside=%u\n",
            k,s.calls,model.report.segments,s.tape.used,s.tape.full,model.report.omitted,near,far,out);
        fflush(stdout);
        assert(!far && !out && model.report.omitted==0);
        assert(!s.tape.full);
        total+=s.calls;clipped+=out;
    }
    printf("Reference curves: %u source calls beyond auto-fit, %u outside, 60012 ideal points\n",total,clipped);
}
static void discontinuities(){
    Source s{};View v=frame();unsigned n=0,omitted=0,missing=0;
    for(auto k:{Gap,Jump,Inv,Tan}) for (int phase=0;phase<160;++phase) {
        s.clear(k);s.origin=(phase-80)*.0097182;
        Plot<Source> m{s,{-6.4,6.4},{}};
        assert(m.scan(v));s.compare();
        unsigned drawn=0;
        for(int y=0;y<Raster::h;++y) for(int x=0;x<Raster::w;++x) if(s.raw.bits[Raster::w*y+x]) {
            ++drawn;
            const Point p=v.at(x,y);const double d=p.x-s.origin;
            if (k==Gap) assert(fabs(d)>.3);
            if (k==Jump) assert(fabs(p.y)>1.0);
            if (k==Inv) assert(fabs(d)>.35);
            if (k==Tan) assert(fabs(cos(d))>.3);
        }
        assert(drawn>40);
        ++n;omitted+=m.report.omitted;missing+=m.report.bad;
    }
    printf("Discontinuities: %u ranges, %u local unjoined leaves, %u unavailable samples\n",n,omitted,missing);
    s.clear(Invalid);const auto old=v;Plot<Source> m{s,{0,1},{}};
    assert(!m.fit(v) && v.x==old.x && v.y==old.y && v.unit==old.unit);
    assert(m.scan(v) && !m.report.segments && m.report.bad==m.report.calls);
    m.t={1,1};s.clear(Circle);assert(!m.fit(v) && !m.scan(v) && !s.calls);
    m.t={0,2*pi};s.clear(Depth);assert(m.scan(v) && (s.tape.full || m.report.omitted));
    s.compare();
}
static void cancellations() {
    Source s{};View v=frame();
    Plot<Source> p{s,{0,2*pi},{}};
    s.clear(Rose);assert(p.scan(v));const auto stops=s.stops;
    for(unsigned i=1;i<=stops;++i) {
        s.clear(Rose,i);assert(!p.scan(v) && p.report.cancelled);
        assert(s.stops==i && s.calls==p.report.calls && s.calls<=(i-1)*8);s.compare(false);
    }
    for(unsigned i=1;i<=18;++i) {
        const auto old=v;s.clear(Rose,i);
        assert(!p.fit(v) && p.report.cancelled && s.calls<=(i-1)*8);
        assert(v.x==old.x && v.y==old.y && v.unit==old.unit);
    }
    printf("Cancellation: %u exact source checkpoints and 18 fitting checkpoints\n",stops);
}
static void navigation() {
    std::mt19937 rng(1188335);
    for (int i=0;i<20000;++i) {
        const int e=int(rng()%51)-25;
        const double step=std::pow(10.,e);
        View v{(int(rng()%2001)-1000)*step,(int(rng()%2001)-1000)*step,step,248,87};
        unsigned x=rng()%248,y=rng()%87;auto p=v.at(x,y);
        assert(v.good() && size(v.project(p),{double(x),double(y)})<1e-10);
        assert(v.zoom(.5,x,y) && size(v.project(p),{double(x),double(y)})<1e-9);
        assert(v.move(3,-5) && size(v.project(p),{double(x)-3,double(y)+5})<1e-9);
        unsigned u=rng()%248,q=rng()%87;
        const auto a=v.at(x,y),b=v.at(u,q);
        View w=v;
        const bool valid=abs(int(x)-int(u))>=4 && abs(int(y)-int(q))>=4;
        assert(v.box(x,y,u,q)==valid && w.box(u,q,x,y)==valid);
        assert(v.x==w.x && v.y==w.y && v.unit==w.unit);
        if (valid) {
            const auto j=v.project(a),k=v.project(b);
            for (Point t:{j,k}) assert(t.x>=-1e-8 && t.y>=-1e-8 && t.x<=247+1e-8 && t.y<=86+1e-8);
            assert(fabs(fabs(j.x-k.x)-247)<1e-8 || fabs(fabs(j.y-k.y)-86)<1e-8);
        }
        for (int d=0;d<=1;++d) {
            const unsigned pixels=d?20:42;
            const auto mark=v.marks(d,pixels);
            assert(mark.step>=pixels*v.unit*.9999999 && mark.step<=pixels*v.unit*2.500001);
            const auto corner=v.at(0,86);
            const auto low=d?corner.y:corner.x;
            assert((mark.next(0)-low)/mark.step>=-1e-8 && (mark.next(0)-low)/mark.step<1+1e-8);
        }
    }
    View v=frame();
    assert(!v.zoom(0,5,6) && !v.zoom(NAN,0,0) && !v.box(256,1,2,3));
    assert(!v.adjust(1e8,0,1e-30) && v.unit==.05);
    printf("Navigation: 20000 random projections, anchored zooms, pans, reverse-corner boxes, 40000 tick sequences\n");
}
int main() {
    curves();discontinuities();cancellations();navigation();
    printf("Size: view %zu model %zu tape %zu\n",sizeof(View),sizeof(Plot<Source>),sizeof(Tape<824>));
}
