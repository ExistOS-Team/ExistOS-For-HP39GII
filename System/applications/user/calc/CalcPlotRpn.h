#pragma once
#include "CalcEngine.h"
#include "CalcRealProgram.h"


/** Returns true if buffer slice contains standalone identifier 'y' or 'Y'. */
static inline bool containsIdentY(const char *s, size_t len) {
    for (size_t i = 0; i < len; ) {
        unsigned char ch = (unsigned char)s[i];
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_') {
            size_t start = i++;
            while (i < len &&
                   (((unsigned char)s[i] >= 'a' && (unsigned char)s[i] <= 'z') ||
                    ((unsigned char)s[i] >= 'A' && (unsigned char)s[i] <= 'Z') ||
                    ((unsigned char)s[i] >= '0' && (unsigned char)s[i] <= '9') ||
                    s[i] == '_')) {
                i++;
            }
            if ((i - start) == 1U && (s[start] == 'y' || s[start] == 'Y')) {
                return true;
            }
        } else {
            i++;
        }
    }
    return false;
}

/**
 * Normalizes a plot input into either an explicit RHS expression (`*is_implicit_out = false`)
 * or a zero-level implicit equation `(LHS)-(RHS)` (`*is_implicit_out = true`).
 */
static inline bool preparePlotEquation(const char *raw, char *work_out, size_t work_cap,
                                       bool *is_implicit_out) {
    if (raw == NULL || work_out == NULL || work_cap < 8U || is_implicit_out == NULL) {
        return false;
    }
    while (*raw == ' ') raw++;
    size_t rlen = strlen(raw);
    while (rlen > 0U && raw[rlen - 1U] == ' ') rlen--;
    if (rlen == 0U) return false;

    int depth = 0;
    bool in_quote = false;
    const char *eq_pos = NULL;
    size_t eq_len = 0;
    for (size_t i = 0; i < rlen; i++) {
        char c = raw[i];
        if (c == '"' && (i == 0 || raw[i - 1U] != '\\')) {
            in_quote = !in_quote;
            continue;
        }
        if (in_quote) continue;
        if (c == '(' || c == '[' || c == '{') { depth++; continue; }
        if (c == ')' || c == ']' || c == '}') { if (depth > 0) depth--; continue; }
        if (depth == 0 && c == '=') {
            char prev = (i > 0U) ? raw[i - 1U] : '\0';
            if (prev == '!' || prev == '<' || prev == '>' || prev == ':') {
                return false;
            }
            if (eq_pos != NULL) {
                return false; /* Multiple top-level equations */
            }
            eq_pos = raw + i;
            if (i + 1U < rlen && raw[i + 1U] == '=') {
                eq_len = 2U;
                i++;
            } else {
                eq_len = 1U;
            }
        }
    }

    if (eq_pos == NULL) {
        if (rlen >= work_cap) return false;
        memcpy(work_out, raw, rlen);
        work_out[rlen] = '\0';
        *is_implicit_out = containsIdentY(raw, rlen);
        return true;
    }

    const char *lhs = raw;
    size_t lhs_len = (size_t)(eq_pos - raw);
    while (lhs_len > 0U && *lhs == ' ') { lhs++; lhs_len--; }
    while (lhs_len > 0U && lhs[lhs_len - 1U] == ' ') { lhs_len--; }

    const char *rhs = eq_pos + eq_len;
    size_t rhs_len = (size_t)((raw + rlen) - rhs);
    while (rhs_len > 0U && *rhs == ' ') { rhs++; rhs_len--; }
    while (rhs_len > 0U && rhs[rhs_len - 1U] == ' ') { rhs_len--; }

    if (lhs_len == 0U || rhs_len == 0U) return false;

    bool lhs_is_y = (lhs_len == 1U && (lhs[0] == 'y' || lhs[0] == 'Y'));
    bool lhs_is_fx = (lhs_len == 4U && (lhs[0] == 'f' || lhs[0] == 'F') &&
                      lhs[1] == '(' && (lhs[2] == 'x' || lhs[2] == 'X') && lhs[3] == ')');
    if ((lhs_is_y || lhs_is_fx) && !containsIdentY(rhs, rhs_len)) {
        if (rhs_len >= work_cap) return false;
        memcpy(work_out, rhs, rhs_len);
        work_out[rhs_len] = '\0';
        *is_implicit_out = false;
        return true;
    }

    if (lhs_len + rhs_len + 6U > work_cap) return false;
    int n = snprintf(work_out, work_cap, "(%.*s)-(%.*s)",
                     (int)lhs_len, lhs, (int)rhs_len, rhs);
    if (n <= 0 || (size_t)n >= work_cap) return false;
    *is_implicit_out = true;
    return true;
}

// Partial evaluation after the full parser has accepted the expression. Reduce
// *closed* operations only: no identities, no reassociation, no cancellation
// across variables or domain holes. The root verifier must accept the same
// intermediate operations; if it refuses, leave that subtree as bytecode.
// Angle-dependent opcodes remain live when switching DEG/RAD after compile.
static inline void foldPlotLiterals(RpnCompiler &p) {
    int w=0;
    for (int i=0;i<p.len;++i) {
        const uint8_t op=p.out_op[i];
        p.out_op[w]=op;
        p.out_arg[w++]=p.out_arg[i];
        if (op<=OP_VAR_Y || (op>=OP_SIN && op<=OP_ATAN)) continue;
        const bool binary=op<=OP_POW;
        const int start=w-(binary ? 3 : 2);
        if (start<0 || p.out_op[start]!=OP_CONST ||
            (binary && p.out_op[start+1]!=OP_CONST)) continue;
        double v;
        if (!auditedRpn(p.out_op+start,p.out_arg+start,p.out_consts,
                               w-start,0.,0.,false,&v)) continue;
        int k=0;
        while(k<p.const_cnt && memcmp(&v,p.out_consts+k,sizeof(v))) ++k;
        if (k==p.const_cnt) {
            if (k>=p.max_consts) continue;
            p.out_consts[p.const_cnt++]=v;
        }
        p.out_arg[start]=uint8_t(k);
        w=start+1;
    }
    p.len=w;
}

static inline bool evalSimpleNumericExpr(const char *expr, bool deg_mode, double *out_val) {
    if (expr == NULL || out_val == NULL) return false;
    uint8_t ops[48];
    uint8_t args[48];
    double consts[16];
    RpnCompiler comp{};
    comp.p = expr;
    comp.out_op = ops;
    comp.out_arg = args;
    comp.out_consts = consts;
    comp.max_ops = 48;
    comp.max_consts = 16;
    comp.allow_y = false;
    if (!comp.parseAll() || comp.saw_x) return false;
    return evalRpnProgram(ops, args, consts, comp.len, 0.0, 0.0, deg_mode, out_val);
}

static CALC_PLOT_OPT_O2 void
refineRpnPlotEdges(const uint8_t *ops, const uint8_t *args, const double *consts, int len,
                   double x_min, double dx, int samples, bool deg_mode,
                   CalcPlotData *out) {
    out->edge_count = 0;
    for (int i = 0; i < samples - 1; i++) {
        bool ok_a = std::isfinite(out->samples.y[i]);
        bool ok_b = std::isfinite(out->samples.y[i + 1]);
        if (ok_a == ok_b) continue;
        if (out->edge_count >= CALC_PLOT_MAX_EDGES) break;

        double x_good = x_min + dx * (double)(ok_a ? i : (i + 1));
        double x_bad  = x_min + dx * (double)(ok_a ? (i + 1) : i);
        double y_start = (double)(ok_a ? out->samples.y[i] : out->samples.y[i + 1]);
        (void)evalRpnProgram(ops, args, consts, len, x_good, 0.0, deg_mode, &y_start);

        double x_start = x_good;
        double y_good  = y_start;
        double step_dy = 0.0;

        for (int k = 0; k < 14; k++) {
            double xm = 0.5 * (x_good + x_bad);
            double ym = 0.0;
            if (evalRpnProgram(ops, args, consts, len, xm, 0.0, deg_mode, &ym) && fabs(ym) < 1e30) {
                step_dy = ym - y_good;
                x_good = xm;
                y_good = ym;
            } else {
                x_bad = xm;
            }
        }

        if (fabs(y_good - y_start) > 0.5 && fabs(step_dy) > 0.08 && fabs(y_good) < 1e4) {
            for (int k = 0; k < 44; k++) {
                double xm = 0.5 * (x_good + x_bad);
                if (xm == x_good || xm == x_bad) break;
                double ym = 0.0;
                if (evalRpnProgram(ops, args, consts, len, xm, 0.0, deg_mode, &ym) && fabs(ym) < 1e4) {
                    step_dy = ym - y_good;
                    x_good = xm;
                    y_good = ym;
                    if (fabs(step_dy) <= 0.05) break;
                } else {
                    x_bad = xm;
                }
            }
        }

        CalcPlotEdge &e = out->samples.edges[out->edge_count++];
        e.x0 = x_start;
        e.y0 = y_start;
        e.x1 = x_good;
        e.y1 = y_good;
    }
}

struct ImplSubCorner {
    double px;
    double py;
    double v;
    bool ok;
};

static inline int implRoundPx(double v) {
    return plotNegative(v) ? (int)(v - 0.5) : (int)(v + 0.5);
}

static inline CALC_PLOT_OPT_O2 void plotDrawImplSeg(uint8_t *bits, double x0_px, double y0_px,
                                                    double x1_px, double y1_px) {
    int ix0 = implRoundPx(x0_px);
    int iy0 = implRoundPx(y0_px);
    int ix1 = implRoundPx(x1_px);
    int iy1 = implRoundPx(y1_px);

    if (ix0 < 0) ix0 = 0; else if (ix0 >= CALC_PLOT_IMPL_W) ix0 = CALC_PLOT_IMPL_W - 1;
    if (ix1 < 0) ix1 = 0; else if (ix1 >= CALC_PLOT_IMPL_W) ix1 = CALC_PLOT_IMPL_W - 1;
    if (iy0 < 0) iy0 = 0; else if (iy0 >= CALC_PLOT_IMPL_H) iy0 = CALC_PLOT_IMPL_H - 1;
    if (iy1 < 0) iy1 = 0; else if (iy1 >= CALC_PLOT_IMPL_H) iy1 = CALC_PLOT_IMPL_H - 1;

    int dx = (ix1 >= ix0) ? (ix1 - ix0) : (ix0 - ix1);
    int sx = (ix0 < ix1) ? 1 : -1;
    int dy = -((iy1 >= iy0) ? (iy1 - iy0) : (iy0 - iy1));
    int sy = (iy0 < iy1) ? 1 : -1;
    int err = dx + dy;

    for (;;) {
        calcPlotImplSetBit(bits, ix0, iy0);
        if (ix0 == ix1 && iy0 == iy1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; ix0 += sx; }
        if (e2 <= dx) { err += dx; iy0 += sy; }
    }
}

template <typename EvalFn>
static CALC_PLOT_OPT_O2 bool evalImplEdgeCross(const ImplSubCorner &a, const ImplSubCorner &b,
                                               double x_min, double y_max, double dx_px, double dy_px,
                                               const EvalFn &evalFn,bool vertical,
                                               double *cx_out, double *cy_out) {
    if (!a.ok || !b.ok) return false;
    if (plotZero(a.v)) { *cx_out = a.px; *cy_out = a.py; return true; }
    if (plotZero(b.v)) { *cx_out = b.px; *cy_out = b.py; return true; }
    if (plotNegative(a.v) == plotNegative(b.v)) return false;

    // Every supplied edge is exactly horizontal or vertical in finite
    // LCD coordinates. Carry its fixed coordinate without soft-float
    // midpoint/interpolation work (including in partial-NaN cells).
    const double start=vertical?a.py:a.px,end=vertical?b.py:b.px;
    const double mid=.5*(start+end);
    const double mpx=vertical?a.px:mid,mpy=vertical?mid:a.py;
    double fm = 0.0;
    if (!evalFn(x_min + mpx * dx_px, y_max - mpy * dy_px, &fm)) {
        return false;
    }

    if (plotZero(fm)) {
        *cx_out = mpx;
        *cy_out = mpy;
        return true;
    }

    // Nonzero ends are opposite in sign, hence at most one of the old
    // product comparisons can pass. Keep the exact multiply last since a
    // real subnormal underflow must still behave as the original predicate.
    const bool crossA=plotNegative(a.v)!=plotNegative(fm);
    const double same=crossA?b.v:a.v;
    if(fabs(fm)>1.6*fabs(same)&&fabs(a.v-b.v)>1e-6&&fm*same>0.)return false;
    const double p0=crossA?start:mid,p1=crossA?mid:end;
    const double v0=crossA?a.v:fm,v1=crossA?fm:b.v;
    double denom = v0 - v1;
    double t = (!plotFinite(denom) || plotZero(denom)) ? 0.5 : (v0 / denom);
    if (!plotFinite(t) || t < 0.0 || t > 1.0) t = 0.5;
    const double pos=p0+t*(p1-p0);
    *cx_out=vertical?a.px:pos;*cy_out=vertical?pos:a.py;
    return true;
}

// Screen y is finite and nonnegative. Its mapping to world y is monotone,
// so only the two extrema need soft-float multiply/subtract at the end.
struct ImplVisible {
    double top = CALC_PLOT_IMPL_H, bottom = 0;
    inline CALC_PLOT_OPT_O2 void add(double py) {
        const uint64_t pos = plotDoubleBits(py);
        if (pos < plotDoubleBits(top)) top = py;
        if (pos > plotDoubleBits(bottom)) bottom = py;
    }
};

static inline CALC_PLOT_OPT_O2 void emitImplPlotSeg(uint8_t *bits, double x0, double y0,
                                                    double x1, double y1, ImplVisible &visible) {
    plotDrawImplSeg(bits, x0, y0, x1, y1);
    visible.add(y0);
    visible.add(y1);
}

// Adjacent subcells traverse each common edge in the *same* orientation.
// Save its one varying screen coordinate, or a rejected-pole sentinel.
// Only the pure RPN sampler opts in; the Giac fallback keeps all its probes.
// Row tags prevent skipped cells from leaking results into a later row.
struct ImplCrossings {
    enum { NX = 64 };
    double bottom[2*NX], right[2], edge[12];
    uint8_t row[NX] = {};
    int last = -1;

    inline CALC_PLOT_OPT_O2 void enter(int gx, int gy) {
        // Horizontal edges: top 0,1; middle 2,3; bottom 4,5.
        // Vertical pairs (top, bottom): left 6,7; middle 8,9; right 10,11.
        const bool above = gy && row[gx] == gy;
        const bool beside = gx && last == gy*NX + gx-1;
        edge[0] = above ? bottom[2*gx] : NAN;
        edge[1] = above ? bottom[2*gx+1] : NAN;
        edge[6] = beside ? right[0] : NAN;
        edge[7] = beside ? right[1] : NAN;
        edge[2] = edge[3] = edge[4] = edge[5] = NAN;
        edge[8] = edge[9] = edge[10] = edge[11] = NAN;
    }
    inline CALC_PLOT_OPT_O2 void leave(int gx, int gy) {
        row[gx] = gy+1;
        last = gy*NX + gx;
        bottom[2*gx] = edge[4]; bottom[2*gx+1] = edge[5];
        right[0] = edge[10]; right[1] = edge[11];
    }
};

template<class EvalFn>
static inline CALC_PLOT_OPT_O2 bool implCrossing(const ImplSubCorner &a, const ImplSubCorner &b,
                                               double xmin, double ymax, double dx, double dy,
                                               const EvalFn &eval, ImplCrossings *cache,
                                               unsigned sub, unsigned edge, double *x, double *y) {
    static const uint8_t ids[4][4] = {
        {0,8,2,6}, {1,10,3,8}, {3,11,5,9}, {2,9,4,7}
    };
    const bool vertical = (edge & 1) != 0;
    double *p = cache ? &cache->edge[ids[sub][edge]] : nullptr;
    if (p && plotFinite(*p)) {
        if (plotNegative(*p)) return false;
        *x = vertical ? a.px : *p;
        *y = vertical ? *p : a.py;
        return true;
    }
    const bool ok = evalImplEdgeCross(a, b, xmin, ymax, dx, dy, eval, vertical, x, y);
    if (p) *p = ok ? (vertical ? *y : *x) : -1.0;
    return ok;
}

template <typename EvalFn>
static CALC_PLOT_OPT_O2 void rasterizeImplSubCell(const ImplSubCorner &c00, const ImplSubCorner &c10,
                                                  const ImplSubCorner &c11, const ImplSubCorner &c01,
                                                  double x_min, double y_max, double dx_px, double dy_px,
                                                  const EvalFn &evalFn, uint8_t *bits,
                                                  ImplVisible &visible,
                                                  ImplCrossings *cache, unsigned sub) {
    const ImplSubCorner *ea[4] = { &c00, &c10, &c01, &c00 };
    const ImplSubCorner *eb[4] = { &c10, &c11, &c11, &c01 };

    if (c00.ok && c10.ok && c11.ok && c01.ok) {
        const unsigned zero = (plotZero(c00.v) ? 8 : 0) | (plotZero(c10.v) ? 4 : 0) |
                              (plotZero(c11.v) ? 2 : 0) | (plotZero(c01.v) ? 1 : 0);
        const unsigned negative = (plotNegative(c00.v) ? 8 : 0) | (plotNegative(c10.v) ? 4 : 0) |
                                  (plotNegative(c11.v) ? 2 : 0) | (plotNegative(c01.v) ? 1 : 0);
        // The asymptotic decider treats -0 and +0 as nonnegative.
        const int mask = (15U ^ negative) | zero;
        if (zero && zero != 15) {
            for (int e = 0; e < 4; e++) {
                if (plotZero(ea[e]->v) && plotZero(eb[e]->v)) {
                    emitImplPlotSeg(bits, ea[e]->px, ea[e]->py, eb[e]->px, eb[e]->py, visible);
                }
            }
            const ImplSubCorner *corners[4] = { &c00, &c10, &c11, &c01 };
            for (int k = 0; k < 4; k++) {
                if (plotZero(corners[k]->v)) {
                    calcPlotImplSetBit(bits, implRoundPx(corners[k]->px), implRoundPx(corners[k]->py));
                    visible.add(corners[k]->py);
                }
            }
        }

        if (mask == 0 || mask == 15) return;

        int pairs[4] = { -1, -1, -1, -1 };
        if (mask == 5 || mask == 10) {
            double cpx = 0.5 * (c00.px + c10.px);
            double cpy = 0.5 * (c00.py + c01.py);
            double fc = 0.0;
            bool fc_ok = evalFn(x_min + cpx * dx_px, y_max - cpy * dy_px, &fc);
            // Edges 0-1 and 2-3 isolate TR and BL. Choose them only when
            // those corners have the opposite sign to the saddle center.
            if (!fc_ok) return;
            if ((fc >= 0.0) != (mask == 5)) {
                pairs[0] = 0; pairs[1] = 1;
                pairs[2] = 2; pairs[3] = 3;
            } else {
                pairs[0] = 0; pairs[1] = 3;
                pairs[2] = 1; pairs[3] = 2;
            }
        } else {
            static const int8_t kLut[8][2] = {
                {-1, -1}, /* 0 */
                { 2,  3}, /* 1 */
                { 1,  2}, /* 2 */
                { 1,  3}, /* 3 */
                { 0,  1}, /* 4 */
                {-1, -1}, /* 5 handled */
                { 0,  2}, /* 6 */
                { 0,  3}  /* 7 */
            };
            int m = (mask & 8) ? (15 ^ mask) : mask;
            pairs[0] = kLut[m][0];
            pairs[1] = kLut[m][1];
        }

        for (int p = 0; p < 4 && pairs[p] >= 0; p += 2) {
            const unsigned e0 = pairs[p], e1 = pairs[p+1];
            double x0, y0, x1, y1;
            const bool ok0 = implCrossing(*ea[e0], *eb[e0], x_min, y_max, dx_px, dy_px,
                                          evalFn, cache, sub, e0, &x0, &y0);
            const bool ok1 = implCrossing(*ea[e1], *eb[e1], x_min, y_max, dx_px, dy_px,
                                          evalFn, cache, sub, e1, &x1, &y1);
            if (ok0 && ok1)
                emitImplPlotSeg(bits, x0, y0, x1, y1, visible);
        }
        return;
    }

    /* Partial-NaN domain boundary cell: connect finite edge crossings / bisect to domain edge */
    double cx[4], cy[4];
    int ccnt = 0;
    for (int e = 0; e < 4; e++) {
        if (ea[e]->ok && eb[e]->ok &&
            evalImplEdgeCross(*ea[e], *eb[e], x_min, y_max, dx_px, dy_px,
                              evalFn, (e&1)!=0, &cx[ccnt], &cy[ccnt])) {
            ccnt++;
        }
    }
    if (ccnt >= 2) {
        emitImplPlotSeg(bits, cx[0], cy[0], cx[1], cy[1], visible);
        if (ccnt >= 4) {
            emitImplPlotSeg(bits, cx[2], cy[2], cx[3], cy[3], visible);
        }
    } else if (ccnt == 1) {
        for (int e = 0; e < 4; e++) {
            if (ea[e]->ok == eb[e]->ok) continue;
            const ImplSubCorner *g = ea[e]->ok ? ea[e] : eb[e];
            const ImplSubCorner *b = ea[e]->ok ? eb[e] : ea[e];
            double gpx = g->px, gpy = g->py, gv = g->v;
            double bpx = b->px, bpy = b->py;
            for (int k = 0; k < 5; k++) {
                double mpx = 0.5 * (gpx + bpx);
                double mpy = 0.5 * (gpy + bpy);
                double mv = 0.0;
                if (evalFn(x_min + mpx * dx_px, y_max - mpy * dy_px, &mv)) {
                    gpx = mpx; gpy = mpy; gv = mv;
                } else {
                    bpx = mpx; bpy = mpy;
                }
            }
            if (gv == 0.0 || (gv < 0.0) != (g->v < 0.0)) {
                emitImplPlotSeg(bits, cx[0], cy[0], gpx, gpy, visible);
                break;
            }
        }
    }
}

/* A separable grid retains the original RPN evaluation order. Never distribute
 * products or move constants across a subtraction. Off-grid probes (edge and
 * pole checks) always use the original program. Only the CAS worker owns this
 * scratch, and only for the lifetime of one rasterization. */
struct CalcAxisGrid {
    enum { NX = 64, NY = 24 };
    double xs[2 * NX + 1], ys[2 * NY + 1];
    uint8_t combine, tail;
    bool reversed, cancelled;
    double constant;

    static bool simpleBinary(uint8_t op) {
        return op == OP_ADD || op == OP_SUB || op == OP_MUL || op == OP_DIV;
    }

    static int dependencies(const uint8_t *ops, int n) {
        int axes = 0;
        for (int i = 0; i < n; ++i) {
            if (ops[i] == OP_VAR_X) axes |= 1;
            if (ops[i] == OP_VAR_Y) axes |= 2;
        }
        return axes;
    }

    // Locate the start of the right operand in a valid postfix expression.
    static int rightOperand(const uint8_t *ops, int end) {
        int needed = 1;
        while (end > 0 && needed) {
            uint8_t op = ops[--end];
            if (op >= OP_CONST && op <= OP_VAR_Y) --needed;
            else if (op >= OP_ADD && op <= OP_POW) ++needed;
        }
        return end;
    }

    static CALC_PLOT_OPT_O2 double apply(uint8_t op, double a, double b) {
        switch (op) {
        case OP_ADD: return a + b;
        case OP_SUB: return a - b;
        case OP_MUL: return a * b;
        case OP_DIV: return plotZero(b) ? NAN : a / b;
        default: return NAN;
        }
    }

    template<class EvalFn>
    inline CALC_PLOT_OPT_O2 bool sample(int ix, int iy, double *v, const EvalFn &fn) const {
        if (!combine) return fn(xs[ix], ys[iy], v);
        double value;
        if (combine == OP_VAR_X) value = xs[ix];
        else if (combine == OP_VAR_Y) value = ys[iy];
        else {
            value = reversed ? apply(combine, ys[iy], xs[ix]) : apply(combine, xs[ix], ys[iy]);
            if (tail) value = apply(tail, value, constant);
        }
        *v = value;
        return plotFinite(value);
    }

    bool splitAxes(const uint8_t *ops, const uint8_t *args, const double *consts, int n,
                   int &xStart, int &xLen, int &yStart, int &yLen) {
        tail = 0;
        reversed = false;
        const int axes = dependencies(ops, n);
        if (axes == 1) { combine = OP_VAR_X; yLen = 0; }
        else if (axes == 2) { combine = OP_VAR_Y; xLen = 0; }
        else {
            if (axes != 3 || n < 3) return false;
            // Also accept (u(x) OP v(y)) OP constant, e.g. x^2+y^2=1.
            if (n >= 5 && simpleBinary(ops[n-1]) && ops[n-2] == OP_CONST) {
                tail = ops[n-1];
                constant = consts[args[n-2]];
                n -= 2;
            }
            combine = ops[n-1];
            if (!simpleBinary(combine)) return false;
            const int split = rightOperand(ops, n-1);
            const int left = dependencies(ops, split);
            const int right = dependencies(ops+split, n-1-split);
            if (left == 1 && right == 2) {
                xLen = split; yStart = split; yLen = n-1-split;
            } else if (left == 2 && right == 1) {
                reversed = true;
                yLen = split; xStart = split; xLen = n-1-split;
            } else return false;
        }

        return true;
    }

    template<class AbortFn>
    void prepare(const uint8_t *ops, const uint8_t *args, const double *consts, int n, bool deg,
                 double xmin, double xmax, double ymin, double ymax, const AbortFn &abort) {
        int xStart = 0, xLen = n, yStart = 0, yLen = n;
        // Mixed expressions still share abscissas. Use the same arrays
        // for coordinates in that case, without a second stack grid.
        cancelled = false;
        if (!splitAxes(ops, args, consts, n, xStart, xLen, yStart, yLen)) combine = 0;
        for (int axis = 0; axis < 2; ++axis) {
            const int count = axis ? NY : NX;
            const int offset = axis ? yStart : xStart;
            const int len = axis ? yLen : xLen;
            if (combine && !len) continue;
            double *table = axis ? ys : xs;
            const double pixels = axis ? CALC_PLOT_IMPL_H-1 : CALC_PLOT_IMPL_W-1;
            const double cell = pixels / count;
            const double scale = (axis ? ymax-ymin : xmax-xmin) / pixels;
            for (int i = 0; i <= 2*count; ++i) {
                if (abort()) { cancelled = true; return; }
                // Match the streaming rasterizer's midpoint rounding exactly.
                const double p = (i/2)*cell;
                const double px = (i & 1) ? 0.5*(p + (i/2+1)*cell) : p;
                const double t = axis ? ymax - px*scale : xmin + px*scale;
                if (!combine) table[i] = t;
                else if (!evalRpnProgram(ops+offset, args+offset, consts, len, t, t, deg, table+i))
                    table[i] = NAN;
            }
        }
    }
};

/**
 * Adaptive 2-level Marching Squares implicit curve rasterizer (`F(x,y) = 0`) into 1-bit lcd bitmap.
 * Streams coarse rows in O(coarse_nx) stack space on CalcEval.
 */
// The sampler and cancellation source vary; the marching-squares algorithm
// does not. Bind only two tiny callbacks. noipa prevents the compiler from
// recreating whole specialized copies for each caller (including under LTO).
template<class E> static bool evalErased(const void *p,double x,double y,double *v){return (*static_cast<const E*>(p))(x,y,v);}
template<class A> static bool stopErased(const void *p){return (*static_cast<const A*>(p))();}
struct ImplSampleRef {
    const void *object;
    bool (*run)(const void *,double,double,double *);
    bool operator()(double x,double y,double *v)const{return run(object,x,y,v);}
};
struct ImplStopRef{
    const void *object; bool (*run)(const void *);
    bool operator()()const{return run(object);}
};
static __attribute__((noipa)) CALC_PLOT_ARM_O2 bool rasterCore(const ImplSampleRef &evalFn,const ImplStopRef &abortedFn,
                           double x_min,double x_max,double y_min,double y_max,
                           int coarse_nx,int coarse_ny,CalcPlotData *out,const CalcAxisGrid *grid,ImplCrossings *crossings) {
    static const int MAX_COARS_X = ImplCrossings::NX;
    if (out == NULL || coarse_nx < 8 || coarse_nx > MAX_COARS_X || coarse_ny < 4 ||
        (crossings && coarse_ny > 255) ||
        (grid && (coarse_nx != CalcAxisGrid::NX || coarse_ny != CalcAxisGrid::NY))) {
        return false;
    }

    out->valid = false;
    out->edge_count = 0;
    out->count = 0;
    out->x_min = x_min;
    out->x_max = x_max;
    out->y_min = y_min;
    out->y_max = y_max;
    out->is_implicit = true;
    out->aborted = false;
    out->err_msg[0] = '\0';

    if ((grid && grid->cancelled) || abortedFn()) { out->aborted = true; return false; }
    if (!out->ensureImplicitBits()) {
        strcpy(out->err_msg, "Out of memory");
        return false;
    }
    memset(out->implicit_bits, 0, CALC_PLOT_IMPL_BYTES);

    const double dx_px = (x_max - x_min) / (double)(CALC_PLOT_IMPL_W - 1);
    const double dy_px = (y_max - y_min) / (double)(CALC_PLOT_IMPL_H - 1);
    const double cell_w_px = (double)(CALC_PLOT_IMPL_W - 1) / (double)coarse_nx;
    const double cell_h_px = (double)(CALC_PLOT_IMPL_H - 1) / (double)coarse_ny;

    double row_v[MAX_COARS_X + 1] = {};
    uint8_t row_ok[MAX_COARS_X + 1];
    double row_mid_v[MAX_COARS_X] = {};
    uint8_t row_mid_state[MAX_COARS_X] = {}; /* 0=empty, 1=NaN, 2=ok */
    double px_tab[MAX_COARS_X + 1];
    double wx_tab[MAX_COARS_X + 1];
    for (int gx = 0; gx <= coarse_nx; gx++) {
        px_tab[gx] = (double)gx * cell_w_px;
        if (!grid) wx_tab[gx] = x_min + px_tab[gx] * dx_px;
    }

    const bool raw = !grid || !grid->combine;
    auto samplePoint = [&](int ix, int iy, double px, double py, ImplSubCorner *c) CALC_PLOT_OPT_O2 {
        c->px = px;
        c->py = py;
        c->v = NAN; // A failed evaluator may leave its output untouched.
        c->ok = grid ? grid->sample(ix, iy, &c->v, evalFn) : evalFn(x_min + px * dx_px, y_max - py * dy_px, &c->v);
    };

    for (int gx = 0; gx <= coarse_nx; gx++) {
        if (abortedFn()) { out->aborted = true; return false; }
        row_ok[gx] = grid ? grid->sample(2*gx, 0, &row_v[gx], evalFn)
                          : evalFn(wx_tab[gx], y_max, &row_v[gx]);
    }

    ImplVisible visible;

    for (int gy = 0; gy < coarse_ny; gy++) {
        double py0 = (double)gy * cell_h_px;
        double py1 = (double)(gy + 1) * cell_h_px;
        double pym = 0.5 * (py0 + py1);
        double wy1 = y_max - py1 * dy_px;

        if (abortedFn()) { out->aborted = true; return false; }
        double bl_v = 0.0;
        bool bl_ok = !raw ? grid->sample(0, 2*gy+2, &bl_v, evalFn) : evalFn(x_min, wy1, &bl_v);
        double right_mid_v = 0.0;
        uint8_t right_mid_state = 0U;

        for (int gx = 0; gx < coarse_nx; gx++) {
            if (abortedFn()) { out->aborted = true; return false; }
            double br_v = 0.0;
            bool br_ok = grid ? grid->sample(2*gx+2, 2*gy+2, &br_v, evalFn) : evalFn(wx_tab[gx + 1], wy1, &br_v);

            bool ok00 = (row_ok[gx] != 0U);
            bool ok10 = (row_ok[gx + 1] != 0U);
            bool ok11 = br_ok;
            bool ok01 = bl_ok;
            double v00 = row_v[gx];
            double v10 = row_v[gx + 1];
            double v11 = br_v;
            double v01 = bl_v;

            /* Stream single row buffer in-place for the next coarse row */
            row_v[gx] = bl_v;
            row_ok[gx] = bl_ok ? 1U : 0U;
            bl_v = br_v;
            bl_ok = br_ok;

            int fin = (ok00 ? 1 : 0) + (ok10 ? 1 : 0) + (ok11 ? 1 : 0) + (ok01 ? 1 : 0);
            if (fin == 0) {
                row_mid_state[gx] = 0U;
                right_mid_state = 0U;
                continue;
            }

            const bool active = fin < 4 || implNearContour(v00,v10,v11,v01);
            if (!active) {
                row_mid_state[gx] = 0U;
                right_mid_state = 0U;
                continue;
            }

            double px0 = px_tab[gx];
            double px1 = px_tab[gx + 1];
            double pxm = 0.5 * (px0 + px1);

            ImplSubCorner cc, ct, cb, cl, cr;
            samplePoint(2*gx+1, 2*gy+1, pxm, pym, &cc);
            if (row_mid_state[gx] != 0U) {
                ct.px = pxm; ct.py = py0;
                ct.ok = (row_mid_state[gx] == 2U);
                ct.v = row_mid_v[gx];
            } else {
                samplePoint(2*gx+1, 2*gy, pxm, py0, &ct);
            }
            samplePoint(2*gx+1, 2*gy+2, pxm, py1, &cb);
            {
                row_mid_v[gx] = cb.v;
                row_mid_state[gx] = cb.ok ? 2U : 1U;
            }
            if (right_mid_state != 0U) {
                cl.px = px0; cl.py = pym;
                cl.ok = (right_mid_state == 2U);
                cl.v = right_mid_v;
            } else {
                samplePoint(2*gx, 2*gy+1, px0, pym, &cl);
            }
            samplePoint(2*gx+2, 2*gy+1, px1, pym, &cr);
            {
                right_mid_v = cr.v;
                right_mid_state = cr.ok ? 2U : 1U;
            }

            ImplSubCorner c00 = { px0, py0, v00, ok00 };
            ImplSubCorner c10 = { px1, py0, v10, ok10 };
            ImplSubCorner c11 = { px1, py1, v11, ok11 };
            ImplSubCorner c01 = { px0, py1, v01, ok01 };

            if (crossings) crossings->enter(gx, gy);
            rasterizeImplSubCell(c00, ct, cc, cl, x_min, y_max, dx_px, dy_px,
                                 evalFn, out->implicit_bits, visible, crossings, 0);
            rasterizeImplSubCell(ct, c10, cr, cc, x_min, y_max, dx_px, dy_px,
                                 evalFn, out->implicit_bits, visible, crossings, 1);
            rasterizeImplSubCell(cc, cr, c11, cb, x_min, y_max, dx_px, dy_px,
                                 evalFn, out->implicit_bits, visible, crossings, 2);
            rasterizeImplSubCell(cl, cc, cb, c01, x_min, y_max, dx_px, dy_px,
                                 evalFn, out->implicit_bits, visible, crossings, 3);
            if (crossings) crossings->leave(gx, gy);
        }

        row_v[coarse_nx] = bl_v;
        row_ok[coarse_nx] = bl_ok ? 1U : 0U;
    }

    if (abortedFn()) { out->aborted = true; return false; }
    const bool any_plotted = visible.top < CALC_PLOT_IMPL_H;
    if (any_plotted) {
        double vis_ymin = y_max - visible.bottom*dy_px;
        double vis_ymax = y_max - visible.top*dy_px;
        if (vis_ymin > vis_ymax) {
            const double temp = vis_ymin;
            vis_ymin = vis_ymax;
            vis_ymax = temp;
        }
        double span = vis_ymax - vis_ymin;
        if (span < 1e-4) {
            double mid = 0.5 * (vis_ymin + vis_ymax);
            vis_ymin = mid - 1.5;
            vis_ymax = mid + 1.5;
        } else {
            double pad = 0.15 * span;
            vis_ymin -= pad;
            vis_ymax += pad;
        }
        out->y_min_auto = (float)vis_ymin;
        out->y_max_auto = (float)vis_ymax;
    } else {
        out->y_min_auto = (float)y_min;
        out->y_max_auto = (float)y_max;
    }
    out->valid = any_plotted;
    if (!any_plotted) {
        strncpy(out->err_msg, "No curve in view", sizeof(out->err_msg) - 1U);
    }
    return true;
}

template <typename EvalFn, typename AbortFn>
static bool rasterizeImplicitField(const EvalFn &evalFn, const AbortFn &abortedFn,
                                                   double x_min, double x_max,
                                                   double y_min, double y_max,
                                                   int coarse_nx, int coarse_ny,
                                                   CalcPlotData *out, const CalcAxisGrid *grid = NULL,
                                                   ImplCrossings *crossings = NULL) {
    ImplSampleRef e{&evalFn,evalErased<EvalFn>};
    ImplStopRef stop{&abortedFn,stopErased<AbortFn>};
    return rasterCore(e,stop,x_min,x_max,y_min,y_max,coarse_nx,coarse_ny,out,grid,crossings);
}
struct CalcRpnImplEvalFn {
    const uint8_t *ops;
    const uint8_t *args;
    const double *consts;
    int len;
    bool deg_mode;

    inline CALC_PLOT_OPT_O2 bool operator()(double x, double y, double *f_out) const {
        return evalRpnProgram(ops, args, consts, len, x, y, deg_mode, f_out);
    }
};

struct CalcNeverAbortFn {
    inline CALC_PLOT_OPT_O2 bool operator()() const {
        return false;
    }
};

template<class AbortFn>
static CALC_PLOT_ARM_O2 bool rasterizeRpnField(const CalcRpnImplEvalFn &eval, const AbortFn &abort,
                                               double xmin, double xmax, double ymin, double ymax,
                                               CalcPlotData *out) {
    CalcAxisGrid grid;
    grid.prepare(eval.ops, eval.args, eval.consts, eval.len, eval.deg_mode,
                 xmin, xmax, ymin, ymax, abort);
    ImplCrossings crossings;
    return rasterizeImplicitField(eval, abort, xmin, xmax, ymin, ymax,
                                  CalcAxisGrid::NX, CalcAxisGrid::NY, out,
                                  &grid, &crossings);
}
