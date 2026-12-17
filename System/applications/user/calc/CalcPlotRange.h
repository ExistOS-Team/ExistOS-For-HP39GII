#pragma once

#include "CalcEngine.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include "CalcFloatOrder.h"

// A narrow, high-offset graph can disappear even when all double values
// differ. Keep float differences from the first double, without changing
// RPN evaluation order or sampling twice. Raw binary32 codes of either sign
// within +/-127 bins are reversible in a byte. Otherwise restore every
// earlier absolute float *bit for bit*, including before edge refinement.
class CalcLocalOrdinate {
    uint32_t first = 1; // sentinel before column zero; zero permanently disables

    void rollback(CalcPlotData &data, int n) {
        for (int i = 0; i < n; ++i) {
            uint32_t bits = first + data.samples.local.bins[i] - 127U;
            std::memcpy(&data.samples.y[i], &bits, sizeof(bits));
        }
        data.clearLocalY();
        first = 0;
    }

public:
    void store(CalcPlotData &data, int i, double y, float absolute) {
        if (first) {
            uint32_t bits = calcFloatBits(absolute);
            uint32_t mag = bits & 0x7fffffffU;
            if (!i) {
                if (mag >= calcFloatBits(4194304.f) && mag < calcFloatBits(1e12f)) {
                    first = bits;
                    data.samples.local.origin = y;
                    data.local_y = true;
                } else first = 0;
            }
            if (first) {
                const uint32_t bin = bits - first + 127U;
                // A changed sign, zero, hole, infinity, or Auto cutoff also
                // abandons the local representation. No branch crossing.
                if (bin > 254U || mag >= calcFloatBits(1e12f)) {
                    rollback(data, i);
                } else {
                    data.samples.local.bins[i] = uint8_t(bin);
                    absolute = float(y - data.samples.local.origin);
                }
            }
        }
        data.samples.y[i] = absolute;
    }
};

// Decode only selected ranks; exact inverse including -0 and subnormals.
static inline float calcPlotFromRank(uint32_t key) {
    const uint32_t bits = key ^ ((key >> 31) ? 0x80000000U : 0xffffffffU);
    float val;
    std::memcpy(&val, &bits, sizeof(val));
    return val;
}

#ifdef __arm__
__attribute__((target("arm"), optimize("O2"), noinline))
#endif
static void calcPlotAutoYRange(CalcPlotData &data, uint32_t *vals) {
    const int max_n = std::min(data.count, CALC_PLOT_MAX_SAMPLES);
    bool ascending = true, descending = true;
    int n = 0;
    uint32_t prev = 0, least = UINT32_MAX, greatest = 0;
    float lo = 0, hi = 0;
    for (int i = 0; i < max_n; ++i) {
        const float sample = data.samples.y[i];
        const uint32_t bits = calcFloatBits(sample);
        // This also excludes both infinities and every NaN payload.
        if ((bits & 0x7fffffffU) >= calcFloatBits(1e12f)) continue;
        const uint32_t key = calcFloatKey(bits);
        if (n) {
            ascending &= prev <= key;
            descending &= prev >= key;
        }
        if (key < least) { least = key; lo = sample; }
        if (key > greatest) { greatest = key; hi = sample; }
        prev = key;
        vals[n++] = key;
    }
    if (!n) {
        data.y_min_auto = -5.0f;
        data.y_max_auto = 5.0f;
        return;
    }

    // A descending curve needs only a reversal, not a partition.
    if (!ascending && descending) std::reverse(vals, vals + n);
    const bool ordered = ascending || descending;
    const int first = n / 4, third = 3 * n / 4;
    if (n >= 16) {
        // Preserve the original exact ranks, not interpolated percentiles.
        // The Q1 partition bounds Q3; tail ranks are needed only for poles.
        if (!ordered) {
            std::nth_element(vals, vals + first, vals + n);
            std::nth_element(vals + first + 1, vals + third, vals + n);
        }
        const float q1 = calcPlotFromRank(vals[first]), q3 = calcPlotFromRank(vals[third]);
        const float iqr = q3 - q1;
        if (iqr > 1e-5f && hi - lo > 4.0f * iqr) {
            const int l = n / 20, h = n - 1 - l;
            if (!ordered) {
                std::nth_element(vals, vals + l, vals + first);
                std::nth_element(vals + third + 1, vals + h, vals + n);
            }
            lo = std::max(calcPlotFromRank(vals[l]), q1 - 2.5f * iqr);
            hi = std::min(calcPlotFromRank(vals[h]), q3 + 2.5f * iqr);
        }
    }
    float span = hi - lo;
    if (span < 1e-4f) {
        float mid = 0.5f * (lo + hi);
        lo = mid - 2.0f;
        hi = mid + 2.0f;
    } else {
        float pad = span * 0.15f;
        lo -= pad;
        hi += pad;
    }

    // Clipping a range wholly outside ±1e6 used to invert the viewport.
    if (!data.local_y && lo < 1e6f && hi > -1e6f) {
        if (lo < -1e6f) lo = -1e6f;
        if (hi > 1e6f) hi = 1e6f;
    }
    if (!(hi > lo)) {
        const float pad = std::max(2.0f, std::fabs(lo) * 1e-5f);
        lo -= pad;
        hi += pad;
    }
    if (data.local_y) {
        const double origin = data.samples.local.origin;
        data.y_min = origin + double(lo);
        data.y_max = origin + double(hi);
        // Each of the 98 LCD rows must have a representable ordinate,
        // even when the variation above the large origin is just one ULP.
        const double pad = std::fabs(origin) * (128 * std::numeric_limits<double>::epsilon());
        if (data.y_max - data.y_min < pad + pad) {
            const double mid = (data.y_min + data.y_max) * 0.5;
            data.y_min = mid - pad;
            data.y_max = mid + pad;
        }
        // The historical binary32 fields alone cannot encode these bounds.
        // Keep absolute approximations for compatibility; Auto uses doubles.
        lo = float(data.y_min);
        hi = float(data.y_max);
    }
    data.y_min_auto = lo;
    data.y_max_auto = hi;
}
