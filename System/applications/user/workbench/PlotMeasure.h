#pragma once
#include "PlotFrame.h"

namespace track {
enum class Status:uint8_t { OK,Domain,Unresolved,Stopped };
inline Point diff(Point a,Point b) {return {a.x-b.x,a.y-b.y};}
inline Point scale(Point a,double v) {return {a.x*v,a.y*v};}
inline Point mix(Point a,double u,Point b,double v) {return {a.x*u+b.x*v,a.y*u+b.y*v};}
inline double norm(Point a) {
    const double ax=fabs(a.x),ay=fabs(a.y),m=fmax(ax,ay);
    if (!m) return 0;
    const double f=fmin(ax,ay)/m;
    return m*sqrt(1+f*f);
}
inline bool validPosition(Point p) {
    return fabs(p.x)<=1.e32 && fabs(p.y)<=1.e32;
}
struct Tangent {
    Point location,rate;
    double error;
    bool vertical() const {
        return fabs(rate.x)<=fmax(error*2,1.e-10*norm(rate));
    }
    bool line(const View &v,Segment &s) const {
        if (!v.good()) return false;
        const Point z=v.project(location);
        if (!finite(z) || v.side(z)) return false;
        const double m=fmax(fabs(rate.x),fabs(rate.y));
        if (!(m>0 && isfinite(m))) return false;
        const double k=(v.width+v.height)/m;
        return clip(v,{z.x-rate.x*k,z.y+rate.y*k},{z.x+rate.x*k,z.y-rate.y*k},s);
    }
};
template<class Source> inline Status slope(Source &src,Span span,double t,Tangent &out) {
    if (!span.good() || !(span.lo<=t && t<=span.hi)) return Status::Domain;
    if (src.stop()) return Status::Stopped;
    Point z;
    if (!src.eval(t,z) || !validPosition(z)) return Status::Domain;
    const double h=(span.hi-span.lo)/2048;
    const int side=t-span.lo<h?1:span.hi-t<h?-1:0;
    Point rate[2];
    const unsigned n=side?3:4;
    Point base[4];
    for(unsigned i=0;i<n;++i) {
        if (src.stop()) return Status::Stopped;
        const double d=side?side*(h*.5*(1u<<i)):h*(i<2?1:.5)*(i&1?1:-1);
        const double tt=t+d;
        if (tt==t || tt<span.lo || tt>span.hi) return Status::Unresolved;
        Point p;
        if (!src.eval(tt,p) || !validPosition(p)) return Status::Domain;
        base[i]=scale(diff(p,z),1/(tt-t));
    }
    if (side) {
        rate[0]=mix(base[1],2,base[2],-1);
        rate[1]=mix(base[0],2,base[1],-1);
    } else {
        rate[0]=mix(base[0],.5,base[1],.5);
        rate[1]=mix(base[2],.5,base[3],.5);
    }
    const double speed=norm(rate[1]),err=norm(diff(rate[0],rate[1]));
    if (!(speed>0) || err>.001*speed) return Status::Unresolved;
    for(unsigned i=0;i<n;++i)
        if (norm(diff(base[i],rate[1]))>.12*speed) return Status::Unresolved;
    const Point d=mix(rate[1],4./3.,rate[0],-1./3.);
    if (!finite(d) || src.stop()) return !finite(d)?Status::Unresolved:Status::Stopped;
    out={z,d,err};return Status::OK;
}
struct Sum {
    double value,carry;
    void add(double inc) {
        const double y=inc-carry,t=value+y;
        carry=(t-value)-y;value=t;
    }
};
struct Totals {
    Point last;
    Sum length,sector;
    double largest;
    void take(Point p) {
        const double chord=norm(diff(p,last));
        length.add(chord);largest=fmax(largest,chord);
        sector.add(.5*(last.x*p.y-last.y*p.x));
        last=p;
    }
};
struct Measure {
    double length,area;
    bool closed;
};
inline double corrected(double fine,double coarse) {return fine+(fine-coarse)/3;}
template<class Source> Status grid(Source &src,Span span,unsigned n,Measure &out) {
    Point start{};
    Totals all[3]{};
    for(unsigned i=0;i<=n;++i) {
        if (!(i&7) && src.stop()) return Status::Stopped;
        Point p;
        if (!src.eval(span.at(i,n),p) || !validPosition(p)) return Status::Domain;
        if (!i) {start=p;continue;}
        const Point z=diff(p,start);
        // Work relative to the initial point to avoid large, nearly
        // cancelling cross products for a translated closed loop.
        all[0].take(z);
        if (!(i&1)) all[1].take(z);
        if (!(i&3)) all[2].take(z);
    }
    const auto &a=all[0],&b=all[1],&c=all[2];
    const double length=corrected(a.length.value,b.length.value);
    const double earlier=corrected(b.length.value,c.length.value);
    const double area=corrected(a.sector.value,b.sector.value);
    const double coarse=corrected(b.sector.value,c.sector.value);
    const bool closed=norm(a.last)<=length*1.e-9;
    if (!(length>0 && isfinite(length)) || a.largest*n>length*12 ||
        fabs(length-earlier)>length*2.e-4 ||
        (closed && fabs(area-coarse)>length*length*2.e-5))
        return Status::Unresolved;
    out={length,area,closed};return Status::OK;
}
// Two grids with different base panel counts. The local convergence check
// and the second grid reject many under-resolved paths, but are not a proof.
// Signed swept area is reported ONLY for a closed path. A double traversal
// counts twice and oppositely oriented loops cancel.
template<class Source> Status compare(Source &src,Span span,Measure &out,unsigned lo,unsigned hi) {
    if (!span.good()) return Status::Domain;
    Measure left,right;
    Status w=grid(src,span,lo,left);
    if (w!=Status::OK) return w;
    w=grid(src,span,hi,right);
    if (w!=Status::OK) return w;
    if (src.stop()) return Status::Stopped;
    if (left.closed!=right.closed ||
        fabs(left.length-right.length)>right.length*2.e-5 ||
        (left.closed && fabs(left.area-right.area)>right.length*right.length*1.e-6))
        return Status::Unresolved;
    if (!right.closed) right.area=0;
    out=right;return Status::OK;
}
// Cusp-rich curves can alias a coarse sub-grid even when both fine
// estimates are stable. Try a single second pair, with different counts
// and all coarse/fine thresholds unchanged. Domain and ON are terminal.
template<class Source> Status measure(Source &src,Span span,Measure &out) {
    const Status first=compare(src,span,out,252,260);
    if (first!=Status::Unresolved) return first;
    return compare(src,span,out,544,592);
}
} // namespace track

