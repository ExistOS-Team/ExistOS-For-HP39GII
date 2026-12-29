#include "SheetBridge.h"
#include "SheetHost.h"
#include "../workbench/EngineeringCircuits.h"
#include <stdlib.h>
#include <stdio.h>
#include <strings.h>
#ifndef __arm__
#include "../calc/CalcDecimal.h"
#include "../calc/CalcLabModel.h"
#include "../calc/CalcLabSpectrum.h"
#include "../workbench/ChanceInference.h"
#endif
namespace sheet {
static void trimSpaces(char *s) {
    char *p = s;
    while (*p == ' ' || *p == '\t')
        p++;
    if (p != s)
        memmove(s, p, strlen(p) + 1);
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t'))
        s[--n] = 0;
}
static int parseBracketRange(const char *s, double &lo, double &hi) {
    if (!s || *s != '[')
        return 0;
    char buf[48];
    const char *rb = strchr(s, ']');
    if (!rb || rb[1] || size_t(rb - s - 1) >= sizeof buf)
        return 0;
    size_t len = size_t(rb - s - 1);
    memcpy(buf, s + 1, len);
    buf[len] = 0;
    char *comma = strchr(buf, ',');
    if (!comma)
        return 0;
    *comma++ = 0;
    trimSpaces(buf);
    trimSpaces(comma);
    return (number(buf, lo) && number(comma, hi) && hi > lo) ? 1 : 0;
}
// Generic @strip descriptor parser supporting both v3 ("engine:sub,arg1,arg2,[lo,hi]")
// and legacy v2 strip descriptors ("cubic", "rc", "bode", "det", "normal", "/packs/*.py").
bool parseStrip(const char *expr, StripSpec &out) {
    memset(&out, 0, sizeof(out));
    if (!expr || !*expr)
        return false;
    if (expr[0] == '/' && strlen(expr) > 3 && !strcasecmp(expr + strlen(expr) - 3, ".py")) {
        out.engine = EngPy;
        if (!copy(out.storage, expr)) return false;
        out.args[0] = out.storage;
        out.argCount = 1;
        return true;
    }
    const char *colon = strchr(expr, ':');
    if (!colon) {
        if (!strcasecmp(expr, "cubic"))
            out.engine = EngLegacyCubic;
        else if (!strcasecmp(expr, "rc"))
            out.engine = EngLegacyRc;
        else if (!strcasecmp(expr, "bode"))
            out.engine = EngLegacyBode;
        else if (!strcasecmp(expr, "det"))
            out.engine = EngLegacyDet;
        else if (!strcasecmp(expr, "normal"))
            out.engine = EngLegacyNormal;
        else if (!strcasecmp(expr, "e24"))
            out.engine = EngLegacyE24;
        else
            return false;
        return true;
    }
    char head[16];
    size_t hl = size_t(colon - expr);
    if (!hl || hl >= sizeof head)
        return false;
    memcpy(head, expr, hl);
    head[hl] = 0;
    trimSpaces(head);
    const char *rest = colon + 1;
    while (*rest == ' ')
        rest++;
    if (!strcasecmp(head, "plot2d"))
        out.engine = EngPlot2D;
    else if (!strcasecmp(head, "plot3d") || !strcasecmp(head, "surf"))
        out.engine = EngPlot3D;
    else if (!strcasecmp(head, "solver") || !strcasecmp(head, "solve"))
        out.engine = EngSolver;
    else if (!strcasecmp(head, "fit"))
        out.engine = EngFit;
    else if (!strcasecmp(head, "cas"))
        out.engine = EngCas;
    else if (!strcasecmp(head, "mat") || !strcasecmp(head, "matrix"))
        out.engine = EngMat;
    else if (!strcasecmp(head, "prob") || !strcasecmp(head, "test"))
        out.engine = EngProb;
    else if (!strcasecmp(head, "circuit"))
        out.engine = EngCircuit;
    else if (!strcasecmp(head, "rc")) {
        out.engine = EngCircuit;
        copy(out.sub, "rc");
    } else if (!strcasecmp(head, "e24")) {
        out.engine = EngCircuit;
        copy(out.sub, "e24");
    } else if (!strcasecmp(head, "bode")) {
        out.engine = EngCircuit;
        copy(out.sub, "bode");
    } else if (!strcasecmp(head, "uart")) {
        out.engine = EngCircuit;
        copy(out.sub, "uart");
    } else if (!strcasecmp(head, "fft"))
        out.engine = EngFft;
    else if (!strcasecmp(head, "uncert"))
        out.engine = EngUncertainty;
    else if (!strcasecmp(head, "periodic"))
        out.engine = EngPeriodic;
    else if (!strcasecmp(head, "py")) {
        out.engine = EngPy;
        if (!copy(out.storage, rest)) return false;
        trimSpaces(out.storage);
        if (!*out.storage) return false;
        out.args[0] = out.storage;
        out.argCount = 1;
        return true;
    } else
        return false;

    // Split in place. Truncating a long equation can turn it into a different,
    // still-valid equation; reject malformed descriptors rather than guessing.
    if (!copy(out.storage, rest) || !*out.storage) return false;
    char *p = out.storage;
    bool firstSub = (out.engine == EngFit || out.engine == EngCas || out.engine == EngMat ||
                     out.engine == EngProb || out.engine == EngPeriodic || (out.engine == EngCircuit && !out.sub[0]));
    for (;;) {
        char *seg = p;
        int pd = 0, bd = 0;
        while (*p && !(pd == 0 && bd == 0 && *p == ',')) {
            if (*p == '(') pd++;
            else if (*p == ')' && --pd < 0) return false;
            else if (*p == '[') bd++;
            else if (*p == ']' && --bd < 0) return false;
            p++;
        }
        if (pd || bd) return false;
        bool more = *p != 0;
        if (more) *p++ = 0;
        trimSpaces(seg);
        if (!*seg) return false;
        if (firstSub) {
            if (!copy(out.sub, seg)) return false;
            firstSub = false;
        } else if (seg[0] == '[') {
            if (out.hasRange || !parseBracketRange(seg, out.lo, out.hi)) return false;
            out.hasRange = true;
        } else {
            if (out.argCount >= 6) return false;
            out.args[out.argCount++] = seg;
        }
        if (!more) break;
    }
    if (out.engine == EngPeriodic && (strcmp(out.sub, "table") || out.hasRange ||
        (out.argCount != 0 && out.argCount != 2))) return false;
    return true;
}
static bool isSafeCasFn(const char *id) {
    return !strcmp(id, "sin") || !strcmp(id, "cos") || !strcmp(id, "tan") || !strcmp(id, "sqrt") ||
           !strcmp(id, "ln") || !strcmp(id, "log10") || !strcmp(id, "exp") || !strcmp(id, "abs") ||
           !strcmp(id, "asin") || !strcmp(id, "acos") || !strcmp(id, "atan") || !strcmp(id, "sinh") ||
           !strcmp(id, "cosh") || !strcmp(id, "tanh");
}
bool buildCasQueryExpr(const Book &b, const char *expr, CasOp op, const char *var, char (&query)[96]) {
    if (!expr || !*expr || op > CasSeries)
        return false;
    const char *v = (var && *var) ? var : "x";
    bool needVar = (op == CasDiff || op == CasInt || op == CasSolve || op == CasLimit || op == CasSeries);
    if (needVar && !identifier(v))
        return false;
    static const char *const prefix[] = {"diff(",   "int(",    "simplify(", "factor(",
                                         "expand(", "solve(",  "limit(",    "series("};
    const char *head = prefix[op];
    size_t n = strlen(head);
    memcpy(query, head, n);
    const char *s = expr;
    bool atom = false, sawVar = false;
    int depth = 0;
    unsigned tokens = 0;
    while (*s) {
        Token t;
        t.scan(s, false);
        if (t.type == Token::End)
            break;
        if (t.type == Token::Bad || ++tokens > 48)
            return false;
        unsigned width = unsigned(t.end - t.start);
        if (n + width + strlen(v) + 10 >= sizeof query)
            return false;
        if (t.type == Token::Literal) {
            if (atom)
                return false;
            memcpy(query + n, t.start, width);
            n += width;
            atom = true;
        } else if (t.type == Token::Name) {
            const char *id = t.name;
            if (isSafeCasFn(id)) {
                const char *q = t.end;
                while (*q == ' ')
                    q++;
                if (*q != '(')
                    return false;
                if (atom)
                    query[n++] = '*';
                memcpy(query + n, id, width);
                n += width;
                atom = false;
                s = t.end;
                continue;
            }
            bool allowedVar = !strcmp(id, "pi") || !strcmp(id, v);
            if (!allowedVar) {
                int idx = b.find(id);
                allowedVar = idx >= 0 && b.rule[idx].kind() == Param;
            }
            if (!allowedVar)
                return false;
            if (!strcmp(id, v))
                sawVar = true;
            if (atom)
                query[n++] = '*';
            memcpy(query + n, id, width);
            n += width;
            atom = true;
        } else {
            char c = *t.start;
            if (c == '(') {
                if (++depth > 8)
                    return false;
                if (atom)
                    query[n++] = '*';
                query[n++] = '(';
                atom = false;
            } else if (c == ')') {
                if (!depth || !atom)
                    return false;
                query[n++] = ')';
                depth--;
                atom = true;
            } else if (c == '+' || c == '-' || c == '*' || c == '/' || c == '^' ||
                       (op == CasSolve && c == '=' && width == 1)) {
                if (!atom && (c == '*' || c == '/' || c == '^' || c == '='))
                    return false;
                if (!atom)
                    query[n++] = ' ';
                query[n++] = c;
                atom = false;
            } else
                return false;
        }
        s = t.end;
    }
    if (depth || !atom)
        return false;
    if ((op == CasDiff || op == CasInt || op == CasSolve) && !sawVar)
        return false;
    if (op == CasLimit) {
        int lim = snprintf(query + n, sizeof query - n, ",%s=0)", v);
        return lim > 0 && n + size_t(lim) < sizeof query;
    }
    if (op == CasSeries) {
        int sr = snprintf(query + n, sizeof query - n, ",%s=0,4)", v);
        return sr > 0 && n + size_t(sr) < sizeof query;
    }
    if (op == CasDiff || op == CasInt || op == CasSolve) {
        query[n++] = ',';
        size_t vl = strlen(v);
        memcpy(query + n, v, vl);
        n += vl;
    }
    query[n++] = ')';
    query[n] = 0;
    return true;
}
bool buildCasQuery(const Book &b, int slot, CasOp op, const char *var, char (&query)[96]) {
    if (slot < 0 || slot >= b.count)
        return false;
    const auto &rule = b.rule[slot];
    Kind k = rule.kind();
    if (k != Fn && k != Calc && k != Column)
        return false;
    return buildCasQueryExpr(b, rule.expr, op, var, query);
}
bool polynomial(const Book &b, int slot, char (&query)[96]) {
    return buildCasQuery(b, slot, CasDiff, "x", query);
}
uint64_t ruleDependencies(const Book &b, const Program &p, unsigned slot) {
    if (slot >= b.count)
        return 0;
    uint64_t deps = p.deps[slot];
    // Reverse topological order: each expanded dependency precedes its user.
    for (int k = int(b.count) - 1; k >= 0; --k) {
        unsigned j = p.order[k];
        if (deps & (uint64_t(1) << j))
            deps |= p.deps[j];
    }
    return deps;
}
static bool scalarInput(const Book &b, const Program &p, int slot) {
    return slot >= 0 && slot < b.count &&
           (b.rule[slot].kind() == Param || b.rule[slot].kind() == Calc) &&
           !p.external[slot] && !p.rowDependent[slot] &&
           p.values[slot].state == OK && isfinite(p.values[slot].n);
}
// Independent-input first-order propagation. The numeric derivative is checked
// across two central step sizes and from both sides. A full +/-u domain probe
// warns about nonlinear response and refuses invalid trial values.
UncertaintyStatus uncertainty(const Book &b, Program &p, const StripSpec &sp, unsigned row,
                              UncertaintyResult &out, bool (*stop)()) {
    out = {};
    if (sp.engine != EngUncertainty || sp.hasRange || sp.argCount < 3 || sp.argCount > 6 ||
        !number(sp.args[1], out.factor) || !(out.factor > 0) || out.factor > 100)
        return UncSpec;
    if (stop && stop())
        return UncStopped;
    p.update(b, row);
    int target = b.find(sp.args[0]);
    if (!scalarInput(b, p, target) || b.rule[target].kind() != Calc)
        return UncInput;
    out.outputSlot = uint8_t(target);
    out.nominal = p.values[target].n;
    auto deps = ruleDependencies(b, p, unsigned(target));
    uint64_t selected = 0;
    for (unsigned i = 2; i < sp.argCount; ++i) {
        const char *pair = sp.args[i], *eq = strchr(pair, '=');
        if (!eq || eq == pair || !eq[1] || strchr(eq + 1, '=') || size_t(eq - pair) >= 12)
            return UncSpec;
        char name[12];
        memcpy(name, pair, eq - pair);
        name[eq - pair] = 0;
        trimSpaces(name);
        const char *rhs = eq + 1;
        while (*rhs == ' ') ++rhs;
        int j = b.find(name);
        if (!scalarInput(b, p, j) || !(deps & (uint64_t(1) << j)))
            return UncInput;
        uint64_t bit = uint64_t(1) << j;
        if (selected & bit)
            return UncDependent;
        selected |= bit;
        double u = NAN;
        if (!number(rhs, u)) {
            int k = b.find(rhs);
            if (!scalarInput(b, p, k) || k == j || k == target)
                return UncInput;
            if (strcmp(b.rule[j].unit, b.rule[k].unit))
                return UncUnit;
            u = p.values[k].n;
        }
        if (!isfinite(u) || u < 0)
            return UncInput;
        auto &t = out.terms[out.count++];
        t.inputSlot = uint8_t(j);
        t.standard = u;
    }
    for (unsigned i = 0; i < out.count; ++i)
        if (ruleDependencies(b,p,out.terms[i].inputSlot) & selected)
            return UncDependent;
    // Always restore the ordinary evaluation state, including on errors or ON.
    struct Reset {
        const Book &book; Program &prog; unsigned row;
        ~Reset() { prog.update(book, row); }
    } reset{b,p,row};
    constexpr double eps = 2.2204460492503131e-16;
    for (unsigned i = 0; i < out.count; ++i) {
        auto &t = out.terms[i];
        if (stop && stop())
            return UncStopped;
        p.update(b, row);
        // Topologically expand only descendants needed to evaluate this
        // output. Other table statistics and engine results remain cached.
        uint64_t affected = uint64_t(1) << t.inputSlot;
        for (unsigned k=0;k<b.count;++k) {
            unsigned j=p.order[k];
            if ((j==unsigned(target) || (deps&(uint64_t(1)<<j))) &&
                (p.deps[j]&affected)) affected|=uint64_t(1)<<j;
        }
        double x = p.values[t.inputSlot].n, u = t.standard;
        if (u == 0)
            continue;
        double xl = x-u, xr = x+u, lo = NAN, hi = NAN;
        if (!isfinite(xl) || !isfinite(xr) || xl == x || xr == x)
            return UncUnstable;
        if (b.getParamBounds(t.inputSlot,lo,hi) &&
            ((isfinite(lo) && xl < lo) || (isfinite(hi) && xr > hi)))
            return UncRange;
        auto probe = [&](double value, double &y) {
            if (stop && stop())
                return false;
            p.trialScalar(b,row,t.inputSlot,value,affected);
            const auto v = p.values[target];
            y = v.n;
            return v.state == OK && isfinite(y);
        };
        double yuL, yuR;
        if (!probe(xl,yuL) || !probe(xr,yuR))
            return stop && stop() ? UncStopped : UncRange;
        double h = fmax(fabs(x),u)*1e-4;
        // Keep every trial inside the declared uncertainty interval.
        h = fmin(h,u);
        double a=x-h, z=x+h, c=x-h*.5, d=x+h*.5;
        if (!(a<c && c<x && x<d && d<z))
            return UncUnstable;
        double ya,yz,yc,yd;
        if (!probe(a,ya) || !probe(z,yz) || !probe(c,yc) || !probe(d,yd))
            return stop && stop() ? UncStopped : UncRange;
        // Use the representable step spacing, not the nominal h. Compare
        // response increments in output units before multiplying by u.
        double dl=(out.nominal-yc)/(x-c), dr=(yd-out.nominal)/(d-x);
        double grad=0.5*dl+0.5*dr, prev=(yz-ya)/(z-a);
        double roundoff=64*eps*fmax(fabs(out.nominal),fmax(fabs(yc),fabs(yd)))/fmin(x-c,d-x);
        double scale=fmax(fabs(dl),fabs(dr));
        if (!isfinite(grad) || !isfinite(prev) || !isfinite(roundoff) ||
            fabs(dl-dr)>0.01*scale+roundoff ||
            fabs(grad-prev)>0.005*fmax(fabs(grad),fabs(prev))+roundoff)
            return UncUnstable;
        t.contribution=fabs(grad*u);
        if (!isfinite(t.contribution))
            return UncUnstable;
        // Distinct nonlinear endpoint response is not evidence of a valid
        // linear coverage interval. Keep RSS explicitly a first-order estimate.
        double dlU=(out.nominal-yuL)/(x-xl), drU=(yuR-out.nominal)/(xr-x);
        if (!isfinite(dlU) || !isfinite(drU))
            return UncUnstable;
        double err = fmax(fabs(dlU-grad),fabs(drU-grad));
        if (err > 0.05*fabs(grad)+roundoff)
            out.nonlinear = true;
        out.combined=hypot(out.combined,t.contribution);
    }
    out.expanded=out.combined*out.factor;
    if (!isfinite(out.combined) || !isfinite(out.expanded))
        return UncUnstable;
    if (out.combined > 0) {
        // Largest-remainder rounding in 0.1% units gives an exact displayed
        // total of 100.0%. No division when every contribution is zero.
        double remainder[4]{};
        unsigned total=0;
        for (unsigned i=0;i<out.count;++i) {
            double rel=out.terms[i].contribution/out.combined;
            double share=1000*rel*rel;
            auto &s=out.terms[i].sharePermille;
            s=uint16_t(fmin(1000.,floor(share)));
            remainder[i]=share-s;
            total+=s;
        }
        while (total<1000) {
            unsigned best=0;
            for (unsigned i=1;i<out.count;++i)
                if (remainder[i]>remainder[best]) best=i;
            ++out.terms[best].sharePermille;
            remainder[best]=-1;
            ++total;
        }
        while (total>1000) {
            unsigned best=0;
            for (unsigned i=1;i<out.count;++i)
                if (out.terms[i].sharePermille>out.terms[best].sharePermille) best=i;
            --out.terms[best].sharePermille;
            --total;
        }
    }
    return UncOK;
}
int findParam(const Book &b, const char *name) {
    int i = b.find(name);
    return (i >= 0 && b.rule[i].kind() == Param) ? i : -1;
}
#ifdef __arm__
static double (*packRows(const Book &b))[4] {
    if (!b.rows)
        return nullptr;
    auto *rows = static_cast<double (*)[4]>(calloc(b.rows, sizeof(double[4])));
    if (!rows)
        return nullptr;
    for (unsigned r = 0; r < b.rows; r++)
        for (unsigned c = 0; c < MaxCols; c++)
            rows[r][c] = b.cellAt(r, c);
    return rows;
}
#endif
#ifndef __arm__
struct Series {
    const Book &b;
    unsigned n;
    int toggle;
    bool isExcluded(unsigned r) const { return b.excludedAt(r) != (int(r) == toggle); }
    double value(unsigned r, unsigned c) const { return b.cellAt(r, c); }
};
struct ProbBook {
    const Book &b;
    unsigned n;
    bool dirty;
    bool isExcluded(unsigned r) const { return b.excludedAt(r); }
    double value(unsigned r, unsigned c) const { return b.excludedAt(r) ? NAN : b.cellAt(r, c); }
};
#endif
bool fftPeakEx(const Book &b, unsigned xc, unsigned yc, uint8_t win, double &peakHz, double &peakAmp,
               bool (*stop)()) {
    peakHz = peakAmp = NAN;
    if (xc >= b.width || yc >= b.width || xc == yc || b.rows < 8)
        return false;
#ifdef __arm__
    (void)stop;
    auto *rows = packRows(b);
    if (!rows)
        return false;
    bool ok = fftPeakBridgeEx(b.rows, rows, xc, yc, b.excluded, win, peakHz, peakAmp);
    free(rows);
    return ok;
#else
    unsigned m = 0;
    double scale = 0, prev = 0, firstX = 0, lastX = 0;
    for (unsigned i = 0; i < b.rows; i++) {
        if (b.excludedAt(i))
            continue;
        double x = b.cellAt(i, xc), y = b.cellAt(i, yc);
        if (!isfinite(x) || !isfinite(y))
            return false;
        if (!m)
            firstX = x;
        else if (!(x > prev))
            return false;
        prev = lastX = x;
        scale = fmax(scale, fabs(y));
        m++;
    }
    if (m < 8 || m > 256 || (m & (m - 1)))
        return false;
    double dt = (lastX - firstX) / double(m - 1);
    if (!(dt > 0))
        return false;
    double *a = static_cast<double *>(malloc(2 * m * sizeof(double)));
    if (!a)
        return false;
    auto w = lab_spectrum::Window(win <= 2 ? win : 0);
    unsigned half = m / 2, kept = 0, j = 0;
    double pair[2] = {0, 0};
    for (unsigned i = 0; i < b.rows; i++) {
        if (b.excludedAt(i))
            continue;
        double wt = lab_spectrum::windowWeight(w, kept, m);
        pair[kept & 1] = scale ? (b.cellAt(i, yc) * wt) / scale : 0.0;
        kept++;
        if (!(kept & 1)) {
            a[2 * j] = pair[0];
            a[2 * j + 1] = pair[1];
            unsigned h = half / 2;
            while (h && (j & h)) {
                j ^= h;
                h >>= 1;
            }
            j ^= h;
        }
    }
    unsigned pk = 0;
    auto st = lab_spectrum::computeRealFftInPlace(a, m, scale, stop, &pk);
    bool ok = st == lab_spectrum::Status::OK && pk && a[pk] > 0;
    if (ok) {
        peakHz = (1.0 / double(m) / dt) * pk;
        peakAmp = a[pk];
    }
    free(a);
    return ok;
#endif
}
double peak(const Book &b, bool (*stop)()) {
    double hz = NAN, amp = NAN;
    return fftPeakEx(b, 0, 1, 0, hz, amp, stop) ? hz : NAN;
}
bool fitModel(const Book &b, unsigned xc, unsigned yc, uint8_t model, FitSummary &out, int toggle) {
    memset(&out, 0, sizeof(out));
    if (xc >= b.width || yc >= b.width || xc == yc || model > 6 || !b.rows)
        return false;
#ifdef __arm__
    return fitBookBridge(b, xc, yc, toggle, model, out);
#else
    Series view{b, b.rows, toggle};
    auto f = lab_model::fit(view, xc, yc, lab_model::Model(model));
    if (!f.valid || !f.originalValid)
        return false;
    for (int i = 0; i < 4; i++)
        out.coeff[i] = f.coeff[i];
    out.r2 = f.r2;
    out.rmse = f.rmse;
    out.used = f.used;
    out.model = model;
    out.valid = true;
    return true;
#endif
}
bool linear(const Book &b, Fit &out, int toggle) {
    FitSummary s{};
    if (!fitModel(b, 0, 1, 0, s, toggle))
        return false;
    out = {};
    out.slope = s.coeff[1];
    out.intercept = s.coeff[0];
    out.r2 = s.r2;
    out.rmse = s.rmse;
    out.count = s.used;
    out.model = 0;
    out.fresh = 1;
    return true;
}
bool probTest(const Book &b, uint8_t kind, unsigned c1, unsigned c2, double mu0, double &stat, double &pval,
              double &df, bool (*stop)()) {
    stat = pval = df = NAN;
    if (kind > 4 || c1 >= b.width || !b.rows)
        return false;
#ifdef __arm__
    (void)stop;
    auto *rows = packRows(b);
    if (!rows)
        return false;
    bool ok = probTestBridge(b.rows, rows, b.excluded, kind, c1, c2, mu0, stat, pval, df);
    free(rows);
    return ok;
#else
    auto *inf = static_cast<chance::MeanInference *>(calloc(1, sizeof(chance::MeanInference)));
    if (!inf)
        return false;
    inf->init(chance::MeanInference::Kind(kind));
    inf->pick(c1);
    if (kind == 1 || kind == 2 || kind == 4) {
        if (c2 >= b.width || c2 == c1) {
            free(inf);
            return false;
        }
        inf->pick(c2);
    }
    ProbBook pb{b, b.rows, false};
    bool ok = inf->importFrom(pb, stop);
    if (ok && kind == 4) {
        stat = inf->values[0];
        pval = inf->values[1];
        df = inf->values[2];
    } else if (ok) {
        ok = inf->run(stop, &mu0);
        if (ok) {
            stat = inf->values[0];
            pval = inf->values[1];
            df = inf->values[4];
        }
    }
    free(inf);
    return ok;
#endif
}
double rcGainAt(double r_kohm, double c_nf, double freqHz) {
    if (!(r_kohm > 0 && c_nf > 0 && freqHz > 0))
        return NAN;
    double wrc = 2.0 * study::circuits::pi * freqHz * r_kohm * c_nf * 1e-6;
    if (!isfinite(wrc))
        return NAN;
    double mag = 1.0 / hypot(1.0, wrc);
    return mag > 0 ? 20.0 * log10(mag) : NAN;
}
double gain(double r, double c, double freqHz) {
    return rcGainAt(r, c, freqHz);
}
bool goal(Book &b, Program &p, int input, int output, double target, double lo, double hi,
          study::Answers &answers, bool (*stop)(), unsigned row) {
    if (input < 0 || input >= b.count || output < 0 || output >= b.count || b.rule[input].kind() != Param ||
        !isfinite(target))
        return false;
    answers.reset();
    if (p.external[output])
        return false;
    double low = 0, high = 0;
    if (b.getParamBounds(input, low, high)) {
        lo = fmax(lo, low);
        hi = fmin(hi, high);
    }
    if (!(hi > lo) || !isfinite(lo) || !isfinite(hi))
        return false;
    auto cancelled = [&]() { return stop && stop(); };
    double &parameter = b.rule[input].value, old = parameter;
    auto f = [&](int, double x, double, double &error) {
        parameter = x;
        p.update(b, row);
        Value v = p.values[output];
        error = v.n - target;
        return v.usable() && isfinite(error);
    };
    study::Issue status =
        study::searchX(f, lo, hi, old >= lo && old <= hi ? old : lo + (hi - lo) * .5, answers, cancelled);
    int count = 0;
    if (status == study::Issue::OK)
        for (int i = 0; i < answers.n; i++) {
            double e;
            if (f(0, answers.x[i], 0, e) && fabs(e) <= 1e-9 * (1 + fabs(target))) {
                answers.x[count] = answers.x[i];
                answers.error[count++] = e;
            }
        }
    parameter = old;
    p.update(b, b.cursor.row);
    answers.n = count;
    return count > 0;
}
int findRoots(Book &b, Program &p, int fnSlot, double lo, double hi, study::Answers &answers,
              bool (*stop)(), unsigned row) {
    answers.reset();
    if (fnSlot < 0 || fnSlot >= b.count || b.rule[fnSlot].kind() != Fn ||
        b.rule[fnSlot].aux == 2 || !(hi > lo))
        return 0;
    auto cancelled = [&]() { return stop && stop(); };
    auto f = [&](int, double x, double, double &val) {
        Value v = p.evaluate(b, fnSlot, row, x);
        val = v.n;
        return v.usable() && isfinite(val);
    };
    auto status = study::searchX(f, lo, hi, lo + 0.5 * (hi - lo), answers, cancelled);
    if (status == study::Issue::Stopped || status == study::Issue::Interval) {
        answers.reset();
        return 0;
    }
    double span = hi - lo;
    auto df = [&](int, double x, double, double &slope) {
        double h = study::radius(x, span);
        double l = fmax(lo, x - h), r = fmin(hi, x + h);
        double yl = 0, yr = 0;
        if (!(r > l) || !f(0, l, 0, yl) || !f(0, r, 0, yr))
            return false;
        slope = (yr - yl) / (r - l);
        return isfinite(slope);
    };
    auto *crit = static_cast<study::Answers *>(calloc(1, sizeof(study::Answers)));
    if (crit) {
        status = study::searchX(df, lo, hi, lo + 0.37 * span, *crit, cancelled);
        if (status == study::Issue::Stopped) {
            answers.reset();
        } else if (status == study::Issue::OK) {
            for (int i = 0; i < crit->n; i++) {
                double y = 0, x = crit->x[i];
                // A small nonzero local extremum is not a root. Only an exact
                // numerical witness, checked for an isolated contact by
                // consider(), is allowed on this stationary-point path.
                if (f(0, x, 0, y) && y == 0)
                    study::consider(f, lo, hi, answers, x, 0);
            }
        }
        free(crit);
    }
    if (cancelled())
        answers.reset();
    return answers.n;
}
int cubic(double a, double &left, double &right) {
    if (!isfinite(a) || fabs(a) > 1e8)
        return -1;
    if (a == 32. / 27.) {
        left = right = .75;
        return 1;
    }
    if (fabs(a - 32. / 27.) < 1e-12)
        return -1;
    if (a > 32. / 27.)
        return 0;
    double m = a > 1. / 6 ? sqrt(2 / (3 * a)) : 2;
    auto half = [&](double l, double h, bool rising) {
        for (int i = 0; i < 44; i++) {
            double x = (l + h) / 2;
            if (((a * x * x - 2) * x + 1 > 0) == rising)
                h = x;
            else
                l = x;
        }
        return (l + h) / 2;
    };
    left = half(0, m, false);
    if (a < .375)
        return 1;
    right = half(m, 2, true);
    return 2;
}
bool cubicModel(const Book &b) {
    int f = b.find("f"), a = findParam(b, "a");
    return f >= 0 && a >= 0 && b.rule[f].kind() == Fn && !strcmp(b.rule[f].expr, "a*x^3-2*x+1");
}
bool rcModel(const Book &b) {
    int r = findParam(b, "R"), c = findParam(b, "C");
    if (r < 0 || c < 0 || strcmp(b.rule[r].unit, "kOhm") || strcmp(b.rule[c].unit, "nF"))
        return false;
    int tol = findParam(b, "tol");
    int tolC = findParam(b, "tolC");
    int tolR = findParam(b, "tolR");
    if (tol >= 0 && !strcmp(b.rule[tol].unit, "%"))
        return true;
    return tolC >= 0 && tolR >= 0 && !strcmp(b.rule[tolC].unit, "%") && !strcmp(b.rule[tolR].unit, "%");
}
bool rcCorners(double r_kohm, double c_nf, double r_tol_pct, double c_tol_pct, double &low, double &high) {
    if (!(r_kohm > 0 && c_nf > 0 && r_tol_pct >= 0 && r_tol_pct < 100 && c_tol_pct >= 0 && c_tol_pct < 100))
        return false;
    const double nominal = 1e6 / (2 * study::circuits::pi * r_kohm * c_nf);
    low = nominal / ((1.0 + r_tol_pct * .01) * (1.0 + c_tol_pct * .01));
    high = nominal / ((1.0 - r_tol_pct * .01) * (1.0 - c_tol_pct * .01));
    return low > 0 && isfinite(high);
}
bool corners(double r, double c, double tol, double &low, double &high) {
    return rcCorners(r, c, 1.0, tol, low, high);
}
bool e24MatchOhm(double targetOhm, E24Suggestion &out) {
    study::circuits::E24Match m{};
    out = {};
    if (!study::circuits::matchE24(targetOhm, m))
        return false;
    out = {m.single, m.singleErr, m.sA, m.sB, m.sVal, m.sErr,
           m.pA,     m.pB,        m.pVal, m.pErr, m.hasSingle, m.hasSeries, m.hasParallel};
    return true;
}
bool e24MatchFc(double targetHz, double c_nf, E24Suggestion &out) {
    out = {};
    if (!(targetHz > 0 && c_nf > 0))
        return false;
    double targetOhm = 1e9 / (2.0 * study::circuits::pi * targetHz * c_nf);
    return e24MatchOhm(targetOhm, out);
}
double e24(double capacitance, double targetHz) {
    E24Suggestion match{};
    if (!e24MatchFc(targetHz, capacitance, match) || !match.hasSingle)
        return NAN;
    return match.single / 1000.0;
}
double normal(double z) {
    if (!isfinite(z))
        return NAN;
#ifdef __arm__
    return 0.5 * erfc(-z * 0.70710678118654752440);
#else
    chance::Distribution d{};
    chance::Tails t;
    return d.normal(z, t) ? t.lower : NAN;
#endif
}
double det(const Book &b, unsigned row) {
    if (row >= b.rows || b.width < 4)
        return NAN;
    return b.cellAt(row, 0) * b.cellAt(row, 3) - b.cellAt(row, 1) * b.cellAt(row, 2);
}
// Inline <=5x5 operations share compact layout, finite checks and row
// equilibration. A common physical scale (e.g. pF vs F) is not a rank test.
// Heap workspaces keep the ARM UI frame small.
static bool normalizeMatrix(const InlineMatrix &m, double *a, unsigned width, int (&exp)[MaxMatDim]) {
    for (unsigned r = 0; r < m.rows; ++r) {
        double scale = 0;
        for (unsigned c = 0; c < m.cols; ++c) {
            const double v = m.values[r * m.cols + c];
            if (!isfinite(v)) return false;
            scale = fmax(scale, fabs(v));
        }
        exp[r] = 0;
        frexp(scale, &exp[r]);
        for (unsigned c = 0; c < m.cols; ++c) {
            const double v = m.values[r * m.cols + c];
            const double normalized = ldexp(v, -exp[r]);
            if (v != 0 && normalized == 0) return false;
            a[r * width + c] = normalized;
        }
    }
    return true;
}
// Exact fraction-free elimination for common integer workbooks. For
// |a_ij|<=64, all order<=4 minors are <=16*64^4=2^28 (Hadamard);
// the two products and their difference fit signed 64 bits. The actual
// determinant (order<=5) is below 2^36, exactly representable as double.
// This is a domain bound, not an example-specific tolerance.
static bool exactSmallRank(const InlineMatrix &m, unsigned &rank, double &det) {
    int64_t a[MaxMatDim*MaxMatDim];
    const unsigned rows = m.rows, cols = m.cols;
    for (unsigned i = 0; i < rows*cols; ++i) {
        const double v = m.values[i];
        if (!isfinite(v) || fabs(v) > 64 || v != floor(v)) return false;
        a[i] = int64_t(v);
    }
    rank = 0;
    int sign = 1;
    int64_t prev = 1, pivot = 0;
    for (unsigned c = 0; c < cols && rank < rows; ++c) {
        unsigned p = rank;
        while (p < rows && a[p*cols+c] == 0) ++p;
        if (p == rows) continue;
        if (p != rank) {
            for (unsigned j = c; j < cols; ++j) {
                const int64_t t = a[p*cols+j]; a[p*cols+j] = a[rank*cols+j]; a[rank*cols+j] = t;
            }
            sign = -sign;
        }
        pivot = a[rank*cols+c];
        for (unsigned i = rank + 1; i < rows; ++i) {
            for (unsigned j = c + 1; j < cols; ++j) {
                const int64_t numerator = pivot*a[i*cols+j] - a[i*cols+c]*a[rank*cols+j];
                if (numerator % prev) return false; // unexpected non-exact division, fail closed
                a[i*cols+j] = numerator / prev;
            }
            a[i*cols+c] = 0;
        }
        prev = pivot;
        ++rank;
    }
    det = rows == cols && rank == rows ? sign*double(pivot) : 0.0;
    return true;
}
static void columnScales(const double *a, unsigned rows, unsigned cols, unsigned width,
                         double (&scale)[MaxMatDim]) {
    for (unsigned c = 0; c < cols; ++c) {
        scale[c] = 0;
        for (unsigned r = 0; r < rows; ++r) scale[c] = fmax(scale[c],fabs(a[r*width+c]));
    }
}
static bool uncertainPivot(double pivot, double scale) {
    // Relative to row-equilibrated original column units, rather than an
    // absolute physical-unit cutoff. An unresolved nonzero pivot cannot
    // establish non-singularity: refuse instead of fabricating det != 0.
    return pivot != 0 && scale > 0 && fabs(pivot)/scale < 0x1p-48;
}
static unsigned largestPivot(const double *a, unsigned rows, unsigned width, unsigned col, unsigned first) {
    unsigned p = first;
    for (unsigned r = first + 1; r < rows; ++r)
        if (fabs(a[r * width + col]) > fabs(a[p * width + col])) p = r;
    return p;
}
static void swapRows(double *a, unsigned width, unsigned i, unsigned j) {
    if (i != j)
        for (unsigned c = 0; c < width; ++c) {
            const double t = a[i * width + c];
            a[i * width + c] = a[j * width + c];
            a[j * width + c] = t;
        }
}
static bool gaussJordan(double *a, unsigned rows, unsigned cols, unsigned width, unsigned &rank,
                        int expectedRank = -1) {
    double scale[MaxMatDim];
    columnScales(a, rows, cols, width, scale);
    rank = 0;
    for (unsigned col = 0; col < cols && rank < rows; ++col) {
        const unsigned pivot = largestPivot(a, rows, width, col, rank);
        const double d = a[pivot * width + col];
        if (!isfinite(d)) return false;
        if (d == 0) continue;
        if (uncertainPivot(d, scale[col])) {
            if (expectedRank < 0) return false;
            // Within the exact integer domain, nonzero fraction-free
            // pivots cannot fall at this relative binary64 noise scale.
            for (unsigned r = rank; r < rows; ++r) a[r*width+col] = 0;
            continue;
        }
        swapRows(a, width, rank, pivot);
        for (unsigned c = col; c < width; ++c) {
            a[rank * width + c] /= d;
            if (!isfinite(a[rank * width + c])) return false;
        }
        a[rank * width + col] = 1;
        for (unsigned r = 0; r < rows; ++r) {
            if (r == rank) continue;
            const double f = a[r * width + col];
            for (unsigned c = col + 1; c < width; ++c) {
                a[r * width + c] -= f * a[rank * width + c];
                if (!isfinite(a[r * width + c])) return false;
            }
            a[r * width + col] = 0;
        }
        ++rank;
    }
    if (expectedRank >= 0) {
        if (rank != unsigned(expectedRank)) return false;
        for (unsigned r = rank; r < rows; ++r)
            for (unsigned c = 0; c < cols; ++c) a[r*width+c] = 0;
    }
    return true;
}
bool matDet(const InlineMatrix &m, double &out) {
    out = NAN;
    if (!m.rows || m.rows != m.cols || m.rows > MaxMatDim) return false;
    unsigned exactRank = 0;
    if (exactSmallRank(m, exactRank, out)) return true;
    const unsigned n = m.rows;
    auto *a = static_cast<double *>(malloc(n*n*sizeof(double)));
    if (!a) return false;
    int ex[MaxMatDim];
    bool ok = normalizeMatrix(m, a, n, ex);
    double scale[MaxMatDim];
    if (ok) columnScales(a, n, n, n, scale);
    int exponent = 0;
    double mantissa = 1;
    if (ok) for (unsigned r = 0; r < n; ++r) exponent += ex[r];
    for (unsigned k = 0; k < n && ok; ++k) {
        const unsigned p = largestPivot(a, n, n, k, k);
        const double pivot = a[p*n+k];
        if (!isfinite(pivot) || uncertainPivot(pivot, scale[k])) { ok = false; break; }
        if (pivot == 0) { mantissa = 0; break; }
        if (p != k) { swapRows(a, n, k, p); mantissa = -mantissa; }
        int e = 0, e2 = 0;
        mantissa *= frexp(pivot, &e);
        mantissa = frexp(mantissa, &e2);
        exponent += e + e2;
        for (unsigned r = k + 1; r < n; ++r) {
            const double f = a[r*n+k] / pivot;
            for (unsigned c = k + 1; c < n; ++c) {
                a[r*n+c] -= f*a[k*n+c];
                if (!isfinite(a[r*n+c])) ok = false;
            }
        }
    }
    free(a);
    if (!ok) return false;
    const double d = ldexp(mantissa, exponent);
    if (!isfinite(d) || (mantissa != 0 && d == 0)) return false;
    out = d == 0 ? 0.0 : d;
    return true;
}
bool matInv(const InlineMatrix &m, InlineMatrix &out) {
    if (!m.rows || m.rows != m.cols || m.rows > MaxMatDim) return false;
    const unsigned n = m.rows, w = 2*n;
    auto *aug = static_cast<double *>(calloc(n*w,sizeof(double)));
    if (!aug) return false;
    int ex[MaxMatDim];
    bool ok = normalizeMatrix(m, aug, w, ex);
    for (unsigned r = 0; r < n; ++r) aug[r*w+n+r] = 1;
    unsigned rank = 0;
    ok = ok && gaussJordan(aug, n, n, w, rank) && rank == n;
    if (ok) {
        // A' = D*A, so A^-1 = A'^-1*D. Apply each original
        // row's scale to the corresponding inverse column.
        for (unsigned r = 0; r < n && ok; ++r)
            for (unsigned c = 0; c < n; ++c) {
                const double v = aug[r*w+n+c], z = ldexp(v,-ex[c]);
                if (!isfinite(z) || (v != 0 && z == 0)) { ok = false; break; }
                aug[r*w+n+c] = z;
            }
    }
    if (ok) {
        const uint8_t slot = m.slot;
        memset(&out,0,sizeof out);
        out.rows = out.cols = uint8_t(n);
        out.slot = slot;
        for (unsigned r = 0; r < n; ++r)
            memcpy(out.values+r*n,aug+r*w+n,n*sizeof(double));
    }
    free(aug);
    return ok;
}
bool matRref(const InlineMatrix &m, InlineMatrix &out) {
    if (!m.rows || !m.cols || m.rows > MaxMatDim || m.cols > MaxMatDim) return false;
    const unsigned rows = m.rows, cols = m.cols;
    auto *a = static_cast<double *>(malloc(rows*cols*sizeof(double)));
    if (!a) return false;
    int ex[MaxMatDim];
    unsigned rank = 0;
    unsigned expected = 0;
    double det = NAN;
    const bool exact = exactSmallRank(m, expected, det);
    bool ok = normalizeMatrix(m, a, cols, ex) &&
              gaussJordan(a, rows, cols, cols, rank, exact ? int(expected) : -1);
    if (ok) {
        const uint8_t slot = m.slot;
        memset(&out,0,sizeof out);
        out.rows = uint8_t(rows); out.cols = uint8_t(cols); out.slot = slot;
        memcpy(out.values,a,rows*cols*sizeof(double));
    }
    free(a);
    return ok;
}
bool matSolve(const InlineMatrix &m, const double *rhs, unsigned rhsLen, double *sol) {
    if (!rhs || !sol || !m.rows || m.rows != m.cols || m.rows > MaxMatDim || rhsLen < m.rows) return false;
    const unsigned n = m.rows, w = n+1;
    auto *a = static_cast<double *>(malloc(n*w*sizeof(double)));
    if (!a) return false;
    int ex[MaxMatDim];
    bool ok = normalizeMatrix(m,a,w,ex);
    for (unsigned r = 0; r < n && ok; ++r) {
        a[r*w+n] = ldexp(rhs[r],-ex[r]);
        ok = isfinite(a[r*w+n]) && (rhs[r] == 0 || a[r*w+n] != 0);
    }
    unsigned rank = 0;
    ok = ok && gaussJordan(a,n,n,w,rank) && rank == n;
    if (ok)
        for (unsigned r = 0; r < n; ++r) sol[r] = a[r*w+n];
    free(a);
    return ok;
}
} // namespace sheet
