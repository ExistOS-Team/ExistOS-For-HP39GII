#pragma once

#include "CalcPlotRpn.h"
#include "CalcPlotRoot.h"

// Do not assume a small residual is a root. Instead invert a small class
// of explicitly plotted expressions, then check EVERY in-range candidate
// with the original bytecode. In particular a square or abs at zero need
// not change sign. This does not change the expression or CAS state.
struct CalcPlotInverse {
    const uint8_t *op, *arg;
    const double *constants;
    int length;

    // Recheck only a zero residual. A tiny nonzero product, power, or
    // exponential rounded to zero must not enable a spurious early exit.
    CALC_PLOT_ARM_O2 bool verifyZero(double x, double y, bool degrees, double target) const {
        double actual;
        return evalRpnBody<true>(op,arg,constants,length,x,y,degrees,&actual) && actual==target;
    }

    bool literal(int first, int end, double &value) const {
        if (first>=end || op[first]!=OP_CONST) return false;
        value=constants[arg[first]];
        for (int i=first+1;i<end;++i) {
            if (op[i]!=OP_NEG) return false;
            value=-value;
        }
        return std::isfinite(value);
    }

    struct Candidate {
        int first, end;
        double x;
    };

    // At most one branch point, no recursion or auxiliary operand stack.
    // Inputs are complete RPN programs produced by RpnCompiler.
    int inverse(double target, Candidate (&work)[2]) const {
        work[0]={0,length,target};
        int n=1;
        for (int i=0;i<n;++i) {
            Candidate &a=work[i];
            for (;;) {
                if (a.first>=a.end || !std::isfinite(a.x)) return 0;
                const int code=op[--a.end];
                if (code==OP_VAR_X) {
                    if (a.first!=a.end) return 0;
                    if (a.x==0) a.x=0; // canonical +0 in the Trace label
                    break;
                }
                if (code==OP_NEG) { a.x=-a.x; continue; }
                if (code==OP_SQUARE || code==OP_ABS) {
                    if (a.x<0) return 0;
                    if (a.x==0) continue;
                    if (n!=1) return 0;
                    if (code==OP_SQUARE) a.x=std::sqrt(a.x);
                    work[n++]={a.first,a.end,-a.x};
                    continue;
                }
                if (code==OP_SQRT) {
                    if (a.x<0) return 0;
                    const double before=a.x;
                    a.x*=a.x;
                    if (a.x==0 && before!=0) return 0;
                    continue;
                }
                if (code==OP_CUBE && a.x==0) continue;
                if (code<OP_ADD || code>OP_POW) return 0;
                const int split=a.first+CalcAxisGrid::rightOperand(op+a.first,a.end-a.first);
                if (split<=a.first || split>=a.end) return 0;
                double c;
                const bool rhs=literal(split,a.end,c);
                if (rhs) a.end=split;
                else if (literal(a.first,split,c)) a.first=split;
                else {
                    // Two affine factors can have two roots in one grid cell.
                    if (code!=OP_MUL || n!=1 || a.x!=0) return 0;
                    work[n++]={split,a.end,0};
                    a.end=split;
                    continue;
                }
                if (code==OP_ADD) a.x-=c;
                else if (code==OP_SUB) a.x=rhs ? a.x+c : c-a.x;
                else if (code==OP_POW) {
                    // A positive integer power is zero iff its base is
                    // zero, including powers evaluated by libm beyond 8.
                    if (!rhs || a.x!=0 || c<1 || std::floor(c)!=c) return 0;
                } else {
                    // Never cancel a variable denominator or a zero factor.
                    if (c==0 || (code==OP_DIV && !rhs)) return 0;
                    const double before=a.x;
                    a.x=code==OP_MUL ? a.x/c : a.x*c;
                    if (a.x==0 && before!=0) return 0;
                }
            }
        }
        return n;
    }

    template<class Evaluate>
    bool solve(double target, double lo, double hi, double near_x,
               Evaluate evaluate, CalcRootPoint &root) const {
        if (!(hi>lo) || !std::isfinite(hi-lo) || !std::isfinite(near_x)) return false;
        Candidate work[2];
        const int n=inverse(target,work);
        CalcRootPoint best{};
        bool found=false;
        for (int i=0;i<n;++i) {
            const double x=work[i].x;
            if (x<lo || x>hi) continue;
            CalcRootPoint p{x,0,0};
            if (!evaluate(p) || !std::isfinite(p.y) || p.residual!=0) return false;
            if (!found) { best=p; found=true; continue; }
            const auto &left=x<best.x ? p : best, &right=x<best.x ? best : p;
            // Outside the pair, an extreme Trace coordinate can round both
            // distances to the same number. Compare order first, ties left.
            const bool closerLeft=near_x<=left.x ||
                (near_x<right.x && near_x-left.x<=right.x-near_x);
            best=closerLeft ? left : right;
        }
        if (found) root=best;
        return found;
    }
};
