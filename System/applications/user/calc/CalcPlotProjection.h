#pragma once

#include <float.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

// Bounded projection of already sampled float ordinates. This never
// changes a sample, an axis, a Trace/NUM value or a solver input.
namespace calc_projection {
static_assert(sizeof(float)==4 && FLT_MANT_DIG==24 && sizeof(double)==8 &&
              DBL_MANT_DIG==53, "binary32 and binary64 required");

inline uint32_t bits(float f) {
    uint32_t b;
    memcpy(&b, &f, sizeof(b));
    return b;
}

// For normal binary32 values aligned within 28 exponents, the exact
// difference including an extra carry fits in 24+28+1 = 53 bits.
// Subnormals have no hidden bit. Zeros work at any separation.
inline bool reversible(uint32_t a, uint32_t b) {
    const int delta = int(a>>23 & 255) - int(b>>23 & 255);
    return (delta>=-28 && delta<=28) || !(a<<1) || !(b<<1);
}

template<int Height> struct Projector {
    static constexpr int above = -1, below = Height, uncertain = -2;
    static constexpr int unit = 1<<20, guard = 4;
    static_assert(Height>=2 && Height<=256,"bounded LCD height");
    uint32_t factor = 0;
    int bias = 0, top = 0;

    Projector(double ymax, double scale) {
        if (!(scale>0.) || !isfinite(scale)) return;
        uint64_t word;
        memcpy(&word,&scale,sizeof(word));
        const int k = int(word>>52)-1023;
        if (k < -126 || k > 100) return;
        const double intercept = ymax*scale;
        if (!(fabs(intercept)<=512.)) return;

        // factor = floor(scale * 2^(31-k)), in [2^31, 2^32).
        // A normal float is m * 2^(e-150), hence the Q20 product
        // is (m * factor) >> (161-k-e). No shift may wrap.
        factor = uint32_t(word>>21) | (1u<<31);
        bias = 161-k;
        top = int(intercept*unit);
    }

    // Local samples are rounded differences from a binary64 origin. If
    // the +/-127 possible float bins all stay within one binade, all input
    // doubles and their rounded differences are multiples of that binade's
    // double ULP. Origin + difference is then exact, as is ymax - origin
    // below (Sterbenz). The same row safety proof applies without a new
    // tolerance. Otherwise leave the caller on absolute double projection.
    void localize(double origin, double ymax, double scale) {
        factor = 0;
        const uint32_t fraction = bits(float(origin)) & 0x7fffffu;
        if (fraction <= 128 || fraction >= 0x7fffffu - 128) return;
        const double top_offset = ymax - origin;
        if (fabs(top_offset) > 0.25 * fabs(origin)) return;
        *this = Projector(top_offset, scale);
    }

    // Caller checks factor!=0. Only accept unambiguous classifications.
    // If the ordinate would be near clipping or rounding boundaries,
    // preserve the original double expression in the caller.
    int row(uint32_t sample) const {
        const int e = int(sample>>23 & 255);
        if (e==255) return uncertain; // NaN / infinity: break the polyline
        const bool negative = sample>>31;
        const int shift = bias-e;
        if (shift<=24) return negative ? below : above; // >=1024 px from zero
        uint32_t mag = 0;
        if (shift<56) {
            const uint32_t m = (sample & 0x7fffffu) | 0x800000u;
            mag = uint32_t((uint64_t(m)*factor)>>shift);
            if (mag > 1024u*unit) return negative ? below : above;
        } // Zero/subnormal always here with shift>=61.
        // Intercept + truncated product cost <2 Q20 units. Truncating
        // the scale adds <1025*2^-31 px and binary64 rounding much less:
        // <3 units total. Guard four on *both* sides, including clipping.
        const int y = negative ? top + int(mag) : top - int(mag);
        if (y < -guard) return above;
        if (y > (Height-1)*unit + guard) return below;
        if (y <= guard || y >= (Height-1)*unit - guard) return uncertain;
        const int fraction = y & (unit-1);
        if (fraction>=unit/2-guard && fraction<=unit/2+guard) return uncertain;
        return (y + unit/2)>>20;
    }
};
} // namespace calc_projection
