#pragma once
#include "CalcResidual.h"
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <cstring>

// Read-only XY snapshot from the existing validated list-statistics reply.
// The overlay neither owns a CAS value nor reads/replaces a list/function.
// New data is fitted on entry; the user's old viewport is explicitly retained.
namespace calc_data {
struct Bounds {
    double xmin,xmax,ymin,ymax;
    bool good(unsigned w,unsigned h) const {
        const double dx=xmax-xmin,dy=ymax-ymin;
        return w>=2&&w<=256&&h>=2&&h<=127&&dx>0&&dy>0&&
            std::isfinite(dx)&&std::isfinite(dy)&&
            std::isfinite((w-1)/dx)&&std::isfinite((h-1)/dy);
    }
};

inline bool fitAxis(double a,double b,unsigned count,double &lo,double &hi) {
    if (!(a<=b) || !std::isfinite(a)||!std::isfinite(b)||count<2) return false;
    // Avoid overflowing on opposite large endpoints. A singleton/constant
    // axis still has a usable neighbourhood; a very narrow offset axis must
    // have enough inward double ULPs for the original Plot sampler.
    const double middle=a*.5+b*.5;
    double half=b*.5-a*.5;
    if (!half) half=middle?std::fmax(std::fabs(middle)*.1,1.e-12):1.;
    else half*=1.2;
    const double edge=std::fmax(std::fabs(a),std::fabs(b));
    const double gap=edge-std::nextafter(edge,0.);
    half=std::fmax(half,std::fmax(1.e-300,gap*(count-1)*.75));
    const double l=std::fmin(a,middle-half),h=std::fmax(b,middle+half);
    const double span=h-l;
    if (!(span>0) || !std::isfinite(span) || !std::isfinite((count-1)/span)) return false;
    const double outer=std::fmax(std::fabs(l),std::fabs(h));
    if (span<(outer-std::nextafter(outer,0.))*(count-1)) return false;
    lo=l;hi=h;return true;
}

struct Overlay {
    // A live worksheet references its own values and only needs the mapping
    // from displayed finite-pair ordinal to original physical row (0..255).
    // A frozen/legacy snapshot instead holds ≤24 actual pairs. Never both.
    union { double pair[24][2]{}; uint8_t liveRows[256]; };
    Bounds original{},fitted{};
    double fitX0=0,fitX1=0,fitY0=0,fitY1=0,r=0;
    uint8_t xSlot=0,ySlot=0,n=0;
    uint16_t liveN=0, liveRevision=0;
    uint8_t liveX=0,liveY=1,liveModel=0;
    bool enabled=false,fitEnabled=false,hasFit=false,rDefined=false,fromTable=false;
    // Source tag 254 means explicitly linked
    // XY; 255 is the original read-only XY snapshot; 0..8 are list slots.
    bool liveBook()const{return !fromTable&&xSlot==254;}
    bool bookSource()const{return !fromTable&&xSlot>=254;}
    void setLiveBook(bool v){xSlot=v?254:255;}
    bool listSource()const{return !fromTable&&xSlot<9&&ySlot<9;}
    void invalidateBook(){n=0;liveN=0;hasFit=false;rDefined=false;}
    unsigned outside(const Bounds &v)const {
        unsigned k=0;
        for(unsigned i=0;i<n;++i)if(!(pair[i][0]>=v.xmin&&pair[i][0]<=v.xmax&&
                                     pair[i][1]>=v.ymin&&pair[i][1]<=v.ymax))++k;
        return k;
    }
    bool refreshBook(const CalcStats &s,unsigned w,unsigned h) {
        const bool visible=enabled,wanted=fitEnabled;
        const Bounds prior=original;
        if(!load(s,0,prior,w,h)){invalidateBook();return false;}
        setLiveBook(true);enabled=visible;fitEnabled=wanted;
        return true;
    }
    bool toggleFit() {
        if (!hasFit) return false;
        fitEnabled=!fitEnabled;return true;
    }
    // Populate a fresh instance only; the caller publishes it atomically
    // after validating the viewport and obtaining the optional heap lease.
    bool load(const CalcStats &s,unsigned x,const Bounds &prior,unsigned w,unsigned h) {
        if (!s.n||s.n>24||!s.ySlot||s.ySlot>9||x>=9) return false;
        unsigned ix0=0,ix1=0;
        double yl=s.pair[0][1],yh=yl;
        for (unsigned i=0;i<s.n;++i) {
            const double xx=s.pair[i][0],yy=s.pair[i][1];
            if (!std::isfinite(xx)||!std::isfinite(yy)) return false;
            if (xx<s.pair[ix0][0]) ix0=i;
            if (xx>s.pair[ix1][0]) ix1=i;
            yl=std::fmin(yl,yy);yh=std::fmax(yh,yy);
        }
        const double xl=s.pair[ix0][0],xh=s.pair[ix1][0];
        Bounds target{};
        if (!fitAxis(xl,xh,w,target.xmin,target.xmax)||
            !fitAxis(yl,yh,h,target.ymin,target.ymax)||!target.good(w,h)) return false;
        original=prior;fitted=target;
        xSlot=uint8_t(x);ySlot=uint8_t(s.ySlot-1);n=s.n;enabled=true;fromTable=false;
        // Scalar member assignment also reactivates this trivially-copyable
        // union member when a live worksheet becomes a frozen snapshot.
        for(unsigned i=0;i<n;++i){pair[i][0]=s.pair[i][0];pair[i][1]=s.pair[i][1];}
        r=s.r;rDefined=std::isfinite(r)&&std::fabs(r)<=1.;
        // The same compensated regression underlying the residual page.
        // Recover the fitted endpoint values from their observed rows.
        // This avoids an unstable expanded a*x+b at a large X offset.
        hasFit=fitEnabled=false;
        if (n>=2 && xl!=xh) {
            auto *residual=static_cast<calc_stats::Residuals*>(calloc(1,sizeof(calc_stats::Residuals)));
            if (residual && calc_stats::residuals(s,*residual)) {
                const double a=s.pair[ix0][1]-residual->value(ix0);
                const double b=s.pair[ix1][1]-residual->value(ix1);
                if (std::isfinite(a)&&std::isfinite(b)) {
                    fitX0=xl;fitX1=xh;fitY0=a;fitY1=b;
                    hasFit=fitEnabled=true;
                }
            }
            free(residual);
        }
        return true;
    }
    // A NUM caller uses the same paired numerical summary contract but
    // labels its session snapshot by the actual function table source.
    bool loadTable(const CalcStats &s,unsigned functionSlot,const Bounds &prior,unsigned w,unsigned h) {
        if(functionSlot>=4||!load(s,0,prior,w,h))return false;
        fromTable=true;xSlot=uint8_t(functionSlot);ySlot=0;return true;
    }
};
static_assert(sizeof(Overlay)<=512,"one optional data snapshot must remain small");

inline int rounded(double q,unsigned max) {
    return q<=0?0:q>=max?int(max):int(q+.5);
}
inline int pixelX(const Bounds &v,double x,unsigned w) {
    return rounded((x-v.xmin)/(v.xmax-v.xmin)*(w-1),w-1);
}
inline int pixelY(const Bounds &v,double y,unsigned h) {
    return rounded((v.ymax-y)/(v.ymax-v.ymin)*(h-1),h-1);
}
inline double lerp(double a,double b,double t) {
    return (1-t)*a+t*b; // convex: no overflowing b-a
}
inline double ratio(double a,double b,double q) {
    const double span=b-a;
    return std::isfinite(span)?(q-a)/span:(q*.5-a*.5)/(b*.5-a*.5);
}

// Fit only over the observed X interval, then clip in world coordinates
// before any conversion to integer pixels. Do not suggest extrapolation.
inline bool clippedFit(const Overlay &s,const Bounds &v,double &x0,double &y0,double &x1,double &y1) {
    x0=std::fmax(s.fitX0,v.xmin);x1=std::fmin(s.fitX1,v.xmax);
    if (!(x0<=x1)) return false;
    y0=lerp(s.fitY0,s.fitY1,ratio(s.fitX0,s.fitX1,x0));
    y1=lerp(s.fitY0,s.fitY1,ratio(s.fitX0,s.fitX1,x1));
    if (!std::isfinite(y0)||!std::isfinite(y1)||
        (y0<v.ymin&&y1<v.ymin)||(y0>v.ymax&&y1>v.ymax)) return false;
    if (y0<v.ymin||y0>v.ymax) {
        const double b=y0<v.ymin?v.ymin:v.ymax;
        x0=lerp(x0,x1,ratio(y0,y1,b));y0=b;
    }
    if (y1<v.ymin||y1>v.ymax) {
        const double b=y1<v.ymin?v.ymin:v.ymax;
        x1=lerp(x0,x1,ratio(y0,y1,b));y1=b;
    }
    return std::isfinite(x0)&&std::isfinite(x1);
}

inline int bounded(int x,unsigned n) {return x<0?0:x>=int(n)?int(n)-1:x;}
inline int pixelStep(int delta,int i,int n) {
    return delta<0?-((-delta*i+n/2)/n):(delta*i+n/2)/n;
}

// Draw is allocation-free. The caller provides actual line rasterization
// at the chart origin and independent styling for diamonds versus dashed fit.
template<class Draw>
inline void draw(const Overlay &s,const Bounds &v,unsigned w,unsigned h,Draw &out) {
    if (!s.enabled||!s.n||!v.good(w,h)) return;
    if (s.hasFit&&s.fitEnabled) {
        double x0,y0,x1,y1;
        if (clippedFit(s,v,x0,y0,x1,y1)) {
            const int a=pixelX(v,x0,w),b=pixelY(v,y0,h);
            const int dx=pixelX(v,x1,w)-a,dy=pixelY(v,y1,h)-b;
            const int ax=dx<0?-dx:dx,ay=dy<0?-dy:dy;
            const int n=ax>ay?ax:ay;
            if (n) for (int i=0;i<=n;i+=6) {
                const int j=i+3<n?i+3:n;
                out.line(a+pixelStep(dx,i,n),b+pixelStep(dy,i,n),
                         a+pixelStep(dx,j,n),b+pixelStep(dy,j,n),true);
            }
        }
    }
    for (unsigned i=0;i<s.n&&i<24;++i) {
        const double x=s.pair[i][0],y=s.pair[i][1];
        if (!(x>=v.xmin&&x<=v.xmax&&y>=v.ymin&&y<=v.ymax)) continue;
        const int a=pixelX(v,x,w),b=pixelY(v,y,h);
        const int l=bounded(a-2,w),r=bounded(a+2,w);
        const int t=bounded(b-2,h),z=bounded(b+2,h);
        out.line(a,t,r,b,false);out.line(r,b,a,z,false);
        out.line(a,z,l,b,false);out.line(l,b,a,t,false);
    }
}
} // namespace calc_data
