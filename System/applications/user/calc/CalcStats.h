#pragma once

#include <cmath>
#include <cfloat>
#include <stdint.h>

// Numeric, read-only summaries of the calculator's existing L1..L9 slots.
// No heap, compatibility shims for the CAS, or mutable objects in the reply.
struct CalcStatsColumn {
    double mean, population, sample, low, high;
};

struct CalcStats {
    CalcStatsColumn x, y;
    double slope, intercept, r;
    uint8_t n, ySlot;                 // ySlot: 0=one list, 1..9=paired
    uint8_t point[24][2], line[4];   // scatter coordinates 0..255, y points up
    double pair[24][2];              // original order; trace never calls the CAS
};

namespace calc_stats {

struct Sum {
    double value = 0.0, extra = 0.0;
    void add(double a) {
        const double next = value + a;
        extra += std::fabs(value) >= std::fabs(a) ?
            (value-next)+a : (a-next)+value;
        value = next;
    }
    bool addChecked(double a) {
        const double next = value + a;
        if (!std::isfinite(next)) return false;
        extra += std::fabs(value) >= std::fabs(a) ?
            (value-next)+a : (a-next)+value;
        value = next;
        return true;
    }
    double get() const { return value + extra; }
};

inline double midpoint(double a, double b) {
    // Preserve subnormals and equal, large observations without overflow.
    if (a<=0 && b>=0) return (a+b)*0.5;
    if (std::fabs(a)<=DBL_MAX*0.5 && std::fabs(b)<=DBL_MAX*0.5) return (a+b)*0.5;
    return a+(b-a)*0.5;
}

struct Center {
    int power;
    double mean, residual, sum2, low, high;
};

inline int exponent(const CalcStatsColumn &out) {
    int power=0;
    std::frexp(-out.low>out.high ? -out.low : out.high,&power);
    return power;
}

// Shared by summary and on-demand residuals. Original pair data is read-only.
inline void coordinates(double *a,int n,const CalcStatsColumn &out,Center &z) {
    // Only finite inputs and bounded shifts reach this path. The linked
    // newlib ldexp delegates the arithmetic to scalbn, but also checks
    // endpoints and sets errno when a tiny term disappears. Stats neither
    // reads errno nor treats numeric underflow here as a job error.
    const auto normalized = [&z](double v) { return std::scalbn(v, -z.power); };
    z.mean = normalized(out.mean);
    Sum offset;
    for (int i=0; i<n; ++i) {
        a[i] = normalized(a[i]) - z.mean;
        offset.add(a[i]);
    }
    z.residual = offset.get()/n;
    Sum squares;
    for (int i=0; i<n; ++i) {
        a[i] -= z.residual;
        squares.add(a[i]*a[i]);
    }
    z.low = (normalized(out.low) - z.mean) - z.residual;
    z.high = (normalized(out.high) - z.mean) - z.residual;
    z.sum2 = squares.get();
}

// Scale by a power of two so neither opposing large numbers nor tiny
// deviations overflow/underflow on squaring. Subtract the rounded mean,
// then remove its remaining error: the true center may lie between adjacent
// doubles even when the original values are exactly representable.
inline Center center(double *a, int n, CalcStatsColumn &out) {
    out.low = out.high = a[0];
    for (int i=1; i<n; ++i) {
        if (a[i] < out.low) out.low = a[i];
        if (a[i] > out.high) out.high = a[i];
    }
    Center z = {};
    if (out.high == out.low) {
        out.mean = out.low;
        out.population = 0;
        out.sample = n == 1 ? NAN : 0.0;
        for (int i=0; i<n; ++i) a[i] = 0;
        return z;
    }
    z.power=exponent(out);
    // Preserve small contributions after large opposite terms cancel.
    // Leave enough headroom for a sum of at most 24 binary64 numbers.
    const int down = z.power > 1019 ? 5 : 0;
    Sum total;
    for (int i=0; i<n; ++i) total.add(down ? a[i]/32.0 : a[i]);
    out.mean = std::ldexp(total.get()/n, down);
    if (out.mean > out.high) out.mean = out.high;
    if (out.mean < out.low) out.mean = out.low;
    coordinates(a,n,out,z);
    out.population = std::ldexp(std::sqrt(z.sum2/n), z.power);
    out.sample = std::ldexp(std::sqrt(z.sum2/(n-1)), z.power);
    if (z.sum2 && !out.population) out.population = HUGE_VAL; // below binary64
    if (z.sum2 && !out.sample) out.sample = HUGE_VAL;
    return z;
}

inline uint8_t unit(double t) {
    return t <= 0 ? 0 : t >= 1 ? 255 : uint8_t(t*255.0 + 0.5);
}

// Integer samples with a small spread: never multiply a rounded slope by
// a large absolute x. This is a translated least-squares fit, not a test
// for a perfect line. Keep graph coordinates on the existing centered path.
struct SmallFit {
    int d,p,e;
    int64_t offset;
};

template<bool scaled>
inline bool integerMomentsCore(const CalcStats &s,SmallFit &out,double sx2,double sy2) {
    const int n=s.n;
    const double x0=scaled ? s.x.low*sx2 : s.x.low, y0=scaled ? s.y.low*sy2 : s.y.low;
    const double x1=scaled ? s.x.high*sx2 : s.x.high, y1=scaled ? s.y.high*sy2 : s.y.high;
    const double exact=9007199254740992.0;
    if (n<2 || n>24 || x0 < -exact || y0 < -exact ||
        x1>exact || y1>exact) return false;
    const int span=16384/n;
    if (x1-x0>span || y1-y0>span) return false;
    const int64_t ix=int64_t(x0), iy=int64_t(y0);
    if (double(ix)!=x0 || double(iy)!=y0) return false;
    int sx=0,sy=0,xx=0,xy=0,yy=0;
    for (int i=0; i<n; ++i) {
        const double *v=s.pair[i];
        const double a=scaled ? v[0]*sx2 : v[0], b=scaled ? v[1]*sy2 : v[1];
        if (scaled && ((!a && v[0]) || (!b && v[1]))) return false;
        const int x=int(a-x0), y=int(b-y0);
        // Check the original values, not just the rounded differences.
        if (x0+x!=a || y0+y!=b) return false;
        sx+=x; sy+=y; xx+=x*x; xy+=x*y; yy+=y*y;
    }
    // n*span <= 2^14; uncentered products <= 2^28. The centered
    // determinants are bounded by 2^26 (variance <= span^2/4).
    const int d=n*xx-sx*sx, p=n*xy-sx*sy, e=n*yy-sy*sy;
    if (!d || !e) return false;
    out={d,p,e,int64_t(sy)*xx-int64_t(sx)*xy};
    return true;
}
#ifdef HP39_SHARED_NUMERIC_KERNELS
// Firmware uses one out-of-line, unscaled small-list fit. Keeping the
// arithmetic body visible through extern-template alone allowed GCC to
// clone it into each caller via constant propagation.
bool integerSheetMoments(const CalcStats &,SmallFit &);
#endif
template<bool scaled=false>
inline bool integerMoments(const CalcStats &s,SmallFit &out,double sx2=1,double sy2=1) {
#ifdef HP39_SHARED_NUMERIC_KERNELS
    if (!scaled) return integerSheetMoments(s,out);
#endif
    return integerMomentsCore<scaled>(s,out,sx2,sy2);
}


template<bool scaled=false>
inline bool integerFit(CalcStats &s,int kx=0,int ky=0) {
    const double sx2=scaled ? std::scalbn(1.0,kx) : 1.0;
    const double sy2=scaled ? std::scalbn(1.0,ky) : 1.0;
    SmallFit fit;
    if (!integerMoments<scaled>(s,fit,sx2,sy2)) return false;
    const int d=fit.d,p=fit.p,e=fit.e;
    const int64_t ix=int64_t(scaled ? s.x.low*sx2 : s.x.low);
    const int64_t iy=int64_t(scaled ? s.y.low*sy2 : s.y.low);
    const double exact=9007199254740992.0;
    s.slope=double(p)/d;
    s.r=double(p)/std::sqrt(double(d)*e);

    // b*d = iy*d - ix*p + sy*xx - sx*xy. Split each origin so the
    // large products can cancel exactly in signed 64-bit arithmetic.
    const int base=1<<27;
    int64_t hi=(iy/base)*d-(ix/base)*p;
    int64_t lo=(iy%base)*d-(ix%base)*p+fit.offset;
    hi+=lo/base;
    lo%=base;
    if (hi > -base/2 && hi < base/2) {
        s.intercept=double(hi*base+lo)/d;
    } else {
        const int64_t tail=(hi%d)*base+lo;
        const double upper=double(hi/d)*base, lower=double(int(tail/d));
        const double fraction=double(int(tail%d))/d;
        // Below 2^53 the integer sum is exact. Above it, retain the
        // residue on the low word before rounding the final addition.
        const double whole=upper+lower;
        s.intercept=std::fabs(whole)<exact ? whole+fraction : upper+(lower+fraction);
    }
    if (scaled) {
        s.slope=std::scalbn(s.slope,kx-ky);
        s.intercept=std::scalbn(s.intercept,-ky);
    }
    return true;
}

// Each centered, normalized column has an endpoint magnitude at least 1/2
// before shifting by its mean. Restrict its span so all original samples
// are near that endpoint, hence normal and exactly scaled by this bounded
// power of two. Use the existing guarded product/determinant budget.
inline bool dyadicFit(CalcStats &out,const Center &a,const Center &b) {
    const double dx=a.high-a.low, dy=b.high-b.low;
    if (!(dx<(1.0/65536.0) && dy<(1.0/65536.0))) return false;
    int px,py,ps;
    std::frexp(dx,&px); std::frexp(dy,&py);
    std::frexp(double(16384/out.n),&ps);
    const int bitsx=ps-1-px, bitsy=ps-1-py;
    const int kx=(bitsx<53 ? bitsx : 53)-a.power;
    const int ky=(bitsy<53 ? bitsy : 53)-b.power;
    return kx>=-64 && kx<=64 && ky>=-64 && ky<=64 && integerFit<true>(out,kx,ky);
}

// Error-free product splitting for bounded normal operands, in binary64
// round-to-nearest. The normalized means have magnitude <= 1 and a
// scaled regression slope is bounded by the spread of binary64 inputs.
// The caller keeps far from underflow and restricts this to cancellation.
inline double productRoundoff(double a, double b, double p) {
    const double split = 134217729.0; // 2^27 + 1
    const double ap = split*a, bp = split*b;
    const double ah = ap-(ap-a), bh = bp-(bp-b);
    const double al = a-ah, bl = b-bh;
    return al*bl - (((p-ah*bh)-al*bh)-ah*bl);
}

// x and y are private worker scratch and are consumed in place.
inline bool summarize(double *x, double *y, unsigned count, unsigned ySlot, CalcStats &out) {
    if (!x || count < 1 || count > 24 || ySlot > 9 || (ySlot && (!y || x == y))) return false;
    const int n = int(count);
    for (int i=0; i<n; ++i)
        if (!std::isfinite(x[i]) || (ySlot && !std::isfinite(y[i]))) return false;
    out = CalcStats{};
    out.n = n;
    out.ySlot = ySlot;
    // Keep one-variable values too. An on-demand box plot must not
    // re-read the CAS, change the order or use a rounded display string.
    for (int i=0; i<n; ++i) {
        out.pair[i][0] = x[i];
        if (ySlot) out.pair[i][1] = y[i];
    }
    out.slope = out.intercept = out.r = NAN;
    const Center a = center(x, n, out.x);
    if (!ySlot) return true;
    const Center b = center(y, n, out.y);
    const double dx = a.high-a.low, dy = b.high-b.low;
    const double unitX = dx ? 1.0/dx : 0.0, unitY = dy ? 1.0/dy : 0.0;
    Sum cross;
    for (int i=0; i<n; ++i) {
        cross.add(x[i]*y[i]);
        out.point[i][0] = dx ? unit((x[i]-a.low)*unitX) : 128;
        out.point[i][1] = dy ? unit((y[i]-b.low)*unitY) : 128;
    }
    if (!a.sum2) return true; // Constant X: no identifiable slope or intercept.
    double y0 = 0.5, y1 = 0.5;
    if (!b.sum2) {
        out.slope = 0.0;
        out.intercept = out.y.mean;
    } else {
        double m = cross.get()/a.sum2;
        if (!integerFit(out)) {
            out.r = cross.get()/std::sqrt(a.sum2*b.sum2);
            if (out.r < -1) out.r = -1;
            if (out.r > 1) out.r = 1;
            out.slope = std::ldexp(m, b.power-a.power);
            if (!out.slope && m) out.slope = std::copysign(HUGE_VAL, m);
            const double product = m*a.mean;
            double center = b.mean-product;
            // The library's ARM fma is an unfused multiply followed by an
            // add. Recover the rounded product's low word ourselves when
            // cancellation would amplify its error. This does not recover
            // information lost in rounding a genuinely non-binary slope.
            const bool cancel=std::fabs(product)>=1e-200 &&
                              std::fabs(center)<=std::fabs(product)*1e-6;
            if (!(cancel && dyadicFit(out,a,b))) {
                if (cancel) center -= productRoundoff(m,a.mean,product);
                const double c = center + (b.residual - m*a.residual);
                out.intercept = std::ldexp(c, b.power);
                if (!out.intercept && c) out.intercept = std::copysign(HUGE_VAL, c);
            }
        }
        y0 = (m*a.low-b.low)*unitY;
        y1 = (m*a.high-b.low)*unitY;
    }
    // Clip the least-squares line in normalized coordinates before quantizing.
    double x0 = 0, x1 = 1;
    if (y0 != y1) {
        if (y0 < 0 || y0 > 1) x0 = (double(y0 > 1)-y0)/(y1-y0);
        if (y1 < 0 || y1 > 1) x1 = (double(y1 > 1)-y0)/(y1-y0);
    }
    out.line[0] = unit(x0); out.line[1] = unit(y0);
    out.line[2] = unit(x1); out.line[3] = unit(y1);
    return true;
}

// Five-number view, computed only when opened. The two quartiles use
// rank ceil(n*p) as in Giac quartile1/3. For even n the displayed median
// is the midpoint, not the lower order statistic of the default CAS mode.
// Whiskers extend to the true minimum and maximum, including outliers.
struct Box {
    double value[3]; // Q1, median, Q3
    uint8_t mark[3];
    bool belowRange;
};

inline bool box(const CalcStats &s, bool second, Box &out) {
    const int n=s.n;
    if (n<1 || n>24 || (second && !s.ySlot)) return false;
    double a[24];
    for (int i=0; i<n; ++i) {
        const double t=s.pair[i][second ? 1 : 0];
        if (!std::isfinite(t)) return false;
        int j=i;
        for (; j && a[j-1]>t; --j) a[j]=a[j-1];
        a[j]=t;
    }
    out.value[0]=a[(n-1)/4];
    out.value[2]=a[(3*n-1)/4];
    const double u=a[(n-1)/2], v=a[n/2];
    out.value[1]=u==v ? u : midpoint(u,v);
    out.belowRange=!out.value[1] && u!=-v;
    if (a[0]==a[n-1]) {
        for (auto &m : out.mark) m=128;
        return true;
    }
    // Normalize by an exact power of two. max-min may overflow, and
    // 1/(max-min) may overflow for a very narrow subnormal range.
    int power=0;
    std::frexp(-a[0]>a[n-1] ? -a[0] : a[n-1], &power);
    const double low=std::ldexp(a[0],-power);
    const double span=std::ldexp(a[n-1],-power)-low;
    for (int i=0; i<3; ++i) {
        // Subtract the origin before averaging. Adjacent representable
        // values can have no representable midpoint, but the mark is halfway.
        const double delta=i==1 ? ((std::ldexp(u,-power)-low)+(std::ldexp(v,-power)-low))*0.5 :
                                  std::ldexp(out.value[i],-power)-low;
        out.mark[i]=unit(delta/span);
    }
    return true;
}

} // namespace calc_stats
