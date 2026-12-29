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
                  CalcRootPoint &root, bool require_x = false) {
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
        // Outside the window both distances can round to the same number.
        const bool rightmost = require_x && near_x >= x_max;
        if (!found || distance < best ||
            (distance == best && (rightmost ? point.x > root.x : point.x < root.x))) {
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
    auto bracket = [&](const CalcRootPoint &a, const CalcRootPoint &b) {
        if (a.residual == 0.0 || b.residual == 0.0 ||
            std::signbit(a.residual) == std::signbit(b.residual)) return;
        CalcRootPoint lo = a, hi = b;
        const double left = std::fabs(lo.residual);
        const double right = std::fabs(hi.residual);
        // A sign change alone may be a pole. Demand a small residual
        // and a reduction from both endpoints.
        const double scale = std::fmax(1.0, std::fmax(left, right));
        const double tol = std::fmin(1e-10 * scale, 0.01 * std::fmin(left, right));
        for (int j = 0; j < 48; ++j) {
            CalcRootPoint mid{lo.x + (hi.x - lo.x) * 0.5, 0.0, 0.0};
            if (mid.x == lo.x || mid.x == hi.x) {
                // At adjacent doubles no further refinement is possible.
                if (require_x) {
                    const auto &edge = std::fabs(lo.residual) <= std::fabs(hi.residual) ? lo : hi;
                    if (std::fabs(edge.residual) <= tol) consider(edge);
                }
                break;
            }
            if (!evaluate(mid) || !std::isfinite(mid.residual)) break;
            // A flat curve can meet the residual test on the first probe.
            // For pure RPN, require at least 25 halvings (1/2^32 of
            // the window). Near zero, refine to relative precision or
            // the existing 48-step budget. A checked zero can end it
            // earlier. Do not add speculative evaluations on the Giac path.
            if (std::fabs(mid.residual) <= tol && (!require_x || mid.residual == 0.0 ||
                j == 47 || (j >= 24 && (std::fabs(mid.x) >= step ||
                                       hi.x-lo.x <= 1e-7*std::fabs(mid.x))))) {
                consider(mid);
                break;
            }
            auto &edge = std::signbit(lo.residual) == std::signbit(mid.residual) ? lo : hi;
            edge.x = mid.x;
            edge.y = mid.y;
            edge.residual = mid.residual;
        }
    };

    // Contacts do not bracket a sign change. Refine a strict local
    // residual minimum inside three finite like-sign samples. Only accept
    // an actual checked zero from the native audited evaluator; a "small"
    // positive minimum (even at tiny units) is never a root. Unsupported
    // Giac paths retain the existing sign-bracket search.
    auto contact = [&](const CalcRootPoint &a,const CalcRootPoint &m,const CalcRootPoint &b) {
        if (!require_x || a.residual==0 || m.residual==0 || b.residual==0 ||
            std::signbit(a.residual)!=std::signbit(m.residual) ||
            std::signbit(b.residual)!=std::signbit(m.residual) ||
            !(std::fabs(m.residual)<std::fabs(a.residual) &&
              std::fabs(m.residual)<std::fabs(b.residual))) return;
        double lo=a.x,hi=b.x;
        for(int i=0;i<96;++i) {
            const double d=(hi-lo)/3;
            CalcRootPoint u{lo+d,0.,0.},v{hi-d,0.,0.};
            if (!(lo<u.x&&u.x<v.x&&v.x<hi)) {
                CalcRootPoint mid{lo+(hi-lo)*0.5,0.,0.};
                if (evaluate(mid)&&mid.residual==0)consider(mid);
                break;
            }
            if(!evaluate(u)||!evaluate(v)||!std::isfinite(u.residual)||!std::isfinite(v.residual))break;
            if(u.residual==0||v.residual==0) {
                if(u.residual==0)consider(u);
                if(v.residual==0)consider(v);
                break;
            }
            if(std::fabs(u.residual)<=std::fabs(v.residual))hi=v.x;else lo=u.x;
        }
    };
    int l = pivot, r = pivot;
    CalcRootPoint points[3],left_inner{},right_inner{};
    auto *left=points,*right=points+1,*next=points+2;
    bool left_ok=sample(pivot,*left);
    *right=*left;
    const CalcRootPoint middle=*left;
    const bool middle_ok=left_ok;
    bool right_ok=left_ok,li_ok=false,ri_ok=false,checked_middle=false;
    while(!found||best>0.0) {
        bool advanced=false;
        // A three-point contact can extend a cell inwards, so its lower
        // distance bound uses the inward neighbour, not just the endpoint.
        if(l>0&&(!found||near_x-(require_x&&li_ok?left_inner.x:left->x)<=best)) {
            const bool ok=sample(--l,*next);
            if(ok&&left_ok)bracket(*next,*left);
            if(ok&&left_ok&&li_ok)contact(*next,*left,left_inner);
            left_inner=*left;li_ok=left_ok;
            auto *old=left;left=next;next=old;left_ok=ok;
            advanced=true;
        }
        if(r<intervals&&(!found||(require_x&&ri_ok?right_inner.x:right->x)-near_x<=best)) {
            const bool ok=sample(++r,*next);
            if(ok&&right_ok)bracket(*right,*next);
            if(ok&&right_ok&&ri_ok)contact(right_inner,*right,*next);
            right_inner=*right;ri_ok=right_ok;
            auto *old=right;right=next;next=old;right_ok=ok;
            advanced=true;
        }
        if(!checked_middle&&l==pivot-1&&r==pivot+1&&left_ok&&middle_ok&&right_ok) {
            contact(*left,middle,*right);checked_middle=true;
        }
        if(!advanced)break;
    }
    return found;
}
