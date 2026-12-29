#pragma once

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

// Native bytecode is shared by graph, solver/formula and scientific columns.
inline bool sheetValue(double x){return std::isfinite(x)&&fabs(x)<=1.e150&&(!x||fabs(x)>=1.e-150);}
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
    bool bind_a=false,saw_a=false;
    // The worksheet owns four read-only cells, not mutable graph variables.
    // Keep its spelling, implicit-multiplication and domain rules separate.
    bool worksheet=false;uint8_t refs=0;
    double bound_a=1.;
    bool saw_x;
    int depth, stackSize;

    void skipWs() {
        while (*p == ' ' || (!worksheet && (*p == '\t' || *p == '\r' || *p == '\n'))) {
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
        for (int i = worksheet?4:bind_a?1:0; i < const_cnt; i++) {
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
        refs=0;const_cnt = worksheet?4:bind_a?1:0;
        saw_a=false;
        if(bind_a){if(!out_consts||!max_consts||!std::isfinite(bound_a))return false;out_consts[0]=bound_a;}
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
            } else if (!worksheet && startsImplicitMul(*p)) {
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
        if (!err && (*p == '^' || (!worksheet && p[0] == '*' && p[1] == '*'))) {
            p += (*p == '^') ? 1 : 2;
            /* Right-associative power, allowing unary sign in exponent (e.g. 2^-x) */
            const int exponent = len;
            parseUnary();
            // Fold only a whole literal exponent. A nested power or
            // unary minus must retain right-associative evaluation.
            if (!worksheet && !err && len == exponent + 1 && out_op[exponent] == OP_CONST) {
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
        if(worksheet&&depth>=32){err=true;return;}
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
            if (endp == p || *endp == '.' || !std::isfinite(v) || (worksheet&&!sheetValue(v))) {
                err = true;
                return;
            }
            if (v == 0.0) {
                // The exponent is not part of the significand. In hex, e is a
                // nonzero digit and p starts the exponent: 0xep-2000 is not 0.
                const bool hex = p[0]=='0' && (p[1]=='x' || p[1]=='X');
                for (const char *q=p+(hex?2:0); q<endp; ++q) {
                    const unsigned char c=static_cast<unsigned char>(*q);
                    const unsigned char lc=c|32;
                    if (lc==(hex?'p':'e')) break;
                    if ((c>='1' && c<='9') || (hex && lc>='a' && lc<='f')) { err=true; return; }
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

                if(worksheet){
                    if(fn==OP_LN && idlen==3)fn=OP_LOG10; // Data log is base ten; graph log is natural
                    if(!((fn>=OP_SIN&&fn<=OP_TAN)||fn==OP_LN||fn==OP_EXP||fn==OP_SQRT||
                         (fn==OP_ABS&&idlen==3)||(fn==OP_LOG10&&idlen==3))){err=true;return;}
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

            if(worksheet){
                const unsigned k=unsigned((*start>='A'&&*start<='D'?*start+32:*start)-'a');
                if(idlen!=1||k>3){err=true;return;}
                refs|=uint8_t(1U<<k);emit(OP_CONST,uint8_t(k));return;
            }
            if (bind_a&&idlen==1&&*start=='a') {saw_a=true;emit(OP_CONST,0);return;}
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
    // Most distant coarse cells sit in one nonzero binary binade. Their
    // largest / smallest magnitude is strictly below 2, so they cannot
    // meet min < .75*(max-min). Test just high words before 64-bit min/max.
    // Subnormals and mixed exponents still take the exact original path.
    const unsigned ea=unsigned(aa>>52), eb=unsigned(bb>>52);
    const unsigned ec=unsigned(cc>>52), ed=unsigned(dd>>52);
    if((ea&2047u) && !((ea^eb)|(ea^ec)|(ea^ed)))return false;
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
            double x, double y, bool deg_mode, double *out_val,const double *columns=nullptr) {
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
            stk[sp++] = audit_zero&&columns&&args[i]<4?columns[args[i]]:consts[args[i]];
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
            if(audit_zero&&columns){r=pow(base,expo);}
            else if (expo == 2.0) {
                r = base * base;
            } else if (expo == 3.0) {
                r = base * base * base;
            } else if (expo == 0.5 && base >= 0.0) {
                r = sqrt(base);
            } else if (expo == -1.0) {
                if (base == 0.0) return false;
                r = 1.0 / base;
            } else if (expo >= -8.0 && expo <= 8.0 && (double)(int)expo == expo) {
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
            if(audit_zero&&columns){
                const double t=deg_mode?a*0.017453292519943295:a;
                if(op==OP_TAN&&fabs(cos(t))<1.e-14)return false;
                stk[sp-1]=op==OP_SIN?sin(t):op==OP_COS?cos(t):tan(t);
            }else if (deg_mode) {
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
            if(columns){
                if((op!=OP_CONST||i+1==len)&&!sheetValue(v))return false;
                // Invalid range must not become a convincing experimental zero.
                if(!v&&((op==OP_MUL&&lhs&&top)||(op==OP_DIV&&lhs)||
                          (op==OP_POW&&lhs)||op==OP_EXP))return false;
                continue;
            }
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

// The native engine and graph view call one ARM evaluator; isolated host fixtures are header-only.
#ifdef HP39_SHARED_NUMERIC_KERNELS
CALC_PLOT_ARM_O2 bool
evalRpnProgram(const uint8_t *ops, const uint8_t *args, const double *consts, int len,
               double x, double y, bool deg_mode, double *out_val);
#else
static inline CALC_PLOT_ARM_O2 bool
evalRpnProgram(const uint8_t *ops, const uint8_t *args, const double *consts, int len,
               double x, double y, bool deg_mode, double *out_val) {
    return evalRpnBody<false>(ops,args,consts,len,x,y,deg_mode,out_val);
}
#endif

// One strict evaluator for the root, equation, and literal-compile checks.
// Keep the large interpreter out of each caller; audit is off the pixel path.
// One physical checked dispatch for worksheet and formula. An ordinary
// pixel sample still instantiates the fast, branch-free non-audited path.
#if defined(__GNUC__) && !defined(__clang__)
#define HP39_NO_VM_CLONE __attribute__((noipa))
#else
#define HP39_NO_VM_CLONE
#endif
inline HP39_NO_VM_CLONE CALC_PLOT_ARM_O2 bool
checkedNativeRpn(const uint8_t *ops,const uint8_t *args,const double *constants,int n,
                 double x,double y,bool deg,double *value,const double *cells) {
    return evalRpnBody<true>(ops,args,constants,n,x,y,deg,value,cells);
}
inline bool auditedRpn(const uint8_t *ops,const uint8_t *args,const double *constants,int n,
                       double x,double y,bool deg,double *value){
    return checkedNativeRpn(ops,args,constants,n,x,y,deg,value,nullptr);
}
#undef HP39_NO_VM_CLONE
