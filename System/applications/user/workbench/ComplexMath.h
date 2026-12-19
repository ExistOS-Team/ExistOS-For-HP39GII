#pragma once
#include <stdint.h>
#include <math.h>

// Bounded binary64 worksheet arithmetic. The symbolic engine remains a
// separate option for exact answers. Values stay in a canonical x,y pair
// even while the user is looking at a rounded polar projection.
namespace plane {
constexpr double pi=3.1415926535897932384626433832795029;
struct XY {
    double x,y;
    bool zero() const {return x==0 && y==0;}
    void normalize() {if (x==0)x=0;if (y==0)y=0;}
    double modulus() const {
        const double u=fabs(x),v=fabs(y),h=fmax(u,v);
        if (!h) return 0;
        const double f=fmin(u,v)/h;
        return h*sqrt(1+f*f);
    }
    // Angle of zero is not a valid result. The form needs a seed for
    // future edits of a zero radius, for which we return zero.
    double phase(bool degrees) const {
        if (y==0) return x<0 ? (degrees?180.:pi):0.;
        if (x==0) return copysign(degrees?90.:pi/2,y);
        const double a=atan2(y,x);
        return degrees ? a*(180./pi):a;
    }
};
enum class Action:uint8_t { Convert,Add,Subtract,Product,Divide,Conjugate,Reciprocal,Square,Root };
enum class Why:uint8_t { OK,Number,Scale,Radius,Angle,Zero,NoArg };
inline bool binary(Action a) {return a>=Action::Add && a<=Action::Divide;}
inline bool valid(double x) {
    return x==0 || (fabs(x)>=1e-45 && fabs(x)<=1e45);
}
inline XY polar(double radius,double phi,bool deg) {
    const double quarter=deg?90.:pi/2;
    const double turns=phi/quarter;
    const int q=int(turns+(turns<0 ? -.5:.5));
    // Reduce *degrees* by exact quarter turns. This preserves symmetry
    // and cancellation at diagonals and near a quadrant boundary. For
    // general radians, let libm do its own high-precision reduction.
    const double x=phi-q*quarter;
    if (!deg && (x!=0 || q>4 || q<-4)) return {radius*cos(phi),radius*sin(phi)};
    double c=radius,s=0;
    if (fabs(x)==45.) {
        c=radius*.70710678118654752440;
        // Preserve the radius sign too: paths permit r < 0.
        s=x<0 ? -c : c;
    } else if (x!=0) {
        const double a=x*(pi/180.);
        c=radius*cos(a);s=radius*sin(a);
    }
    switch ((q%4+4)%4) {
    case 1:return {-s,c};
    case 2:return {-c,-s};
    case 3:return {s,-c};
    default:return {c,s};
    }
}
struct Operand {
    XY z;
    double preview[2];
    bool ready,polarInput,exact[2];
    void change(unsigned j) {ready=false;exact[j]=false;}
    // 'v' carries parsed values only for coordinates explicitly entered.
    // Keep the unedited coordinate at the full precision of the projection.
    Why read(const double (&v)[2],bool deg,unsigned &bad) {
        if (ready) return Why::OK;
        double p[2];
        for (unsigned j=0;j<2;++j) {
            bad=j;
            if (exact[j]) p[j]=preview[j];
            else if (!valid(v[j])) return Why::Scale;
            else p[j]=v[j];
        }
        if (polarInput) {
            if (p[0]<0) {bad=0;return Why::Radius;}
            if (fabs(p[1])>(deg?360000.:2000*pi)) return Why::Angle;
            z=polar(p[0],p[1],deg);
        } else z={p[0],p[1]};
        // A projected coordinate can legitimately be smaller than raw
        // input bounds. Prevent alternately flipping and editing one cell
        // from walking the pair outside the arithmetic envelope.
        const double ax=fabs(z.x),ay=fabs(z.y),h=fmax(ax,ay);
        if (!isfinite(h) || h>2e45 || (h && h<1e-46) ||
            (ax && ax<1e-96) || (ay && ay<1e-96)) {
            bad=exact[1]?0:1;
            return Why::Scale;
        }
        z.normalize();
        ready=true;
        return Why::OK;
    }
    // Requires a successful read. Switching coordinate systems twice,
    // with no intervening edits, never re-parses a displayed decimal.
    void flip(bool deg) {
        polarInput=!polarInput;
        exact[0]=exact[1]=true;
        preview[0]=polarInput?z.modulus():z.x;
        preview[1]=polarInput?z.phase(deg):z.y;
    }
};
inline XY principal(XY a) {
    if (a.zero()) return {0,0};
    const double h=sqrt(.5*(a.modulus()+fabs(a.x)));
    // Smaller coordinate from 2uv=y, avoiding cancellation of r-|x|.
    if (a.x>=0) return {h,a.y/(2*h)};
    return {fabs(a.y)/(2*h),a.y<0 ? -h:h};
}
inline Why eval(Action k,XY a,XY b,XY &out) {
    switch(k) {
    case Action::Convert:out=a;break;
    case Action::Add:out={a.x+b.x,a.y+b.y};break;
    case Action::Subtract:out={a.x-b.x,a.y-b.y};break;
    case Action::Conjugate:out={a.x,-a.y};break;
    case Action::Root:out=principal(a);break;
    case Action::Product:case Action::Square:
        if (k==Action::Square) b=a;
        out={a.x*b.x-a.y*b.y,a.x*b.y+a.y*b.x};
        break;
    case Action::Reciprocal:case Action::Divide: {
        if (k==Action::Reciprocal) {b=a;a={1,0};}
        if (b.zero()) return Why::Zero;
        const double m=fmax(fabs(b.x),fabs(b.y));
        const XY u={a.x/m,a.y/m},v={b.x/m,b.y/m};
        const double den=v.x*v.x+v.y*v.y;
        out={(u.x*v.x+u.y*v.y)/den,(u.y*v.x-u.x*v.y)/den};
        break;
    }
    default:return Why::Number;
    }
    if (!isfinite(out.x) || !isfinite(out.y)) return Why::Scale;
    out.normalize();
    return Why::OK;
}
} // namespace plane
