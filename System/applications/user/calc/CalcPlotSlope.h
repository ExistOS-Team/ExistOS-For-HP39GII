#pragma once

#include "CalcPlotRpn.h"

// Differentiate the *expression*, not the rounded steps of its sampled y.
// Exactly match evalRpnProgram's value operations. Only globally smooth
// programs qualify: a local zero derivative alone does NOT prove a denominator
// constant. Everything else keeps the bilateral domain/corner checks.
// Use less stack than a normal 48-double evaluation, with no per-slot state.
static CALC_PLOT_ARM_O2 bool calcRpnSlope(const uint8_t *ops, const uint8_t *args,
                                        const double *constants, int count, int len,
                                        double x, bool deg, double &value, double &slope) {
    struct Dual { double y, d; } stack[16];
    if (!plotFinite(x)) return false;
    int n = 0;
    for (int i = 0; i < len; ++i) {
        const uint8_t op = ops[i];
        if (op == OP_VAR_X || op == OP_CONST) {
            if (n == 16) return false;
            if (op == OP_VAR_X) stack[n++] = {x, 1.0};
            else {
                if (args[i] >= count || !plotFinite(constants[args[i]])) return false;
                stack[n++] = {constants[args[i]], 0.0};
            }
            continue;
        }
        const bool binary = op == OP_ADD || op == OP_SUB || op == OP_MUL || op == OP_DIV;
        if (n < (binary ? 2 : 1)) return false;
        if (binary) --n;
        Dual &a = stack[n-1];
        switch (op) {
        case OP_ADD:
            a.y += stack[n].y;
            a.d += stack[n].d;
            break;
        case OP_SUB:
            a.y -= stack[n].y;
            a.d -= stack[n].d;
            break;
        case OP_MUL:
            a.d = a.d * stack[n].y + a.y * stack[n].d;
            a.y *= stack[n].y;
            break;
        case OP_DIV:
            if (ops[i-1] != OP_CONST || plotZero(stack[n].y)) return false;
            a.d /= stack[n].y;
            a.y /= stack[n].y;
            break;
        case OP_NEG:
            a.d = -a.d;
            a.y = -a.y;
            break;
        case OP_SQUARE:
            a.d *= 2.0 * a.y;
            a.y *= a.y;
            break;
        case OP_CUBE: {
            const double square = a.y * a.y;
            a.d *= 3.0 * square;
            a.y = square * a.y;
            break;
        }
        case OP_SIN:
        case OP_COS: {
            const double k = M_PI / 180.0;
            double s,c;
            if (deg) {
                a.d *= k;
                degreeTrig(OP_SIN,a.y,s);
                degreeTrig(OP_COS,a.y,c);
            } else {
                s=sin(a.y); c=cos(a.y);
            }
            a.d *= op == OP_SIN ? c : -s;
            a.y = op == OP_SIN ? s : c;
            break;
        }
        case OP_EXP:
            a.y = exp(a.y);
            // A positive exponential rounded to zero cannot certify a
            // horizontal tangent. Leave this to the sample resolution gate.
            if (plotZero(a.y)) return false;
            a.d *= a.y;
            break;
        default:
            return false;
        }
        if (!plotFinite(a.y) || !plotFinite(a.d)) return false;
    }
    if (n != 1) return false;
    value = stack[0].y;
    slope = plotZero(stack[0].d) ? 0.0 : stack[0].d;
    return true;
}
