#include "PlotSession.h"
#include "ComplexMath.h"
#include <cassert>
#include <cstdio>
#include <vector>
#include <cstring>
using namespace track;
using plane::pi;
struct Driver {
    unsigned calls,polls,stopAt,rate;
    bool gaps;
    std::vector<Segment> lines;
    void reset(unsigned n=0) {calls=polls=0;stopAt=n;lines.clear();}
    bool eval(double t,Point &p) {
        ++calls;if(gaps && t==pi) return false;
        p={cos(t),sin(t*rate)};return true;
    }
    bool stop() {return ++polls==stopAt;}
    void line(Segment s) {lines.push_back(s);}
};
static void compare(const std::vector<Segment>&a,const std::vector<Segment>&b) {
    assert(a.size()==b.size() && !a.empty());
    for(unsigned i=0;i<a.size();++i)
        assert(!std::memcmp(&a[i],&b[i],sizeof(Segment)));
}
int main() {
    Driver d{};d.rate=1;
    Session w{};w.init(248,87,{0,2*pi});
    assert(!w.ready && !w.live() && w.paint(d)==Status::Domain);
    assert(w.fit(d)==Status::OK && w.ready && !w.live());
    const auto count=w.stats.calls;
    assert(d.calls==131u+count && !d.lines.size());
    d.reset();assert(w.paint(d)==Status::OK && !d.calls);const auto ref=d.lines;
    d.reset();Report r{};
    assert(w.run(d,nullptr,w.view,w.quality,r)==Status::OK);
    compare(ref,d.lines);assert(d.calls==count);
    d.reset();assert(w.step(d,-256)==Status::OK && w.index==0);
    for(unsigned j=0;j<=256;++j) {
        if(j) assert(w.step(d,1)==Status::OK);
        d.lines.clear();assert(w.paint(d)==Status::OK && d.calls==j+1);
        compare(ref,d.lines);
        assert(w.index==j && w.hasPoint && w.page==Page::Trace);
        assert(fabs(w.point.x-cos(2*pi*j/256))<1.e-13);
    }
    printf("Trace: %u initial calls, %u trace samples vs %u extra model calls without tape for chart repaints\n",
           count,d.calls,count*257u);
    assert(w.direction(d)==Status::OK && w.drawTangent && w.tangent.vertical());
    assert(w.direction(d)==Status::OK && !w.drawTangent);
    const Point anchor=w.view.project(w.point);
    assert(w.zoom(d,.5)==Status::OK && w.page==Page::Chart);
    assert(w.step(d,0)==Status::OK && size(anchor,w.view.project(w.point))<1.e-9);
    assert(w.fit(d)==Status::OK);
    d.reset();assert(w.box(d)==Status::OK && w.page==Page::First);
    assert(w.move(d,-300,300)==Status::OK && w.cx==0 && w.cy==86);
    assert(w.box(d)==Status::OK && w.page==Page::Last);
    assert(w.move(d,-300,300)==Status::OK);
    assert(w.box(d)==Status::Unresolved && w.page==Page::Last && w.ready && !d.calls);
    w.back();assert(w.page==Page::First && !w.cx && w.cy==86);
    w.back();assert(w.page==Page::Chart && !d.calls);
    assert(w.box(d)==Status::OK && w.box(d)==Status::OK && !d.calls);
    const auto unit=w.view.unit;
    assert(w.box(d)==Status::OK && w.view.unit<unit && w.page==Page::Chart);
    assert(w.move(d,-18,10)==Status::OK && w.fit(d)==Status::OK);
    assert(w.summary(d)==Status::OK && w.page==Page::Info && w.totals.closed);
    w.back();assert(w.page==Page::Chart);
    d.gaps=true;assert(w.step(d,-128)==Status::Domain && !w.hasPoint);
    assert(w.direction(d)==Status::Domain && !w.drawTangent);
    d.gaps=false;
    d.reset(1);assert(w.fit(d)==Status::Stopped && w.ready); // old camera retained
    d.reset(6);assert(w.zoom(d,.5)==Status::Stopped && !w.ready && !w.path.complete);
    assert(w.paint(d)==Status::Domain && !d.lines.size());
    d.rate=128;d.reset();assert(w.fit(d)==Status::OK && w.ready && w.live());
    d.reset();assert(w.paint(d)==Status::OK && d.calls==w.stats.calls);
    const auto full=d.lines;
    d.reset();assert(w.run(d,nullptr,w.view,w.quality,r)==Status::OK);
    compare(full,d.lines);
    d.reset(2);assert(w.paint(d)==Status::Stopped && w.live());
    d.reset();assert(w.paint(d)==Status::OK);compare(full,d.lines);
    assert(w.build(d,w.view,Detail::Fast)==Status::OK && w.path.complete);
    printf("Session: %zu bytes; complete live replay %zu segments, fast %u bytes; cancellation and overflow pass\n",
          sizeof(w),full.size(),w.path.used);
}
