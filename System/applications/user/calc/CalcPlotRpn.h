#pragma once

#include "CalcEngine.h"

#include <cmath>
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#ifndef M_E
#define M_E  2.71828182845904523536
#endif

#ifdef __arm__
#define CALC_PLOT_ARM_O2 __attribute__((noinline, target("arm"), optimize("O2")))
#define CALC_PLOT_OPT_O2 __attribute__((target("arm"), optimize("O2")))
#else
#define CALC_PLOT_ARM_O2
#define CALC_PLOT_OPT_O2
#endif

/* ============================================================================
 * Pure-C++ Double RPN Compiler, Equation Parser & 2D Implicit Rasterizer
 * ============================================================================ */

enum RpnOp : uint8_t {
    OP_CONST = 1,
    OP_VAR_X,
    OP_VAR_Y,
    OP_ADD,
    OP_SUB,
    OP_MUL,
    OP_DIV,
    OP_POW,
    OP_NEG,
    OP_SIN,
    OP_COS,
    OP_TAN,
    OP_ASIN,
    OP_ACOS,
    OP_ATAN,
    OP_SINH,
    OP_COSH,
    OP_TANH,
    OP_EXP,
    OP_LN,
    OP_LOG10,
    OP_SQRT,
    OP_ABS,
    OP_FLOOR,
    OP_CEIL,
    OP_SIGN
};

/** Recursive-descent compiler targeting stack-based RPN double bytecode. */
struct RpnCompiler {
    const char *p;
    uint8_t *out_op;
    double *out_val;
    int max_ops;
    int len;
    bool err;
    bool allow_y;
    int depth, stackSize;

    void skipWs() {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
            p++;
        }
    }

    bool emit(uint8_t op, double val = 0.0) {
        if (err || len >= max_ops) {
            err = true;
            return false;
        }
        if (op >= OP_CONST && op <= OP_VAR_Y) ++stackSize;
        else if (op >= OP_ADD && op <= OP_POW) --stackSize;
        if (stackSize < 1 || stackSize > 48) { err = true; return false; }
        out_op[len] = op;
        out_val[len] = val;
        len++;
        return true;
    }

    bool parseAll() {
        depth = stackSize = 0;
        skipWs();
        if (*p == '\0') {
            err = true;
            return false;
        }
        parseExpr();
        skipWs();
        if (*p != '\0') {
            err = true;
        }
        return !err && len > 0 && stackSize == 1;
    }

    void parseExpr() {
        parseTerm();
        while (!err) {
            skipWs();
            if (*p == '+') {
                p++;
                parseTerm();
                emit(OP_ADD);
            } else if (*p == '-') {
                p++;
                parseTerm();
                emit(OP_SUB);
            } else {
                break;
            }
        }
    }

    static bool startsImplicitMul(char c) {
        return (c == '(') || (c == '.') ||
               (c >= '0' && c <= '9') ||
               (c >= 'a' && c <= 'z') ||
               (c >= 'A' && c <= 'Z') ||
               (c == '_');
    }

    void parseTerm() {
        parseUnary();
        while (!err) {
            skipWs();
            if (*p == '*') {
                p++;
                parseUnary();
                emit(OP_MUL);
            } else if (*p == '/') {
                p++;
                parseUnary();
                emit(OP_DIV);
            } else if (startsImplicitMul(*p)) {
                /* Support implicit multiplication such as 2x, 2(x+1), x sin(x) */
                parseUnary();
                emit(OP_MUL);
            } else {
                break;
            }
        }
    }

    void parseUnary() {
        if (err || depth >= 48) { err = true; return; }
        ++depth;
        skipWs();
        if (*p == '+') {
            p++;
            parseUnary();
        } else if (*p == '-') {
            p++;
            parseUnary();
            emit(OP_NEG);
        } else {
            parsePower();
        }
        --depth;
    }

    void parsePower() {
        parsePrimary();
        skipWs();
        if (!err && (*p == '^' || (p[0] == '*' && p[1] == '*'))) {
            p += (*p == '^') ? 1 : 2;
            /* Right-associative power, allowing unary sign in exponent (e.g. 2^-x) */
            parseUnary();
            emit(OP_POW);
        }
    }

    static bool matchIdent(const char *id, size_t n, const char *lit) {
        size_t m = strlen(lit);
        if (n != m) return false;
        for (size_t i = 0; i < n; i++) {
            if (tolower((unsigned char)id[i]) != tolower((unsigned char)lit[i])) {
                return false;
            }
        }
        return true;
    }

    void parsePrimary() {
        skipWs();
        if (err) return;

        if (*p == '(') {
            p++;
            parseExpr();
            skipWs();
            if (*p != ')') {
                err = true;
                return;
            }
            p++;
            return;
        }

        if ((*p >= '0' && *p <= '9') || *p == '.') {
            char *endp = NULL;
            double v = strtod(p, &endp);
            if (endp == p || !std::isfinite(v)) {
                err = true;
                return;
            }
            p = endp;
            emit(OP_CONST, v);
            return;
        }

        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || *p == '_') {
            const char *start = p;
            while ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
                   (*p >= '0' && *p <= '9') || *p == '_') {
                p++;
            }
            size_t idlen = (size_t)(p - start);
            skipWs();

            if (*p == '(') {
                uint8_t fn = 0;
                if (matchIdent(start, idlen, "sin")) fn = OP_SIN;
                else if (matchIdent(start, idlen, "cos")) fn = OP_COS;
                else if (matchIdent(start, idlen, "tan")) fn = OP_TAN;
                else if (matchIdent(start, idlen, "asin") || matchIdent(start, idlen, "arcsin")) fn = OP_ASIN;
                else if (matchIdent(start, idlen, "acos") || matchIdent(start, idlen, "arccos")) fn = OP_ACOS;
                else if (matchIdent(start, idlen, "atan") || matchIdent(start, idlen, "arctan")) fn = OP_ATAN;
                else if (matchIdent(start, idlen, "sinh")) fn = OP_SINH;
                else if (matchIdent(start, idlen, "cosh")) fn = OP_COSH;
                else if (matchIdent(start, idlen, "tanh")) fn = OP_TANH;
                else if (matchIdent(start, idlen, "exp")) fn = OP_EXP;
                else if (matchIdent(start, idlen, "ln") || matchIdent(start, idlen, "log")) fn = OP_LN;
                else if (matchIdent(start, idlen, "log10")) fn = OP_LOG10;
                else if (matchIdent(start, idlen, "sqrt")) fn = OP_SQRT;
                else if (matchIdent(start, idlen, "abs") || matchIdent(start, idlen, "fabs")) fn = OP_ABS;
                else if (matchIdent(start, idlen, "floor")) fn = OP_FLOOR;
                else if (matchIdent(start, idlen, "ceil")) fn = OP_CEIL;
                else if (matchIdent(start, idlen, "sign")) fn = OP_SIGN;
                else {
                    err = true;
                    return;
                }

                p++; /* consume '(' */
                parseExpr();
                skipWs();
                if (*p != ')') {
                    err = true;
                    return;
                }
                p++; /* consume ')' */
                emit(fn);
                return;
            }

            if (matchIdent(start, idlen, "x")) {
                emit(OP_VAR_X);
                return;
            }
            if (allow_y && matchIdent(start, idlen, "y")) {
                emit(OP_VAR_Y);
                return;
            }
            if (matchIdent(start, idlen, "pi")) {
                emit(OP_CONST, M_PI);
                return;
            }
            if (matchIdent(start, idlen, "e")) {
                emit(OP_CONST, M_E);
                return;
            }

            err = true;
            return;
        }

        err = true;
    }
};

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

static CALC_PLOT_ARM_O2 bool
evalRpnProgram(const uint8_t *ops, const double *vals, int len,
               double x, double y, bool deg_mode, double *out_val) {
    double stk[48];
    int sp = 0;
    const double d2r = M_PI / 180.0;
    const double r2d = 180.0 / M_PI;

    for (int i = 0; i < len; i++) {
        uint8_t op = ops[i];
        switch (op) {
        case OP_CONST:
            if (sp >= 48) return false;
            stk[sp++] = vals[i];
            break;
        case OP_VAR_X:
            if (sp >= 48) return false;
            stk[sp++] = x;
            break;
        case OP_VAR_Y:
            if (sp >= 48) return false;
            stk[sp++] = y;
            break;
        case OP_ADD:
            if (sp < 2) return false;
            stk[sp - 2] = stk[sp - 2] + stk[sp - 1];
            sp--;
            break;
        case OP_SUB:
            if (sp < 2) return false;
            stk[sp - 2] = stk[sp - 2] - stk[sp - 1];
            sp--;
            break;
        case OP_MUL:
            if (sp < 2) return false;
            stk[sp - 2] = stk[sp - 2] * stk[sp - 1];
            sp--;
            break;
        case OP_DIV:
            if (sp < 2) return false;
            if (stk[sp - 1] == 0.0) return false;
            stk[sp - 2] = stk[sp - 2] / stk[sp - 1];
            sp--;
            break;
        case OP_POW: {
            if (sp < 2) return false;
            double base = stk[sp - 2];
            double expo = stk[sp - 1];
            double r;
            if (expo == 2.0) {
                r = base * base;
            } else if (expo == 3.0) {
                r = base * base * base;
            } else if (expo == 0.5 && base >= 0.0) {
                r = sqrt(base);
            } else if (expo == -1.0) {
                if (base == 0.0) return false;
                r = 1.0 / base;
            } else if (expo >= -8.0 && expo <= 8.0 && floor(expo) == expo) {
                int ie = (int)expo;
                int ae = (ie < 0) ? -ie : ie;
                double acc = 1.0, b = base;
                while (ae > 0) {
                    if (ae & 1) acc *= b;
                    b *= b;
                    ae >>= 1;
                }
                if (ie < 0) {
                    if (acc == 0.0) return false;
                    r = 1.0 / acc;
                } else {
                    r = acc;
                }
            } else {
                r = pow(base, expo);
            }
            if (!std::isfinite(r)) return false;
            stk[sp - 2] = r;
            sp--;
            break;
        }
        case OP_NEG:
            if (sp < 1) return false;
            stk[sp - 1] = -stk[sp - 1];
            break;
        case OP_SIN:
            if (sp < 1) return false;
            stk[sp - 1] = sin(deg_mode ? (stk[sp - 1] * d2r) : stk[sp - 1]);
            break;
        case OP_COS:
            if (sp < 1) return false;
            stk[sp - 1] = cos(deg_mode ? (stk[sp - 1] * d2r) : stk[sp - 1]);
            break;
        case OP_TAN: {
            if (sp < 1) return false;
            double a = deg_mode ? (stk[sp - 1] * d2r) : stk[sp - 1];
            double c = cos(a);
            if (fabs(c) < 1e-12) return false;
            stk[sp - 1] = sin(a) / c;
            break;
        }
        case OP_ASIN: {
            if (sp < 1) return false;
            if (stk[sp - 1] < -1.0 || stk[sp - 1] > 1.0) return false;
            double r = asin(stk[sp - 1]);
            stk[sp - 1] = deg_mode ? (r * r2d) : r;
            break;
        }
        case OP_ACOS: {
            if (sp < 1) return false;
            if (stk[sp - 1] < -1.0 || stk[sp - 1] > 1.0) return false;
            double r = acos(stk[sp - 1]);
            stk[sp - 1] = deg_mode ? (r * r2d) : r;
            break;
        }
        case OP_ATAN: {
            if (sp < 1) return false;
            double r = atan(stk[sp - 1]);
            stk[sp - 1] = deg_mode ? (r * r2d) : r;
            break;
        }
        case OP_SINH:
            if (sp < 1) return false;
            stk[sp - 1] = sinh(stk[sp - 1]);
            break;
        case OP_COSH:
            if (sp < 1) return false;
            stk[sp - 1] = cosh(stk[sp - 1]);
            break;
        case OP_TANH:
            if (sp < 1) return false;
            stk[sp - 1] = tanh(stk[sp - 1]);
            break;
        case OP_EXP:
            if (sp < 1) return false;
            stk[sp - 1] = exp(stk[sp - 1]);
            break;
        case OP_LN:
            if (sp < 1 || stk[sp - 1] <= 0.0) return false;
            stk[sp - 1] = log(stk[sp - 1]);
            break;
        case OP_LOG10:
            if (sp < 1 || stk[sp - 1] <= 0.0) return false;
            stk[sp - 1] = log10(stk[sp - 1]);
            break;
        case OP_SQRT:
            if (sp < 1 || stk[sp - 1] < 0.0) return false;
            stk[sp - 1] = sqrt(stk[sp - 1]);
            break;
        case OP_ABS:
            if (sp < 1) return false;
            stk[sp - 1] = fabs(stk[sp - 1]);
            break;
        case OP_FLOOR:
            if (sp < 1) return false;
            stk[sp - 1] = floor(stk[sp - 1]);
            break;
        case OP_CEIL:
            if (sp < 1) return false;
            stk[sp - 1] = ceil(stk[sp - 1]);
            break;
        case OP_SIGN:
            if (sp < 1) return false;
            stk[sp - 1] = (stk[sp - 1] > 0.0) ? 1.0 : ((stk[sp - 1] < 0.0) ? -1.0 : 0.0);
            break;
        default:
            return false;
        }
    }

    if (sp != 1 || !std::isfinite(stk[0])) {
        return false;
    }
    *out_val = stk[0];
    return true;
}

static CALC_PLOT_OPT_O2 void
refineRpnPlotEdges(const uint8_t *ops, const double *vals, int len,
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
        (void)evalRpnProgram(ops, vals, len, x_good, 0.0, deg_mode, &y_start);

        double x_start = x_good;
        double y_good  = y_start;
        double step_dy = 0.0;

        for (int k = 0; k < 14; k++) {
            double xm = 0.5 * (x_good + x_bad);
            double ym = 0.0;
            if (evalRpnProgram(ops, vals, len, xm, 0.0, deg_mode, &ym) && fabs(ym) < 1e30) {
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
                if (evalRpnProgram(ops, vals, len, xm, 0.0, deg_mode, &ym) && fabs(ym) < 1e4) {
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
    return (v >= 0.0) ? (int)(v + 0.5) : (int)(v - 0.5);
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
                                               const EvalFn &evalFn,
                                               double *cx_out, double *cy_out) {
    if (!a.ok || !b.ok) return false;
    if (a.v == 0.0) { *cx_out = a.px; *cy_out = a.py; return true; }
    if (b.v == 0.0) { *cx_out = b.px; *cy_out = b.py; return true; }
    if ((a.v < 0.0) == (b.v < 0.0)) return false;

    double mpx = 0.5 * (a.px + b.px);
    double mpy = 0.5 * (a.py + b.py);
    double fm = 0.0;
    if (!evalFn(x_min + mpx * dx_px, y_max - mpy * dy_px, &fm)) {
        return false;
    }

    if (fm == 0.0) {
        *cx_out = mpx;
        *cy_out = mpy;
        return true;
    }

    double afa = fabs(a.v);
    double afb = fabs(b.v);
    double afm = fabs(fm);
    if ((fm * a.v > 0.0 && afm > 1.6 * afa && fabs(a.v - b.v) > 1e-6) ||
        (fm * b.v > 0.0 && afm > 1.6 * afb && fabs(a.v - b.v) > 1e-6)) {
        return false; /* Pole / vertical asymptote jump rejected */
    }

    double p0x, p0y, v0, p1x, p1y, v1;
    if ((a.v < 0.0) != (fm < 0.0)) {
        p0x = a.px; p0y = a.py; v0 = a.v;
        p1x = mpx;  p1y = mpy;  v1 = fm;
    } else {
        p0x = mpx;  p0y = mpy;  v0 = fm;
        p1x = b.px; p1y = b.py; v1 = b.v;
    }

    double denom = v0 - v1;
    double t = (!std::isfinite(denom) || denom == 0.0) ? 0.5 : (v0 / denom);
    if (!std::isfinite(t) || t < 0.0 || t > 1.0) t = 0.5;
    *cx_out = p0x + t * (p1x - p0x);
    *cy_out = p0y + t * (p1y - p0y);
    return true;
}

static inline CALC_PLOT_OPT_O2 void recordImplVisY(double py, double y_max, double dy_px,
                                                   bool *any_plotted, double *vis_ymin, double *vis_ymax) {
    double yw = y_max - py * dy_px;
    if (!*any_plotted) {
        *any_plotted = true;
        *vis_ymin = yw;
        *vis_ymax = yw;
    } else {
        if (yw < *vis_ymin) *vis_ymin = yw;
        if (yw > *vis_ymax) *vis_ymax = yw;
    }
}

static inline CALC_PLOT_OPT_O2 void emitImplPlotSeg(uint8_t *bits, double x0, double y0, double x1, double y1,
                                                    double y_max, double dy_px,
                                                    bool *any_plotted, double *vis_ymin, double *vis_ymax) {
    plotDrawImplSeg(bits, x0, y0, x1, y1);
    recordImplVisY(y0, y_max, dy_px, any_plotted, vis_ymin, vis_ymax);
    recordImplVisY(y1, y_max, dy_px, any_plotted, vis_ymin, vis_ymax);
}

template <typename EvalFn>
static CALC_PLOT_OPT_O2 void rasterizeImplSubCell(const ImplSubCorner &c00, const ImplSubCorner &c10,
                                                  const ImplSubCorner &c11, const ImplSubCorner &c01,
                                                  double x_min, double y_max, double dx_px, double dy_px,
                                                  const EvalFn &evalFn, uint8_t *bits,
                                                  bool *any_plotted, double *vis_ymin, double *vis_ymax) {
    const ImplSubCorner *ea[4] = { &c00, &c10, &c01, &c00 };
    const ImplSubCorner *eb[4] = { &c10, &c11, &c11, &c01 };

    if (c00.ok && c10.ok && c11.ok && c01.ok) {
        if ((c00.v > 0 && c10.v > 0 && c11.v > 0 && c01.v > 0) ||
            (c00.v < 0 && c10.v < 0 && c11.v < 0 && c01.v < 0)) return;
        bool all_zero = (c00.v == 0.0 && c10.v == 0.0 && c11.v == 0.0 && c01.v == 0.0);
        if (!all_zero) {
            for (int e = 0; e < 4; e++) {
                if (ea[e]->v == 0.0 && eb[e]->v == 0.0) {
                    emitImplPlotSeg(bits, ea[e]->px, ea[e]->py, eb[e]->px, eb[e]->py,
                                    y_max, dy_px, any_plotted, vis_ymin, vis_ymax);
                }
            }
            const ImplSubCorner *corners[4] = { &c00, &c10, &c11, &c01 };
            for (int k = 0; k < 4; k++) {
                if (corners[k]->v == 0.0) {
                    calcPlotImplSetBit(bits, implRoundPx(corners[k]->px), implRoundPx(corners[k]->py));
                    recordImplVisY(corners[k]->py, y_max, dy_px, any_plotted, vis_ymin, vis_ymax);
                }
            }
        }

        int mask = ((c00.v >= 0.0) ? 8 : 0) | ((c10.v >= 0.0) ? 4 : 0) |
                   ((c11.v >= 0.0) ? 2 : 0) | ((c01.v >= 0.0) ? 1 : 0);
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

        double ex[4], ey[4];
        bool evalid[4] = { false, false, false, false };
        for (int p = 0; p < 4 && pairs[p] >= 0; p += 2) {
            int e0 = pairs[p];
            int e1 = pairs[p + 1];
            if (!evalid[e0]) {
                evalid[e0] = evalImplEdgeCross(*ea[e0], *eb[e0], x_min, y_max, dx_px, dy_px,
                                               evalFn, &ex[e0], &ey[e0]);
            }
            if (!evalid[e1]) {
                evalid[e1] = evalImplEdgeCross(*ea[e1], *eb[e1], x_min, y_max, dx_px, dy_px,
                                               evalFn, &ex[e1], &ey[e1]);
            }
            if (evalid[e0] && evalid[e1]) {
                emitImplPlotSeg(bits, ex[e0], ey[e0], ex[e1], ey[e1],
                                y_max, dy_px, any_plotted, vis_ymin, vis_ymax);
            }
        }
        return;
    }

    /* Partial-NaN domain boundary cell: connect finite edge crossings / bisect to domain edge */
    double cx[4], cy[4];
    int ccnt = 0;
    for (int e = 0; e < 4; e++) {
        if (ea[e]->ok && eb[e]->ok &&
            evalImplEdgeCross(*ea[e], *eb[e], x_min, y_max, dx_px, dy_px,
                              evalFn, &cx[ccnt], &cy[ccnt])) {
            ccnt++;
        }
    }
    if (ccnt >= 2) {
        emitImplPlotSeg(bits, cx[0], cy[0], cx[1], cy[1],
                        y_max, dy_px, any_plotted, vis_ymin, vis_ymax);
        if (ccnt >= 4) {
            emitImplPlotSeg(bits, cx[2], cy[2], cx[3], cy[3],
                            y_max, dy_px, any_plotted, vis_ymin, vis_ymax);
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
                emitImplPlotSeg(bits, cx[0], cy[0], gpx, gpy,
                                y_max, dy_px, any_plotted, vis_ymin, vis_ymax);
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
    bool reversed;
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
        case OP_DIV: return b == 0.0 ? NAN : a / b;
        default: return NAN;
        }
    }

    inline CALC_PLOT_OPT_O2 bool sample(int ix, int iy, double *v) const {
        double value;
        if (combine == OP_VAR_X) value = xs[ix];
        else if (combine == OP_VAR_Y) value = ys[iy];
        else {
            value = reversed ? apply(combine, ys[iy], xs[ix]) : apply(combine, xs[ix], ys[iy]);
            if (tail) value = apply(tail, value, constant);
        }
        *v = value;
        return std::isfinite(value);
    }

    template<class AbortFn>
    bool prepare(const uint8_t *ops, const double *vals, int n, bool deg,
                 double xmin, double xmax, double ymin, double ymax, const AbortFn &abort) {
        int xStart = 0, xLen = n, yStart = 0, yLen = n;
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
                constant = vals[n-2];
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

        for (int axis = 0; axis < 2; ++axis) {
            const int count = axis ? NY : NX;
            const int offset = axis ? yStart : xStart;
            const int len = axis ? yLen : xLen;
            if (!len) continue;
            double *table = axis ? ys : xs;
            const double pixels = axis ? CALC_PLOT_IMPL_H-1 : CALC_PLOT_IMPL_W-1;
            const double cell = pixels / count;
            const double scale = (axis ? ymax-ymin : xmax-xmin) / pixels;
            for (int i = 0; i <= 2*count; ++i) {
                if (abort()) return false;
                // Match the streaming rasterizer's midpoint rounding exactly.
                const double p = (i/2)*cell;
                const double px = (i & 1) ? 0.5*(p + (i/2+1)*cell) : p;
                const double t = axis ? ymax - px*scale : xmin + px*scale;
                if (!evalRpnProgram(ops+offset, vals+offset, len, t, t, deg, table+i))
                    table[i] = NAN;
            }
        }
        return true;
    }
};

/**
 * Adaptive 2-level Marching Squares implicit curve rasterizer (`F(x,y) = 0`) into 1-bit lcd bitmap.
 * Streams coarse rows in O(coarse_nx) stack space on CalcEval.
 */
template <typename EvalFn, typename AbortFn>
static CALC_PLOT_ARM_O2 bool rasterizeImplicitField(const EvalFn &evalFn, const AbortFn &abortedFn,
                                                   double x_min, double x_max,
                                                   double y_min, double y_max,
                                                   int coarse_nx, int coarse_ny,
                                                   CalcPlotData *out, const CalcAxisGrid *grid = NULL) {
    static const int MAX_COARS_X = 64;
    if (out == NULL || coarse_nx < 8 || coarse_nx > MAX_COARS_X || coarse_ny < 4 ||
        (grid && (coarse_nx != CalcAxisGrid::NX || coarse_ny != CalcAxisGrid::NY))) {
        return false;
    }

    out->valid = false;
    out->implicit_bits[0] = 0; // activate the bitmap member of the union
    memset(out->implicit_bits, 0, sizeof(out->implicit_bits));
    out->edge_count = 0;
    out->count = 0;
    out->x_min = x_min;
    out->x_max = x_max;
    out->y_min = y_min;
    out->y_max = y_max;
    out->is_implicit = true;
    out->aborted = false;
    out->err_msg[0] = '\0';

    const double dx_px = (x_max - x_min) / (double)(CALC_PLOT_IMPL_W - 1);
    const double dy_px = (y_max - y_min) / (double)(CALC_PLOT_IMPL_H - 1);
    const double cell_w_px = (double)(CALC_PLOT_IMPL_W - 1) / (double)coarse_nx;
    const double cell_h_px = (double)(CALC_PLOT_IMPL_H - 1) / (double)coarse_ny;

    double row_v[MAX_COARS_X + 1] = {};
    uint8_t row_ok[MAX_COARS_X + 1];

    auto samplePoint = [&](int ix, int iy, double px, double py, ImplSubCorner *c) CALC_PLOT_OPT_O2 {
        c->px = px;
        c->py = py;
        c->ok = grid ? grid->sample(ix, iy, &c->v) : evalFn(x_min + px * dx_px, y_max - py * dy_px, &c->v);
    };

    for (int gx = 0; gx <= coarse_nx; gx++) {
        if (abortedFn()) { out->aborted = true; return false; }
        double px = (double)gx * cell_w_px;
        row_ok[gx] = grid ? grid->sample(2*gx, 0, &row_v[gx])
                          : evalFn(x_min + px * dx_px, y_max, &row_v[gx]);
    }

    bool any_plotted = false;
    double vis_ymin = 0.0, vis_ymax = 0.0;

    for (int gy = 0; gy < coarse_ny; gy++) {
        double py0 = (double)gy * cell_h_px;
        double py1 = (double)(gy + 1) * cell_h_px;
        double pym = 0.5 * (py0 + py1);

        if (abortedFn()) { out->aborted = true; return false; }
        double bl_v = 0.0;
        bool bl_ok = grid ? grid->sample(0, 2*gy+2, &bl_v) : evalFn(x_min, y_max - py1 * dy_px, &bl_v);

        for (int gx = 0; gx < coarse_nx; gx++) {
            if (abortedFn()) { out->aborted = true; return false; }
            double px1 = (double)(gx + 1) * cell_w_px;
            double br_v = 0.0;
            bool br_ok = grid ? grid->sample(2*gx+2, 2*gy+2, &br_v) : evalFn(x_min + px1 * dx_px, y_max - py1 * dy_px, &br_v);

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
            if (fin == 0) continue;

            bool active = (fin < 4);
            if (!active) {
                double cmin = v00, cmax = v00;
                if (v10 < cmin) cmin = v10; else if (v10 > cmax) cmax = v10;
                if (v11 < cmin) cmin = v11; else if (v11 > cmax) cmax = v11;
                if (v01 < cmin) cmin = v01; else if (v01 > cmax) cmax = v01;
                if (cmin <= 0.0 && cmax >= 0.0) {
                    active = true;
                } else {
                    double min_abs = (cmin > 0.0) ? cmin : -cmax;
                    if (min_abs < 0.75 * (cmax - cmin)) active = true;
                }
            }
            if (!active) continue;

            double px0 = (double)gx * cell_w_px;
            double pxm = 0.5 * (px0 + px1);

            ImplSubCorner cc, ct, cb, cl, cr;
            samplePoint(2*gx+1, 2*gy+1, pxm, pym, &cc);
            samplePoint(2*gx+1, 2*gy, pxm, py0, &ct);
            samplePoint(2*gx+1, 2*gy+2, pxm, py1, &cb);
            samplePoint(2*gx, 2*gy+1, px0, pym, &cl);
            samplePoint(2*gx+2, 2*gy+1, px1, pym, &cr);

            ImplSubCorner c00 = { px0, py0, v00, ok00 };
            ImplSubCorner c10 = { px1, py0, v10, ok10 };
            ImplSubCorner c11 = { px1, py1, v11, ok11 };
            ImplSubCorner c01 = { px0, py1, v01, ok01 };

            rasterizeImplSubCell(c00, ct, cc, cl, x_min, y_max, dx_px, dy_px,
                                 evalFn, out->implicit_bits, &any_plotted, &vis_ymin, &vis_ymax);
            rasterizeImplSubCell(ct, c10, cr, cc, x_min, y_max, dx_px, dy_px,
                                 evalFn, out->implicit_bits, &any_plotted, &vis_ymin, &vis_ymax);
            rasterizeImplSubCell(cc, cr, c11, cb, x_min, y_max, dx_px, dy_px,
                                 evalFn, out->implicit_bits, &any_plotted, &vis_ymin, &vis_ymax);
            rasterizeImplSubCell(cl, cc, cb, c01, x_min, y_max, dx_px, dy_px,
                                 evalFn, out->implicit_bits, &any_plotted, &vis_ymin, &vis_ymax);
        }

        row_v[coarse_nx] = bl_v;
        row_ok[coarse_nx] = bl_ok ? 1U : 0U;
    }

    if (any_plotted) {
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

struct CalcRpnImplEvalFn {
    const uint8_t *ops;
    const double *vals;
    int len;
    bool deg_mode;

    inline CALC_PLOT_OPT_O2 bool operator()(double x, double y, double *f_out) const {
        return evalRpnProgram(ops, vals, len, x, y, deg_mode, f_out);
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
    const bool separable = grid.prepare(eval.ops, eval.vals, eval.len, eval.deg_mode,
                                        xmin, xmax, ymin, ymax, abort);
    return rasterizeImplicitField(eval, abort, xmin, xmax, ymin, ymax,
                                  CalcAxisGrid::NX, CalcAxisGrid::NY, out, separable ? &grid : NULL);
}
