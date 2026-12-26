#include "CalcInternal.h"
#include "CalcLabModel.h"
#include "CalcLabSpectrum.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

extern "C" {
#include "FreeRTOS.h"
#include "task.h"
}

namespace {
static char g_py_calc_clip[256];
static bool g_py_calc_pending = false;

static void expandOriginBasis(lab_model::Model m, double center, double scale, double yScale,
                              const double beta[4], double out[4], unsigned &ncoeff) {
    const unsigned p = lab_model::parameterCount(m);
    ncoeff = p;
    for (unsigned i = 0; i < 4; ++i) out[i] = 0.0;
    if (lab_model::throughOrigin(m)) {
        out[0] = beta[0] * yScale / scale;
        return;
    }
    const double s = 1.0 / scale;
    const double c = -center * s;
    // Expand sum_{k=0}^{p-1} beta[k] * (s*u + c)^k into powers of u.
    double poly[4] = {1.0, 0.0, 0.0, 0.0};
    for (unsigned k = 0; k < p; ++k) {
        const double bk = beta[k] * yScale;
        for (unsigned j = 0; j <= k; ++j) out[j] += bk * poly[j];
        if (k + 1 < p) {
            double next[4] = {0.0, 0.0, 0.0, 0.0};
            for (unsigned j = 0; j <= k; ++j) {
                next[j] += poly[j] * c;
                next[j + 1] += poly[j] * s;
            }
            memcpy(poly, next, sizeof(poly));
        }
    }
    if (lab_model::logY(m)) {
        out[0] = exp(out[0]);
    }
}
} // namespace

extern "C" int hp39_sci_native_fit(const double *xs, const double *ys, size_t n, int model_id,
                                   double out_coeff[4], unsigned *out_ncoeff,
                                   double *out_r2, double *out_rmse) {
    if (!xs || !ys || !out_coeff || !out_ncoeff || !out_r2 || !out_rmse) return -1;
    if (model_id < 0 || model_id >= int(lab_model::modelCount)) return -1;
    const auto m = static_cast<lab_model::Model>(model_id);
    const bool origin = lab_model::throughOrigin(m);
    const unsigned p = lab_model::parameterCount(m);
    if (n < p || n > 256) return -1;

    double lo = HUGE_VAL, hi = -HUGE_VAL, ys_max = 0.0;
    for (size_t i = 0; i < n; ++i) {
        double x = xs[i], y = ys[i];
        if (!lab_model::admissible(x) || !lab_model::admissible(y)) return -1;
        if ((lab_model::logX(m) && x <= 0.0) || (lab_model::logY(m) && y <= 0.0)) return -1;
        if (lab_model::logX(m)) x = log(x);
        if (lab_model::logY(m)) y = log(y);
        lo = fmin(lo, x);
        hi = fmax(hi, x);
        ys_max = fmax(ys_max, fabs(y));
    }
    if (!origin && !(hi > lo)) return -1;
    const double center = origin ? 0.0 : 0.5 * lo + 0.5 * hi;
    const double scale = fmax(fabs(lo - center), fabs(hi - center));
    const double yScale = ys_max ? ys_max : 1.0;
    if (!(scale > 0.0)) return -1;

    double r[4][6] = {};
    for (size_t i = 0; i < n; ++i) {
        double x = lab_model::logX(m) ? log(xs[i]) : xs[i];
        double y = lab_model::logY(m) ? log(ys[i]) : ys[i];
        double row[5] = {1.0, 0.0, 0.0, 0.0, 0.0};
        const double t = (x - center) / scale;
        if (origin) row[0] = t;
        else for (unsigned j = 1; j < p; ++j) row[j] = row[j - 1] * t;
        row[p] = y / yScale;
        lab_model::qrPush(r, row, p, p + 1);
    }
    double beta[4] = {};
    if (!lab_model::qrSolve(r, p, p, beta)) return -1;

    lab_model::Moments mv{};
    double err = 0.0, zeroNorm = 0.0;
    for (size_t i = 0; i < n; ++i) {
        const double tx = ((lab_model::logX(m) ? log(xs[i]) : xs[i]) - center) / scale;
        double yf = beta[p - 1];
        if (origin) yf *= tx;
        else for (int j = int(p) - 2; j >= 0; --j) yf = yf * tx + beta[j];
        double pred = yf * yScale;
        if (lab_model::logY(m)) pred = exp(pred);
        if (!lab_model::admissible(pred)) return -1;
        err = hypot(err, ys[i] - pred);
        if (origin) zeroNorm = hypot(zeroNorm, ys[i]);
        else mv.add(ys[i]);
    }

    unsigned nc = 0;
    expandOriginBasis(m, center, scale, yScale, beta, out_coeff, nc);
    for (unsigned j = 0; j < nc; ++j) {
        if (!isfinite(out_coeff[j])) return -1;
    }
    *out_ncoeff = nc;
    *out_rmse = err / sqrt(double(n));
    const double totalNorm = origin ? zeroNorm : mv.residualNorm();
    if (totalNorm > 0.0) {
        const double ratio = err / totalNorm;
        *out_r2 = 1.0 - ratio * ratio;
    } else {
        *out_r2 = (err == 0.0) ? 1.0 : NAN;
    }
    return 0;
}

extern "C" int hp39_sci_native_fft(const double *xs, size_t n, double *out_mag) {
    if (!xs || !out_mag || n < 8 || n > 256 || (n & (n - 1))) return -1;
    double scale = 0.0;
    for (size_t i = 0; i < n; ++i) {
        const double v = xs[i];
        if (!isfinite(v) || fabs(v) > 1e150 || (v && fabs(v) < 1e-150)) return -1;
        scale = fmax(scale, fabs(v));
    }
    double *a = static_cast<double *>(malloc(2 * n * sizeof(double)));
    if (!a) return -2;
    for (unsigned i = 0, j = 0; i < unsigned(n); ++i) {
        a[2 * j] = scale ? xs[i] / scale : 0.0;
        a[2 * j + 1] = 0.0;
        unsigned h = unsigned(n) / 2;
        while (h && (j & h)) { j ^= h; h >>= 1; }
        j ^= h;
    }
    const auto st = lab_spectrum::computeRealFftInPlace(a, unsigned(n), scale, nullptr);
    if (st == lab_spectrum::Status::OK) memcpy(out_mag, a, (n / 2 + 1) * sizeof(double));
    free(a);
    return st == lab_spectrum::Status::OK ? 0 : -1;
}

extern "C" int hp39_sci_poly_roots(const double *coeffs, size_t n,
                                   double *out_re, double *out_im, size_t *out_deg) {
    if (!coeffs || !out_re || !out_im || !out_deg || n < 2 || n > 17) return -1;
    size_t lead = 0;
    while (lead + 1 < n && coeffs[lead] == 0.0) ++lead;
    const size_t deg = n - 1 - lead;
    if (deg < 1) return -1;
    const double a0 = coeffs[lead];
    if (!isfinite(a0) || a0 == 0.0) return -1;
    for (size_t i = lead; i < n; ++i) {
        if (!isfinite(coeffs[i])) return -1;
    }

    *out_deg = deg;
    if (deg == 1) {
        out_re[0] = -coeffs[lead + 1] / a0;
        out_im[0] = 0.0;
        return isfinite(out_re[0]) ? 0 : -1;
    }
    if (deg == 2) {
        const double b = coeffs[lead + 1] / a0;
        const double c = coeffs[lead + 2] / a0;
        const double disc = b * b - 4.0 * c;
        if (disc >= 0.0) {
            const double s = sqrt(disc);
            const double q = -0.5 * (b + (b >= 0.0 ? s : -s));
            out_re[0] = q;
            out_re[1] = (q != 0.0) ? (c / q) : 0.0;
            out_im[0] = out_im[1] = 0.0;
        } else {
            const double s = 0.5 * sqrt(-disc);
            out_re[0] = out_re[1] = -0.5 * b;
            out_im[0] = s;
            out_im[1] = -s;
        }
        return 0;
    }

    // Monic polynomial in heap scratch (keeps stack frame tiny).
    double *p = static_cast<double *>(malloc((deg + 1) * sizeof(double)));
    if (!p) return -2;
    double maxc = 0.0;
    for (size_t i = 0; i <= deg; ++i) {
        p[i] = coeffs[lead + i] / a0;
        if (i > 0) maxc = fmax(maxc, fabs(p[i]));
    }
    const double radius = 1.0 + maxc;
    const double two_pi = 6.28318530717958647692528676656;
    for (size_t k = 0; k < deg; ++k) {
        const double ang = two_pi * (double(k) + 0.13) / double(deg);
        out_re[k] = radius * cos(ang);
        out_im[k] = radius * sin(ang);
    }

    // Aberth-Ehrlich cubic-convergence iteration.
    for (unsigned iter = 0; iter < 64; ++iter) {
        double max_step = 0.0;
        for (size_t k = 0; k < deg; ++k) {
            const double zr = out_re[k], zi = out_im[k];
            double pr = p[0], pi = 0.0, dpr = 0.0, dpi = 0.0;
            for (size_t j = 1; j <= deg; ++j) {
                const double ndr = dpr * zr - dpi * zi + pr;
                const double ndi = dpr * zi + dpi * zr + pi;
                dpr = ndr; dpi = ndi;
                const double npr = pr * zr - pi * zi + p[j];
                const double npi = pr * zi + pi * zr;
                pr = npr; pi = npi;
            }
            const double d2 = dpr * dpr + dpi * dpi;
            if (d2 == 0.0) continue;
            const double wr = (pr * dpr + pi * dpi) / d2;
            const double wi = (pi * dpr - pr * dpi) / d2;

            double sr = 0.0, si = 0.0;
            for (size_t j = 0; j < deg; ++j) {
                if (j == k) continue;
                const double dr = zr - out_re[j], di = zi - out_im[j];
                const double dd = dr * dr + di * di;
                if (dd > 0.0) {
                    sr += dr / dd;
                    si -= di / dd;
                }
            }
            const double qr = 1.0 - (wr * sr - wi * si);
            const double qi = -(wr * si + wi * sr);
            const double q2 = qr * qr + qi * qi;
            if (q2 == 0.0) continue;
            const double step_r = (wr * qr + wi * qi) / q2;
            const double step_i = (wi * qr - wr * qi) / q2;
            out_re[k] -= step_r;
            out_im[k] -= step_i;
            max_step = fmax(max_step, hypot(step_r, step_i));
        }
        if (max_step <= 1e-12 * fmax(1.0, radius)) break;
    }
    free(p);
    for (size_t k = 0; k < deg; ++k) {
        if (!isfinite(out_re[k]) || !isfinite(out_im[k])) return -1;
    }
    return 0;
}

extern "C" int hp39_sci_send_calc(const char *expr, size_t len) {
    if (!expr || len == 0 || len >= sizeof(g_py_calc_clip)) return -1;
    for (size_t i = 0; i < len; ++i) {
        const unsigned char c = static_cast<unsigned char>(expr[i]);
        if (c < 0x20 || c == 0x7f) return -1;
    }
    taskENTER_CRITICAL();
    memcpy(g_py_calc_clip, expr, len);
    g_py_calc_clip[len] = '\0';
    g_py_calc_pending = true;
    if (calc_internal::hotCalc && len < sizeof(calc_internal::hotCalc->clipboard)) {
        memcpy(calc_internal::hotCalc->clipboard, expr, len);
        calc_internal::hotCalc->clipboard[len] = '\0';
    }
    taskEXIT_CRITICAL();
    return 0;
}

extern "C" bool CalcPyTakePendingClipboard(char *dst, size_t cap) {
    if (!dst || cap == 0) return false;
    bool took = false;
    taskENTER_CRITICAL();
    if (g_py_calc_pending) {
        const size_t n = strlen(g_py_calc_clip);
        if (n < cap) {
            memcpy(dst, g_py_calc_clip, n + 1);
            took = true;
        }
        g_py_calc_pending = false;
    }
    taskEXIT_CRITICAL();
    return took;
}
