#pragma once
#include <stdint.h>
#include <math.h>

// Isotropic screen geometry, independent of the equation engine and UI.
// Coordinates are expressed at pixel centres. A circle stays circular.
namespace track {
struct Point { double x,y; };
inline bool finite(Point p) {
    return isfinite(p.x) && isfinite(p.y);
}
inline double size(Point a,Point b) {
    return fmax(fabs(a.x-b.x),fabs(a.y-b.y));
}
struct Span {
    double lo,hi;
    bool good() const {
        return lo<hi && fabs(lo)<=1.e12 && fabs(hi)<=1.e12 &&
               hi-lo>fmax(fabs(lo),fabs(hi))*1.e-11 && hi-lo>=1.e-30;
    }
    double at(unsigned i,unsigned n) const {
        if (!i) return lo;
        if (i==n) return hi;
        const unsigned j=i<n-i?i:n-i;
        const double d=(hi-lo)*(double(j)/n);
        return i<n-i?lo+d:hi-d;
    }
};
struct Ticks {
    double base,step;
    double next(unsigned i) const {return (base+i)*step;}
};
struct GridTicks { Ticks x,y; };
struct View {
    double x,y,unit;
    unsigned width,height;
    bool good() const {
        return width>=2 && height>=2 && width<=256 && height<=127 &&
               unit>=1.e-32 && unit<=1.e32 &&
               fabs(x)<unit*1.e12 && fabs(y)<unit*1.e12;
    }
    Point at(double u,double v) const {
        return {x+(u-(width-1)*.5)*unit,y+((height-1)*.5-v)*unit};
    }
    Point project(Point p) const {
        return {(p.x-x)/unit+(width-1)*.5,(y-p.y)/unit+(height-1)*.5};
    }
    bool adjust(double xx,double yy,double step) {
        const View target={xx,yy,step,width,height};
        if (!target.good()) return false;
        *this=target;return true;
    }
    bool move(int dx,int dy) {
        return adjust(x+dx*unit,y-dy*unit,unit);
    }
    bool zoom(double factor,double u,double v) {
        const auto p=at(u,v);
        return adjust(p.x+(x-p.x)*factor,p.y+(y-p.y)*factor,unit*factor);
    }
    bool box(unsigned x0,unsigned y0,unsigned x1,unsigned y1) {
        if (x0>=width || x1>=width || y0>=height || y1>=height) return false;
        const unsigned w=x0<x1?x1-x0:x0-x1,h=y0<y1?y1-y0:y0-y1;
        if (w<4 || h<4) return false;
        const auto p=at((x0+x1)*.5,(y0+y1)*.5);
        const double ratio=fmax(double(w)/(width-1),double(h)/(height-1));
        return adjust(p.x,p.y,unit*ratio);
    }
    double markStep(unsigned minPixels) const {
        double step=unit*(minPixels?minPixels:1),d=1.;
        while (d<step) d*=10;
        while (d*.1>=step) d*=.1;
        return d*.2>=step?d*.2:d*.5>=step?d*.5:d;
    }
    Ticks marks(bool vertical,unsigned minPixels) const {
        if (!good()) return {0,1};
        const Point corner=at(0,height-1);
        const double step=markStep(minPixels);
        return {ceil((vertical?corner.y:corner.x)/step),step};
    }
    GridTicks gridTicks(unsigned minPixels) const {
        if (!good()) return {{0,1},{0,1}};
        const Point corner=at(0,height-1);
        const double step=markStep(minPixels);
        return {{ceil(corner.x/step),step},{ceil(corner.y/step),step}};
    }
    int side(Point a) const {
        return (a.x<0)|((a.x>width-1)<<1)|((a.y<0)<<2)|((a.y>height-1)<<3);
    }
};
struct Bounds {
    unsigned n;
    Point low,high;
    bool add(Point p) {
        if (!(fabs(p.x)<=1.e32 && fabs(p.y)<=1.e32)) return false;
        if (!n) low=high=p;
        else {
            low.x=fmin(low.x,p.x);low.y=fmin(low.y,p.y);
            high.x=fmax(high.x,p.x);high.y=fmax(high.y,p.y);
        }
        ++n;return true;
    }
    bool apply(View &v) const {
        if (!n || v.width<2 || v.height<2) return false;
        const double cx=.5*(low.x+high.x),cy=.5*(low.y+high.y);
        const double step=fmax((high.x-low.x)/(v.width-1),(high.y-low.y)/(v.height-1));
        const double minUnit=fmax(fabs(cx),fabs(cy))*2.e-12;
        return v.adjust(cx,cy,fmax(step?step*1.12:1.,fmax(minUnit,1.e-32)));
    }
};
struct Segment { uint8_t x,y,u,v; };
inline bool slab(double p,double delta,double hi,double &a,double &b) {
    if (!delta) return p>=0 && p<=hi;
    const double l=-p/delta,r=(hi-p)/delta;
    if (delta<0) {a=fmax(a,r);b=fmin(b,l);}
    else {a=fmax(a,l);b=fmin(b,r);}
    return a<=b;
}
inline uint8_t pixel(double x,unsigned max) {
    return x<=0 ? 0:x>=max ? uint8_t(max):uint8_t(x+.5);
}
inline bool clip(const View &frame,Point p,Point q,Segment &s) {
    if (!finite(p) || !finite(q)) return false;
    if (!(frame.side(p)|frame.side(q))) {
        s={pixel(p.x,frame.width-1),pixel(p.y,frame.height-1),
           pixel(q.x,frame.width-1),pixel(q.y,frame.height-1)};
        return true;
    }
    const double dx=q.x-p.x,dy=q.y-p.y;
    double a=0,b=1;
    if (!slab(p.x,dx,frame.width-1,a,b) || !slab(p.y,dy,frame.height-1,a,b)) return false;
    s={pixel(p.x+a*dx,frame.width-1),pixel(p.y+a*dy,frame.height-1),
       pixel(p.x+b*dx,frame.width-1),pixel(p.y+b*dy,frame.height-1)};
    return true;
}
} // namespace track
