#pragma once

#include "CalcEngine.h"
#include "CalcFloatOrder.h"

#include <algorithm>
#include <cmath>

// A measurement always evaluates the expression, never a line interpolated
// between screen pixels. A borrowed sampler lives only for this call; neither
// the CAS mailbox nor the worker keeps references to the UI's plot buffers.
class CalcMeasure {
    void *ctx;
    bool (*sample)(void *, double, double &);
    bool at(double x, double &y) const {
        return std::isfinite(x) && sample(ctx, x, y) && std::isfinite(y);
    }

    // RPN has already evaluated every column at screen resolution. Rank the
    // binary32 cache without soft-float comparisons, but recompute the winner
    // in binary64. A wide tie can hide variation below a display ULP: rescan
    // that case directly instead of choosing the first rounded value.
    static int seed(const CalcPlotData &data, bool minimum) {
        int pick = -1;
        uint32_t top = UINT32_MAX;
        bool wide_tie = false;
        const uint32_t mask = minimum ? 0 : UINT32_MAX;
        for (int i = 0; i < data.count; ++i) {
            const uint32_t bits = calcFloatBits(data.samples.y[i]);
            if ((bits & 0x7fffffffU) >= 0x7f800000U) continue;
            const uint32_t rank = calcFloatKey(bits) ^ mask;
            if (rank < top) {
                top = rank;
                pick = i;
                wide_tie = false;
            } else if (rank == top && i > pick + 1) wide_tie = true;
        }
        return wide_tie ? -1 : pick;
    }

    template<class Sample>
    static bool invoke(void *p, double x, double &y) {
        return (*static_cast<Sample *>(p))(x, y);
    }

public:
    template<class Sample>
    explicit CalcMeasure(Sample &fn) : ctx(&fn), sample(&invoke<Sample>) {}

    // Two-sided numerical slope. Compare shrinking secants on *both* sides
    // as well as their Richardson estimates. A symmetric quotient alone
    // reports f'(0)=0 for abs(x), and even looks finite across 1/x.
    bool slope(double x, double span, double &value, double &y,
               bool require_signal = false) const {
        if (!(span > 0) || !std::isfinite(span)) return false;
        const double eps = std::numeric_limits<double>::epsilon();
        double h = std::max(std::min(0.001, span * 0.0001), 512 * eps * std::fabs(x));
        if (!(h > 0) || !at(x, y)) return false;
        double prev = 0, prev_rich = 0, prev_gap = 0;
        bool shrinking = true;
        for (int level = 0; level < 3; ++level, h *= 0.25) {
            const double a = x - h, b = x + h;
            double left, right;
            if (!(a < x && b > x) || !at(a, left) || !at(b, right)) return false;
            const double l = (y - left) / (x - a), r = (right - y) / (b - x);
            const double centre = (l + r) * 0.5, gap = std::fabs(l - r);
            if (!std::isfinite(centre) || !std::isfinite(gap)) return false;
            const double rich = centre + (centre - prev) / 15.0;
            if (level) {
                const double error = 32 * eps * std::max(std::fabs(y),
                    std::max(std::fabs(left), std::fabs(right))) / h;
                const double tolerance = 1e-5 * std::max(std::fabs(l), std::fabs(r)) + error;
                shrinking &= gap <= prev_gap * 0.5 + error;
                if (level == 2) {
                    // A huge common offset can swallow BOTH sides of a
                    // cusp (1e15+abs(x)). Never call that evidence of a
                    // horizontal tangent when even a unit slope is lost.
                    if (error >= std::max(1.0, std::max(std::fabs(l), std::fabs(r))) ||
                        !std::isfinite(rich) || !std::isfinite(tolerance) ||
                        (gap > tolerance && !shrinking) ||
                        std::fabs(rich - prev_rich) > tolerance + 1e-11) return false;
                    // Do not export a rounded flat patch as a tangent. The
                    // finer samples need a resolved value change, including
                    // at an extremum where the *signed* average can be zero.
                    if (require_signal &&
                        (error >= 1e-3 * std::max(std::fabs(l), std::fabs(r)) ||
                         (!shrinking && gap > error) ||
                         std::fabs(rich - prev_rich) > tolerance))
                        return false;
                    value = rich;
                    return true;
                }
            }
            prev = centre;
            prev_rich = rich;
            prev_gap = gap;
        }
        return false;
    }

    // One best bracket of the sampled window, *including* endpoints. Not
    // a proof of a global optimum: sub-pixel features can escape the mesh.
    bool extreme(double a, double b, bool minimum, const CalcPlotData *cache,
                 double &x, double &y) const {
        const double span = b - a;
        if (!(span > 0) || !std::isfinite(span)) return false;
        auto better = [minimum](double v, double old) { return minimum ? v < old : v > old; };
        int index = -1;
        if (cache && cache->valid && cache->used_fast_rpn && !cache->is_implicit &&
            cache->count >= 129 && cache->count <= CALC_PLOT_MAX_SAMPLES &&
            cache->x_min == a && cache->x_max == b)
            index = seed(*cache, minimum);
        const int cells = index >= 0 ? cache->count - 1 : 128;
        const double step = span / cells;
        if (!(step > 0.0)) return false;
        auto grid = [&](int i) { return i == cells ? b : a + step * i; };
        if (index >= 0) {
            x = grid(index);
            if (!at(x, y)) return false;
        } else {
            for (int i = 0; i <= cells; ++i) {
                const double q = grid(i);
                double z;
                if (at(q, z) && (index < 0 || better(z, y))) {
                    index = i;
                    x = q;
                    y = z;
                }
            }
            if (index < 0) return false;
        }

        double lo = grid(std::max(index - 1, 0)), hi = grid(std::min(index + 1, cells));
        // A parabola is exact for a quadratic and provides a useful seed for
        // smooth functions. Never trust it across missing endpoints.
        if (lo < x && x < hi) {
            double l, r;
            if (at(lo, l) && at(hi, r)) {
                const double den = (l - y) + (r - y);
                if (den != 0.0) {
                    const double q = x + 0.5 * step * ((l - r) / den);
                    double z;
                    if (lo < q && q < hi && q != x && at(q, z) && better(z, y)) {
                        x = q;
                        y = z;
                    }
                }
            }
        }

        // Keep the best evaluated point, so only one new sample is required
        // for each contraction. Missing points bound the real domain.
        for (int i = 0; i < 44 && hi - lo > step * 1e-8; ++i) {
            const bool right = hi - x > x - lo;
            const double end = right ? hi : lo;
            const double q = x + (end - x) * 0.3819660112501051;
            if (q == x || q == end) break;
            double z;
            if (at(q, z) && better(z, y)) {
                if (right) lo = x; else hi = x;
                x = q;
                y = z;
            } else if (right) hi = q; else lo = q;
        }

        // A pole looks better and better without ever settling. Reject
        // unresolved jumps at the scale of the reported value; a continuous
        // cusp or a sqrt boundary contracts on its valid side.
        if (a < x && x < b) {
            for (int side : {-1, 1}) {
                const double delta = side * step;
                const double q = x + delta / 8192.0, p = x + delta * 0.5;
                double near, far;
                if (q < a || q > b || !at(q, near)) continue;
                const double jump = std::fabs(near - y);
                if (jump > 0.125 * std::fabs(y) && p >= a && p <= b && at(p, far) &&
                    jump > 0.25 * std::fabs(far - y))
                    return false;
            }
        }
        return std::isfinite(x) && std::isfinite(y);
    }
};
