#pragma once
#include "PlotFrame.h"

namespace track {
// Small deltas fit in one byte. Offscreen gaps always start a new stroke.
// The complete bit is mandatory: no prefix is displayed as a whole path.
template<unsigned Capacity> struct Tape {
    static_assert(Capacity>=6 && Capacity<65536,"path cache size");
    uint16_t used;
    uint8_t lastX,lastY;
    bool full,complete;
    uint8_t codes[Capacity];
    void reset() {used=0;full=complete=false;}
    void append(Segment s) {
        if (full || complete) return;
        const bool start=!used || lastX!=s.x || lastY!=s.y;
        const int dx=int(s.u)-s.x,dy=int(s.v)-s.y;
        if (!start && !dx && !dy) return; // duplicate pixel
        const bool shortCode=dx>=-7 && dx<=7 && dy>=-7 && dy<=7;
        const bool medium=dx>=-31 && dx<=31 && dy>=-31 && dy<=31;
        const unsigned n=(start?3:0)+(shortCode?1:medium?2:3);
        if (used+n>Capacity) {full=true;return;}
        auto *p=codes+used;
        if (start) {*p++=254;*p++=s.x;*p++=s.y;}
        if (shortCode) *p=uint8_t((dy+7)*15+dx+7);
        else if (medium) {
            const unsigned code=unsigned((dy+31)*64+dx+31);
            *p++=uint8_t(225+(code>>8));*p=uint8_t(code);
        } else {*p++=255;*p++=s.u;*p=s.v;}
        used=uint16_t(used+n);lastX=s.u;lastY=s.v;
    }
    void finish(bool ok) {complete=ok && !full;}
    template<class Draw> bool replay(Draw &out) const {
        if (!complete) return false;
        uint8_t x=0,y=0;
        for (unsigned i=0;i<used;) {
            uint8_t u,v;
            const unsigned code=codes[i++];
            if (code==254) {x=codes[i++];y=codes[i++];continue;}
            if (code==255) {u=codes[i++];v=codes[i++];}
            else if (code>=225) {
                const int d=int((code-225)*256+codes[i++]);
                u=uint8_t(x+(d&63)-31);v=uint8_t(y+(d>>6)-31);
            } else {u=uint8_t(x+int(code%15)-7);v=uint8_t(y+int(code/15)-7);}
            out.line(Segment{x,y,u,v});x=u;y=v;
        }
        return true;
    }
};
struct Report {
    uint16_t calls,segments,omitted,bad;
    bool cancelled;
};
struct Node {
    Point point;
    unsigned i;
    bool ok;
    uint8_t side; // classify an accepted sample once (reused at neighboring chords).
};
// User-provided source has eval(t,point), stop() and line(segment).
// No recursion or sample-array allocation. A chain of right boundaries
// permits explicit left-to-right interval bisection in bounded stack space.
template<class Source> struct Plot {
    Source &src;
    Span t;
    Report report;
    bool next(unsigned i,unsigned n,Point &p) {
        if (!(report.calls&7) && src.stop()) {report.cancelled=true;return false;}
        ++report.calls;
        if (!src.eval(t.at(i,n),p) || !finite(p)) {++report.bad;return false;}
        return true;
    }
    bool fit(View &v) {
        report=Report{};
        if (!t.good()) return false;
        Bounds bounds{};
        // Combining coprime panels reduces coherent undersampling.
        // The 64 panel pass retains exact quarter-turn samples.
        for (unsigned pass=0;pass<2;++pass) {
            const unsigned n=pass?67:64;
            for (unsigned i=pass;i<=n-pass;++i) {
                Point p;
                if (next(i,n,p)) bounds.add(p);
                if (report.cancelled) return false;
            }
        }
        if (src.stop()) {report.cancelled=true;return false;}
        return bounds.apply(v);
    }
    Node sample(const View &v,unsigned i,unsigned n) {
        Node a={{0,0},i,false,0};Point z;
        if (!next(i,n,z)) return a;
        a.point=v.project(z);
        a.ok=fabs(a.point.x)<=1.e9 && fabs(a.point.y)<=1.e9;
        if (!a.ok) ++report.bad;
        else a.side=uint8_t(v.side(a.point));
        return a;
    }
    void emit(const View &v,Point a,Point b) {
        Segment line;
        if (clip(v,a,b,line)) {src.line(line);++report.segments;}
    }
    void emitKnown(const View &v,const Node &a,const Node &b) {
        if (a.side|b.side) {emit(v,a.point,b.point);return;}
        const unsigned xMax=v.width-1,yMax=v.height-1;
        src.line(Segment{pixel(a.point.x,xMax),pixel(a.point.y,yMax),
                         pixel(b.point.x,xMax),pixel(b.point.y,yMax)});
        ++report.segments;
    }
    void uncertain(const View &v,const Node &a) {
        if (a.ok && !a.side) emitKnown(v,a,a);
    }
    bool scan(const View &v,unsigned panels=53,unsigned depth=3) {
        report=Report{};
        if (!v.good() || !t.good() || !panels || panels>128 || depth>3) return false;
        const unsigned stride=2u<<depth,n=panels*32u*stride;
        Node pending[3];
        Node a=sample(v,0,n);
        if (report.cancelled) return false;
        // A small fixed stagger prevents sin(panels*t) from collapsing
        // onto the axis when endpoints and midpoints line up at zero.
        for (unsigned i=1;i<=panels;++i) {
            const unsigned edge=i==panels ? n:(i*32+((i*13)%11)-5)*stride;
            const unsigned leaf=2*((edge-a.i)/stride);
            unsigned count=0;
            Node b=sample(v,edge,n);
            if (report.cancelled) return false;
            for (;;) {
                const Node m=sample(v,(a.i+b.i)/2,n);
                if (report.cancelled) return false;
                bool handled=false;
                double error=1.e30;
                if (a.ok && b.ok && m.ok) {
                    const Point p=a.point,q=b.point,r=m.point;
                    const Point chord={(p.x+q.x)*.5,(p.y+q.y)*.5};
                    error=size(chord,r);
                    if (a.side&b.side&m.side) handled=true;
                    else if (error<=.55 && (size(p,q)<=48 || error<.01)) {
                        emitKnown(v,a,b);handled=true;
                    } else if (b.i-a.i==leaf && error<=1.65 &&
                               size(p,r)<=36 && size(r,q)<=36) {
                        emitKnown(v,a,m);emitKnown(v,m,b);handled=true;
                    }
                } else if (!a.ok && !m.ok && !b.ok) handled=true;
                if (!handled) {
                    if (b.i-a.i>leaf) {
                        pending[count++]=b;b=m;continue;
                    }
                    // No credible chord: show only sampled positions. In
                    // particular, a pole must not draw a spurious tall line.
                    ++report.omitted;
                    uncertain(v,a);uncertain(v,m);uncertain(v,b);
                }
                a=b;
                if (!count) break;
                b=pending[--count];
            }
        }
        if (src.stop()) {report.cancelled=true;return false;}
        return true;
    }
};
} // namespace track
