#pragma once

#include "CalcEngine.h"
#include "../../../utils/DegreeAngle.h"

#include <cmath>
#include <limits>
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
    OP_SIGN,
    OP_SQUARE,
    OP_CUBE
};

/** Recursive-descent compiler targeting stack-based RPN double bytecode. */
struct RpnCompiler {
    const char *p;
    uint8_t *out_op;
    uint8_t *out_arg;
    double *out_consts;
    int max_ops;
    int max_consts;
    int len;
    int const_cnt;
    bool err;
    bool allow_y;
    bool saw_x;
    int depth, stackSize;

    void skipWs() {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
            p++;
        }
    }

    bool emit(uint8_t op, uint8_t arg = 0) {
        if (err || len >= max_ops) {
            err = true;
            return false;
        }
        if (op == OP_VAR_X) saw_x = true;
        if (op >= OP_CONST && op <= OP_VAR_Y) ++stackSize;
        else if (op >= OP_ADD && op <= OP_POW) --stackSize;
        if (stackSize < 1 || stackSize > 48) { err = true; return false; }
        out_op[len] = op;
        out_arg[len] = arg;
        len++;
        return true;
    }

    bool emitConst(double val) {
        if (err || out_consts == NULL) {
            err = true;
            return false;
        }
        for (int i = 0; i < const_cnt; i++) {
            if (memcmp(&out_consts[i], &val, sizeof(double)) == 0) {
                return emit(OP_CONST, (uint8_t)i);
            }
        }
        if (const_cnt >= max_consts || const_cnt >= 256) {
            err = true;
            return false;
        }
        int idx = const_cnt++;
        out_consts[idx] = val;
        return emit(OP_CONST, (uint8_t)idx);
    }

    // The independent surface editor runs on the smaller UI stack.
    // Let that caller reserve recursion headroom without changing 2D limits.
    bool parseAll(int budget = 32) {
        if (budget < 1 || budget > 32) return false;
        depth = 32 - budget;
        stackSize = 0;
        const_cnt = 0;
        saw_x = false;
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
        if (err || depth >= 32) { err = true; return; }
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
            const int exponent = len;
            parseUnary();
            // Fold only a whole literal exponent. A nested power or
            // unary minus must retain right-associative evaluation.
            if (!err && len == exponent + 1 && out_op[exponent] == OP_CONST) {
                const double c = out_consts[out_arg[exponent]];
                if (c == 2.0 || c == 3.0) {
                    out_op[exponent] = c == 2.0 ? OP_SQUARE : OP_CUBE;
                    --stackSize;
                    return;
                }
            }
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
            if (depth >= 32) { err = true; return; }
            ++depth;
            p++;
            parseExpr();
            --depth;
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
            // Do not reinterpret a broken decimal such as 1.2.3 as 1.2 * .3.
            if (endp == p || *endp == '.' || !std::isfinite(v)) {
                err = true;
                return;
            }
            if (v == 0.0) {
                // Reject an underflowed mantissa; 0e-999 is still zero.
                for (const char *q=p; q<endp && *q!='e' && *q!='E'; ++q) {
                    if (*q>='1' && *q<='9') { err=true; return; }
                }
            }
            p = endp;
            emitConst(v);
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

                if (depth >= 32) { err = true; return; }
                ++depth;
                p++; /* consume '(' */
                parseExpr();
                --depth;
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
                emitConst(M_PI);
                return;
            }
            if (matchIdent(start, idlen, "e")) {
                emitConst(M_E);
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

// ARM926 soft-float implements each comparison/classification as a helper
// call. Inspect IEC 60559 bits with memcpy (no aliasing or alignment tricks).
// Keep both signs of zero on the contour; an invalid sample remains a hole.
static inline CALC_PLOT_OPT_O2 uint64_t plotDoubleBits(double d) {
    static_assert(sizeof(d) == sizeof(uint64_t) && std::numeric_limits<double>::is_iec559,
                  "binary64 required");
    uint64_t bits;
    memcpy(&bits, &d, sizeof(bits));
    return bits;
}

static inline CALC_PLOT_OPT_O2 bool plotFinite(double d) {
    return (plotDoubleBits(d) >> 52 & 0x7ffU) != 0x7ffU;
}

static inline CALC_PLOT_OPT_O2 bool plotZero(double d) {
    return (plotDoubleBits(d) << 1) == 0;
}

static inline CALC_PLOT_OPT_O2 bool plotNegative(double d) {
    return (plotDoubleBits(d) >> 63) != 0;
}

// This is precisely min_abs < .75*(max-min) for a constant-sign,
// all-finite coarse cell. Equal normal exponents imply a ratio below 2;
// a gap >=3 implies a ratio above 4. Keep the original expression near
// the decision boundary and throughout the subnormal range.
static inline CALC_PLOT_OPT_O2 bool implNearContour(double a, double b, double c, double d) {
    uint64_t aa = plotDoubleBits(a), bb = plotDoubleBits(b);
    uint64_t cc = plotDoubleBits(c), dd = plotDoubleBits(d);
    if (((aa ^ bb) | (aa ^ cc) | (aa ^ dd)) >> 63) return true;
    const uint64_t magnitude = UINT64_MAX >> 1;
    aa &= magnitude; bb &= magnitude; cc &= magnitude; dd &= magnitude;
    const uint64_t mn1 = aa<bb ? aa : bb, mn2 = cc<dd ? cc : dd;
    const uint64_t low = mn1<mn2 ? mn1 : mn2;
    if (!low) return true;
    const uint64_t mx1 = aa>bb ? aa : bb, mx2 = cc>dd ? cc : dd;
    const uint64_t high = mx1>mx2 ? mx1 : mx2;
    const unsigned exponent = low >> 52, top = high >> 52;
    if (exponent) {
        if (top == exponent) return false;
        if (top >= exponent+3) return true;
    }
    double closest, farthest;
    memcpy(&closest, &low, sizeof(closest));
    memcpy(&farthest, &high, sizeof(farthest));
    return closest < .75*(farthest-closest);
}

// Reduce in degrees before multiplying by the inexact radian constant. This
// preserves quarter turns and the signed distance from a nearby tangent pole,
// even when the original binary64 input is too large to retain radians.
inline CALC_PLOT_ARM_O2 bool degreeTrigReduced(uint8_t op,double x,double &value) {
    const auto q=hp39_degree::reduce(x);
    if (op==OP_TAN) return hp39_degree::tangent(q,value);
    const double rad=hp39_degree::radians(q.acute);
    value=((op==OP_COS)!=q.complementary) ? cos(rad) : sin(rad);
    if (op==OP_COS ? q.negativeCos : q.negativeSin) value=-value;
    return true;
}

// Below 45 degrees no reduction or complement is needed. Compare
// magnitude bits once; avoid four software floating-point comparisons
// for each ordinary in-view sample. 45 itself uses the exact tan case.
static inline CALC_PLOT_OPT_O2 __attribute__((always_inline)) bool
degreeTrig(uint8_t op,double x,double &value) {
    if ((uint32_t(plotDoubleBits(x)>>32)&0x7fffffffu)>=0x40468000u)
        return degreeTrigReduced(op,x,value);
    const double rad=x*(M_PI/180.);
    value=op==OP_SIN ? sin(rad) : op==OP_COS ? cos(rad) : tan(rad);
    return true;
}

// The regular graph evaluator and root-zero audit share the same bytecode.
// No per-instruction audit branch is compiled into the regular evaluator.
template<bool audit_zero>
static inline CALC_PLOT_OPT_O2 __attribute__((always_inline)) bool
evalRpnBody(const uint8_t *ops, const uint8_t *args, const double *consts, int len,
            double x, double y, bool deg_mode, double *out_val) {
    double stk[48];
    int sp = 0;
    const double r2d = 180.0 / M_PI;

    for (int i = 0; i < len; i++) {
        uint8_t op = ops[i];
        const double top = audit_zero && sp >= 1 ? stk[sp-1] : 0;
        const double lhs = audit_zero && sp >= 2 ? stk[sp-2] : 0;
        switch (op) {
        case OP_CONST:
            if (sp >= 48) return false;
            stk[sp++] = consts[args[i]];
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
            if (plotZero(stk[sp - 1])) return false;
            stk[sp - 2] = stk[sp - 2] / stk[sp - 1];
            sp--;
            break;
        case OP_POW: {
            if (sp < 2) return false;
            double base = stk[sp - 2];
            double expo = stk[sp - 1];
            double r;
            if (base == 0.0 && expo <= 0.0) return false;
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
                // Invert first: (1e155)^-2 is representable even though its square overflows.
                double acc = 1.0, b = ie < 0 ? 1.0 / base : base;
                while (ae > 0) {
                    if (ae & 1) acc *= b;
                    b *= b;
                    ae >>= 1;
                }
                r = acc;
            } else {
                r = pow(base, expo);
            }
            stk[sp - 2] = r;
            sp--;
            break;
        }
        case OP_SQUARE:
            if (sp < 1) return false;
            stk[sp - 1] *= stk[sp - 1];
            break;
        case OP_CUBE: {
            if (sp < 1) return false;
            const double base = stk[sp - 1];
            stk[sp - 1] = base * base * base;
            break;
        }
        case OP_NEG:
            if (sp < 1) return false;
            stk[sp - 1] = -stk[sp - 1];
            break;
        case OP_SIN:
        case OP_COS:
        case OP_TAN: {
            if (sp < 1) return false;
            const double a=stk[sp-1];
            if (deg_mode) {
                if (!degreeTrig(op,a,stk[sp-1])) return false;
            } else if (op==OP_SIN) stk[sp-1]=sin(a);
            else if (op==OP_COS) stk[sp-1]=cos(a);
            else {
                // Preserve the existing radian singularity convention.
                const double c=cos(a);
                if (fabs(c)<1e-12) return false;
                stk[sp-1]=sin(a)/c;
            }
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
        // A later operation (e.g. sign or an inverse) can hide an overflow.
        if (!plotFinite(stk[sp - 1])) return false;
        if (audit_zero) {
            const double v = stk[sp-1];
            // Do not certify zeros produced by dropping a whole nonzero
            // addend, or by cancelling two quantized subnormal results.
            if ((op == OP_ADD || op == OP_SUB) && !plotZero(lhs) && !plotZero(top) &&
                (v == lhs || v == (op == OP_ADD ? top : -top))) return false;
            // Both signs of zero and subnormals have exponent field 0.
            // Exact zero factors and identity operations remain valid.
            if (((plotDoubleBits(v) >> 52) & 0x7ffU) == 0 &&
                ((op == OP_MUL && !plotZero(lhs) && !plotZero(top) &&
                  fabs(lhs) != 1 && fabs(top) != 1) ||
                 (op == OP_DIV && !plotZero(lhs) && fabs(top) != 1) ||
                 (op == OP_POW && !plotZero(lhs) && top != 1) ||
                 ((op == OP_SQUARE || op == OP_CUBE || op == OP_SIN ||
                   op == OP_TAN) && !plotZero(top) &&
                  !(deg_mode && (op==OP_SIN || op==OP_TAN) && fmod(top,180.)==0.)) || op == OP_EXP)) return false;
        }
    }

    if (sp != 1) {
        return false;
    }
    *out_val = stk[0];
    return true;
}

static CALC_PLOT_ARM_O2 bool
evalRpnProgram(const uint8_t *ops, const uint8_t *args, const double *consts, int len,
               double x, double y, bool deg_mode, double *out_val) {
    return evalRpnBody<false>(ops,args,consts,len,x,y,deg_mode,out_val);
}

// One strict evaluator for the root, equation, and literal-compile checks.
// Keep the large interpreter out of each caller; audit is off the pixel path.
inline CALC_PLOT_ARM_O2 bool
auditedRpn(const uint8_t *ops,const uint8_t *args,const double *constants,int n,
           double x,double y,bool deg,double *value) {
    return evalRpnBody<true>(ops,args,constants,n,x,y,deg,value);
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
                                               const EvalFn &evalFn,
                                               double *cx_out, double *cy_out) {
    if (!a.ok || !b.ok) return false;
    if (plotZero(a.v)) { *cx_out = a.px; *cy_out = a.py; return true; }
    if (plotZero(b.v)) { *cx_out = b.px; *cy_out = b.py; return true; }
    if (plotNegative(a.v) == plotNegative(b.v)) return false;

    double mpx = 0.5 * (a.px + b.px);
    double mpy = 0.5 * (a.py + b.py);
    double fm = 0.0;
    if (!evalFn(x_min + mpx * dx_px, y_max - mpy * dy_px, &fm)) {
        return false;
    }

    if (plotZero(fm)) {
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
    if (plotNegative(a.v) != plotNegative(fm)) {
        p0x = a.px; p0y = a.py; v0 = a.v;
        p1x = mpx;  p1y = mpy;  v1 = fm;
    } else {
        p0x = mpx;  p0y = mpy;  v0 = fm;
        p1x = b.px; p1y = b.py; v1 = b.v;
    }

    double denom = v0 - v1;
    double t = (!plotFinite(denom) || plotZero(denom)) ? 0.5 : (v0 / denom);
    if (!plotFinite(t) || t < 0.0 || t > 1.0) t = 0.5;
    *cx_out = p0x + t * (p1x - p0x);
    *cy_out = p0y + t * (p1y - p0y);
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
    const bool ok = evalImplEdgeCross(a, b, xmin, ymax, dx, dy, eval, x, y);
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
                              evalFn, &cx[ccnt], &cy[ccnt])) {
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
template <typename EvalFn, typename AbortFn>
static CALC_PLOT_ARM_O2 bool rasterizeImplicitField(const EvalFn &evalFn, const AbortFn &abortedFn,
                                                   double x_min, double x_max,
                                                   double y_min, double y_max,
                                                   int coarse_nx, int coarse_ny,
                                                   CalcPlotData *out, const CalcAxisGrid *grid = NULL,
                                                   ImplCrossings *crossings = NULL) {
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

    const bool raw = !grid || !grid->combine;
    auto samplePoint = [&](int ix, int iy, double px, double py, ImplSubCorner *c) CALC_PLOT_OPT_O2 {
        c->px = px;
        c->py = py;
        c->v = NAN; // A failed evaluator may leave its output untouched.
        c->ok = grid ? grid->sample(ix, iy, &c->v, evalFn) : evalFn(x_min + px * dx_px, y_max - py * dy_px, &c->v);
    };

    for (int gx = 0; gx <= coarse_nx; gx++) {
        if (abortedFn()) { out->aborted = true; return false; }
        double px = (double)gx * cell_w_px;
        row_ok[gx] = grid ? grid->sample(2*gx, 0, &row_v[gx], evalFn)
                          : evalFn(x_min + px * dx_px, y_max, &row_v[gx]);
    }

    ImplVisible visible;

    for (int gy = 0; gy < coarse_ny; gy++) {
        double py0 = (double)gy * cell_h_px;
        double py1 = (double)(gy + 1) * cell_h_px;
        double pym = 0.5 * (py0 + py1);

        if (abortedFn()) { out->aborted = true; return false; }
        double bl_v = 0.0;
        bool bl_ok = !raw ? grid->sample(0, 2*gy+2, &bl_v, evalFn) : evalFn(x_min, y_max - py1 * dy_px, &bl_v);
        double right_mid_v = 0.0;
        uint8_t right_mid_state = 0U;

        for (int gx = 0; gx < coarse_nx; gx++) {
            if (abortedFn()) { out->aborted = true; return false; }
            // Inactive axis-cached cells need no screen-space arithmetic.
            double px1 = grid ? 0.0 : (double)(gx + 1) * cell_w_px;
            double br_v = 0.0;
            bool br_ok = grid ? grid->sample(2*gx+2, 2*gy+2, &br_v, evalFn) : evalFn(x_min + px1 * dx_px, y_max - py1 * dy_px, &br_v);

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

            if (grid) px1 = (double)(gx + 1) * cell_w_px;
            double px0 = (double)gx * cell_w_px;
            double pxm = 0.5 * (px0 + px1);

            ImplSubCorner cc, ct, cb, cl, cr;
            samplePoint(2*gx+1, 2*gy+1, pxm, pym, &cc);
            if (raw && row_mid_state[gx] != 0U) {
                ct.px = pxm; ct.py = py0;
                ct.ok = (row_mid_state[gx] == 2U);
                ct.v = row_mid_v[gx];
            } else {
                samplePoint(2*gx+1, 2*gy, pxm, py0, &ct);
            }
            samplePoint(2*gx+1, 2*gy+2, pxm, py1, &cb);
            if (raw) {
                row_mid_v[gx] = cb.v;
                row_mid_state[gx] = cb.ok ? 2U : 1U;
            }
            if (raw && right_mid_state != 0U) {
                cl.px = px0; cl.py = pym;
                cl.ok = (right_mid_state == 2U);
                cl.v = right_mid_v;
            } else {
                samplePoint(2*gx, 2*gy+1, px0, pym, &cl);
            }
            samplePoint(2*gx+2, 2*gy+1, px1, pym, &cr);
            if (raw) {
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
