#pragma once

#include <cmath>

struct CalcRootPoint {
    double x;
    double y;
    double residual;
};

template<class Evaluate>
bool findCalcRoot(Evaluate evaluate, double x_min, double x_max, double near_x,
                  CalcRootPoint &root) {
    const int intervals = 128;
    const double step = (x_max - x_min) / intervals;
    bool found = false;
    auto consider = [&](const CalcRootPoint &point) {
        if (!found || std::fabs(point.x - near_x) < std::fabs(root.x - near_x)) {
            root = point;
            found = true;
        }
    };

    CalcRootPoint prev{x_min, 0.0, 0.0};
    bool prev_ok = evaluate(prev);
    if (prev_ok && prev.residual == 0.0) consider(prev);

    for (int i = 1; i <= intervals; ++i) {
        CalcRootPoint point{i == intervals ? x_max : x_min + step * i, 0.0, 0.0};
        const bool ok = evaluate(point);
        if (ok && point.residual == 0.0) {
            consider(point);
        } else if (prev_ok && ok && prev.residual != 0.0 &&
                   std::signbit(prev.residual) != std::signbit(point.residual)) {
            CalcRootPoint lo = prev;
            CalcRootPoint hi = point;
            const double left = std::fabs(lo.residual);
            const double right = std::fabs(hi.residual);
            /* Demand a small residual and a reduction from both endpoints. */
            const double scale = std::fmax(1.0, std::fmax(left, right));
            const double tol = std::fmin(1e-10 * scale, 0.01 * std::fmin(left, right));
            for (int j = 0; j < 48; ++j) {
                CalcRootPoint mid{lo.x + (hi.x - lo.x) * 0.5, 0.0, 0.0};
                if (mid.x == lo.x || mid.x == hi.x || !evaluate(mid)) break;
                if (std::fabs(mid.residual) <= tol) {
                    consider(mid);
                    break;
                }
                if (std::signbit(lo.residual) == std::signbit(mid.residual)) {
                    lo = mid;
                } else {
                    hi = mid;
                }
            }
        }
        prev = point;
        prev_ok = ok;
    }
    return found;
}
