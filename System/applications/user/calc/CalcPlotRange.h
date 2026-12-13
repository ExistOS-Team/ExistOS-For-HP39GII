#pragma once

#include "CalcEngine.h"

#include <algorithm>
#include <cmath>
#include "CalcFloatOrder.h"

struct CalcPlotLess {
    bool operator()(float a, float b) const {
        return calcFloatKey(calcFloatBits(a)) < calcFloatKey(calcFloatBits(b));
    }
};

#ifdef __arm__
__attribute__((target("arm"), optimize("O2"), noinline))
#endif
static void calcPlotAutoYRange(CalcPlotData &data, float *vals) {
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
        vals[n++] = sample;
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
            std::nth_element(vals, vals + first, vals + n, CalcPlotLess{});
            std::nth_element(vals + first + 1, vals + third, vals + n, CalcPlotLess{});
        }
        const float q1 = vals[first], q3 = vals[third];
        const float iqr = q3 - q1;
        if (iqr > 1e-5f && hi - lo > 4.0f * iqr) {
            const int l = n / 20, h = n - 1 - l;
            if (!ordered) {
                std::nth_element(vals, vals + l, vals + first, CalcPlotLess{});
                std::nth_element(vals + third + 1, vals + h, vals + n, CalcPlotLess{});
            }
            lo = std::max(vals[l], q1 - 2.5f * iqr);
            hi = std::min(vals[h], q3 + 2.5f * iqr);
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
    if (lo < 1e6f && hi > -1e6f) {
        if (lo < -1e6f) lo = -1e6f;
        if (hi > 1e6f) hi = 1e6f;
    }
    if (!(hi > lo)) {
        const float pad = std::max(2.0f, std::fabs(lo) * 1e-5f);
        lo -= pad;
        hi += pad;
    }
    data.y_min_auto = lo;
    data.y_max_auto = hi;
}
