#pragma once
#include "PlotTrace.h"
#include "PlotMeasure.h"

namespace track {
enum class Page:uint8_t { Chart,Trace,First,Last,Info };
enum class Detail:uint8_t { Fast,Normal,Fine };
struct Session {
    static constexpr unsigned samples=256;
    using Path=Tape<824>;
    Span span;
    View view;
    Tangent tangent;
    Measure totals;
    Point point;
    Path path;
    Report stats;
    Page page;
    Detail quality;
    uint16_t index;
    uint8_t x0,y0,cx,cy;
    bool ready,hasPoint,drawTangent;

    template<class Driver> struct Adapter {
        Driver &source;
        Path *record;
        bool eval(double t,Point &p) {return source.eval(t,p);}
        bool stop(){return source.stop();}
        void line(Segment s) {if (record) record->append(s);else source.line(s);}
    };
    void init(unsigned w,unsigned h,Span t) {
        view={0,0,1,w,h};span=t;path.reset();ready=false;
        page=Page::Chart;index=samples/2;quality=Detail::Normal;
        drawTangent=false;hasPoint=false;
    }
    bool live() const {return ready && !path.complete;}
    bool picking() const {return page==Page::First || page==Page::Last;}
    double parameter() const {return span.at(index,samples);}
    template<class Driver>
    Status run(Driver &source,Path *cache,const View &target,Detail level,Report &report) const {
        Adapter<Driver> link{source,cache};
        Plot<Adapter<Driver>> model{link,span,{}};
        const unsigned count=level==Detail::Fast?29:level==Detail::Fine?127:53;
        const bool ok=model.scan(target,count,level==Detail::Fast?1:3);
        report=model.report;
        return ok?Status::OK:report.cancelled?Status::Stopped:Status::Domain;
    }
    template<class Driver> Status build(Driver &source,const View &target,Detail level) {
        if (!span.good() || !target.good()) return Status::Domain;
        path.reset();ready=false;page=Page::Chart;
        hasPoint=drawTangent=false;
        const Status result=run(source,&path,target,level,stats);
        path.finish(result==Status::OK);
        // An interrupted scan never makes a partial cache visible.
        if (result!=Status::OK) return result;
        ready=true;view=target;quality=level;
        return Status::OK;
    }
    template<class Driver> Status fit(Driver &source) {
        View target=view;
        Adapter<Driver> link{source,nullptr};
        Plot<Adapter<Driver>> model{link,span,{}};
        if (!model.fit(target)) return model.report.cancelled?Status::Stopped:Status::Domain;
        return build(source,target,quality);
    }
    // On cache overflow redraw the WHOLE deterministic curve, not just the
    // recorded prefix. The caller discards the frame on a stopped live draw.
    template<class Driver> Status paint(Driver &source) const {
        if (!ready) return Status::Domain;
        if (path.replay(source)) return Status::OK;
        Report captured{};
        return run(source,nullptr,view,quality,captured);
    }
    template<class Driver> Status step(Driver &source,int delta) {
        if (!ready || source.stop()) return ready?Status::Stopped:Status::Domain;
        const int j=int(index)+delta;
        index=uint16_t(j<0?0:j>int(samples)?samples:j);
        page=Page::Trace;drawTangent=false;
        hasPoint=source.eval(parameter(),point) && validPosition(point);
        return hasPoint?Status::OK:Status::Domain;
    }
    template<class Driver> Status direction(Driver &source) {
        if (!ready || page!=Page::Trace || !hasPoint) return Status::Domain;
        if (drawTangent) {drawTangent=false;return Status::OK;}
        const Status result=slope(source,span,parameter(),tangent);
        drawTangent=result==Status::OK;
        return result;
    }
    template<class Driver> Status summary(Driver &source) {
        if (!ready) return Status::Domain;
        const Status result=measure(source,span,totals);
        if (result==Status::OK) {page=Page::Info;drawTangent=false;}
        return result;
    }
    template<class Driver> Status move(Driver &source,int dx,int dy) {
        if (!ready) return Status::Domain;
        if (picking()) {
            const int x=int(cx)+dx,y=int(cy)+dy;
            cx=uint8_t(x<0?0:x>=int(view.width)?view.width-1:x);
            cy=uint8_t(y<0?0:y>=int(view.height)?view.height-1:y);
            return Status::OK;
        }
        View target=view;
        if (!target.move(dx,dy)) return Status::Unresolved;
        return build(source,target,quality);
    }
    template<class Driver> Status zoom(Driver &source,double factor) {
        if (!ready) return Status::Domain;
        View target=view;
        Point anchor={(view.width-1)*.5,(view.height-1)*.5};
        if (page==Page::Trace && hasPoint) {
            const auto p=view.project(point);
            if (!view.side(p)) anchor=p;
        }
        if (!target.zoom(factor,anchor.x,anchor.y)) return Status::Unresolved;
        return build(source,target,quality);
    }
    template<class Driver> Status box(Driver &source) {
        if (!ready) return Status::Domain;
        if (page==Page::Last) {
            View target=view;
            if (!target.box(x0,y0,cx,cy)) return Status::Unresolved;
            return build(source,target,quality);
        }
        if (page==Page::First) {
            x0=cx;y0=cy;
            cx=uint8_t(3*view.width/4);cy=uint8_t(3*view.height/4);page=Page::Last;
        } else {
            cx=uint8_t(view.width/4);cy=uint8_t(view.height/4);page=Page::First;
        }
        return Status::OK;
    }
    void back() {
        if (page==Page::Last) {page=Page::First;cx=x0;cy=y0;}
        else {page=Page::Chart;drawTangent=false;}
    }
};
static_assert(sizeof(Session)<=1008,"Reserve headroom for expressions and controls");
} // namespace track
