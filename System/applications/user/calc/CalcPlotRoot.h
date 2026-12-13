#pragma once

#include <cmath>

struct CalcRootPoint {
    double x;
    double y;
    double residual;
};

// Preserve the original 128-cell mesh and bisection order inside each
// bracket. Search outwards from Trace so expensive Giac substitutions stop
// once neither unvisited half can contain a nearer root. O(1) storage.
template<class Evaluate>
bool findCalcRoot(Evaluate evaluate, double x_min, double x_max, double near_x,
                  CalcRootPoint &root) {
    const int intervals = 128;
    const double span = x_max - x_min;
    const double step = span / intervals;
    if (!(step > 0.0) || !std::isfinite(span) || !std::isfinite(near_x)) return false;
    const int pivot = near_x <= x_min ? 0 : near_x >= x_max ? intervals
        : static_cast<int>(((near_x - x_min) / span) * intervals + 0.5);
    bool found = false;
    double best = 0;
    auto consider = [&](const CalcRootPoint &point) {
        const double distance = std::fabs(point.x - near_x);
        // The previous left-to-right traversal preferred the left root on ties.
        if (!found || distance < best || (distance == best && point.x < root.x)) {
            root = point;
            best = distance;
            found = true;
        }
    };
    auto sample = [&](int index, CalcRootPoint &pt) {
        pt = {index == intervals ? x_max : x_min + step * index, 0.0, 0.0};
        if (!evaluate(pt) || !std::isfinite(pt.residual)) return false;
        if (pt.residual == 0.0) consider(pt);
        return true;
    };
    auto bracket = [&](CalcRootPoint lo, CalcRootPoint hi) {
        if (lo.residual == 0.0 || hi.residual == 0.0 ||
            std::signbit(lo.residual) == std::signbit(hi.residual)) return;
        const double left = std::fabs(lo.residual);
        const double right = std::fabs(hi.residual);
        // A sign change alone may be a pole. Demand a small residual
        // and a reduction from both endpoints.
        const double scale = std::fmax(1.0, std::fmax(left, right));
        const double tol = std::fmin(1e-10 * scale, 0.01 * std::fmin(left, right));
        for (int j = 0; j < 48; ++j) {
            CalcRootPoint mid{lo.x + (hi.x - lo.x) * 0.5, 0.0, 0.0};
            if (mid.x == lo.x || mid.x == hi.x || !evaluate(mid) ||
                !std::isfinite(mid.residual)) break;
            if (std::fabs(mid.residual) <= tol) {
                consider(mid);
                break;
            }
            if (std::signbit(lo.residual) == std::signbit(mid.residual)) lo = mid;
            else hi = mid;
        }
    };

    int l = pivot, r = pivot;
    CalcRootPoint left;
    bool left_ok = sample(pivot, left);
    CalcRootPoint right = left;
    bool right_ok = left_ok;
    while (!found || best > 0.0) {
        bool advanced = false;
        // Use the inner endpoints as lower bounds, including a possible
        // zero-width tie. The first bracket alone is not enough to stop.
        if (l > 0 && (!found || near_x - left.x <= best)) {
            CalcRootPoint next;
            const bool ok = sample(--l, next);
            if (ok && left_ok) bracket(next, left);
            left = next;
            left_ok = ok;
            advanced = true;
        }
        if (r < intervals && (!found || right.x - near_x <= best)) {
            CalcRootPoint next;
            const bool ok = sample(++r, next);
            if (ok && right_ok) bracket(right, next);
            right = next;
            right_ok = ok;
            advanced = true;
        }
        if (!advanced) break;
    }
    return found;
}
