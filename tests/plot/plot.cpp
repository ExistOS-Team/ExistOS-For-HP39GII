#include "../../System/applications/user/calc/CalcPlotAnalysis.h"
#include "../../System/applications/user/calc/CalcPlotRpn.h"
#include "../../System/applications/user/calc/CalcPlotRoot.h"
#include "../../System/applications/user/calc/CalcPlotInverse.h"
#include "../../System/applications/user/calc/CalcPlotSlope.h"
#include "../../System/applications/user/calc/CalcPlotIntegral.h"
#include <cassert>
#include <chrono>
#include <string>
#include "../../System/applications/user/calc/CalcPlotRange.h"

struct Program {
    uint8_t op[128];
    uint8_t arg[128];
    double consts[24];
    int len, const_count;
    bool parse(const char *raw, bool implicit) {
        char work[CALC_EXPR_MAX + 5];
        bool mode;
        if (!preparePlotEquation(raw, work, sizeof(work), &mode) || mode != implicit)
            return false;
        RpnCompiler compiler{};
        compiler.p = work;
        compiler.out_op = op;
        compiler.out_arg = arg;
        compiler.out_consts = consts;
        compiler.max_ops = 128;
        compiler.max_consts = 24;
        compiler.allow_y = mode;
        bool ok = compiler.parseAll();
        len = compiler.len;
        const_count = compiler.const_cnt;
        return ok;
    }
};

static void testAnalyticSlope() {
    Program p;
    auto slope = [&](double x, bool deg, double &y, double &d) {
        return calcRpnSlope(p.op, p.arg, p.consts, p.const_count, p.len, x, deg, y, d);
    };
    unsigned checks = 0;
    auto check = [&](double x, bool deg, double ref) {
        double y, d, ordinary;
        assert(slope(x, deg, y, d));
        assert(evalRpnProgram(p.op, p.arg, p.consts, p.len, x, 0, deg, &ordinary));
        assert(plotDoubleBits(y) == plotDoubleBits(ordinary));
        assert(std::fabs(d-ref) <= 1e-12 * std::max(1.0, std::fabs(ref)));
        ++checks;
    };
    for (bool deg : {false, true}) {
        double k = deg ? M_PI/180.0 : 1.0;
        assert(p.parse("sin(3*x)*cos(x)+1e15", false));
        for (int i=-256; i<=256; ++i) {
            const double x = i/32.0;
            check(x, deg, k*(3*cos(3*x*k)*cos(x*k)-sin(3*x*k)*sin(x*k)));
        }
        assert(p.parse("exp(-x^2/2)-x^3+1e15", false));
        for (int i=-256; i<=256; ++i) {
            const double x = i/32.0;
            check(x, deg, -x*exp(-x*x/2)-3*x*x);
        }
        assert(p.parse("x", false));
        check(-0.0, deg, 1);
        assert(p.parse("sin(99999*x)", false));
        check(0, deg, k*99999);
    }
    // Analytic slope and graph value use identical degree reduction.
    assert(p.parse("sin(x)",false)); check(90,true,0); check(180,true,-M_PI/180.);
    assert(p.parse("cos(x)",false)); check(90,true,-M_PI/180.);
    double y = 7, d = 8;
    for (auto expr : {"abs(x)", "1/x", "1/(x^2+1)", "sqrt(x)", "ln(x)", "tan(x)",
                      "x^x", "x/0", "exp(1000*x)", "x/1e-300*1e300"}) {
        assert(p.parse(expr, false));
        assert(!slope(2, false, y, d));
    }
    assert(p.parse("exp(x)", false) && !slope(-1000, false, y, d));
    assert(p.parse("x", false) && !slope(NAN, false, y, d));
    p.len = 1;
    for (auto op : {OP_VAR_Y, OP_SIN, OP_ADD, OP_CONST}) {
        p.op[0] = op;
        p.arg[0] = 255;
        assert(!slope(0, false, y, d));
    }
    for (int n : {16, 17}) {
        p.len = n*2-1;
        memset(p.op, OP_VAR_X, n);
        memset(p.op+n, OP_ADD, n-1);
        if (n == 16) check(0.5, false, 16);
        else assert(!slope(0.5, false, y, d));
    }
    assert(y == 7 && d == 8);
    auto corner = [](double x, double &f) { f = 1e15 + fabs(x); return true; };
    assert(!CalcMeasure(corner).slope(0, 13, d, y));
    // Trace and its two copy actions must agree: no resolved change or
    // persistent mismatch of left and right -> no export. A horizontal
    // tangent with resolved symmetric samples, on the other hand, is valid.
    auto stationary = [](double x,double &v){ v=1./(1.+x*x); return true; };
    auto flat = [](double x,double &v){ v=1.+1e-15*fabs(x); return true; };
    auto small = [](double x,double &v){ v=x+1e-7*fabs(x); return true; };
    auto vanished = [](double x,double &v){ v=exp(x); return true; };
    auto rational = [](double x,double &v){ v=(x-1)/(x+1); return true; };
    assert(CalcMeasure(stationary).slope(0, 13, d, y, true) && d==0. && y==1.);
    assert(!CalcMeasure(flat).slope(0, 13, d, y, true));
    assert(!CalcMeasure(small).slope(0, 13, d, y, true));
    assert(!CalcMeasure(vanished).slope(-1000., 13, d, y, true));
    assert(!CalcMeasure(stationary).slope(0, 1e-315, d, y, true));
    assert(!CalcMeasure(stationary).slope(0, 1e-14, d, y, true));
    assert(!CalcMeasure(stationary).slope(0, NAN, d, y, true));
    unsigned stable=0;
    for (int n=-64; n<=512; ++n) {
        double x=n/128.;
        assert(CalcMeasure(rational).slope(x, 13, d, y, true));
        assert(std::fabs(d-2./((x+1.)*(x+1.)))<1e-9);
        ++stable;
    }
    printf("PASS %u tangent checks: sampled derivatives, cusp and resolution guards\n",stable);
    printf("PASS %u RPN smooth slopes, values bit-identical, unresolved corner rejected\n", checks);
}

static void testIntegral() {
    int verified=0, refused=0, max_calls=0;
    auto run=[&](const char *expr, double a, double b, double ref,
                 bool degrees=false, int cancel=0) {
        Program p;
        assert(p.parse(expr,false));
        CalcPlotIntegral fn{p.op,p.arg,p.consts,p.len,p.const_count,degrees};
        double answer=-54321;
        int calls=0;
        const auto status=fn.integrate(a,b,[&](){ return ++calls==cancel; },answer);
        assert(calls<=2+15*CalcPlotIntegral::MAX_PANELS);
        max_calls=std::max(calls,max_calls);
        if (cancel || !std::isfinite(ref)) {
            assert(status!=INTEGRAL_OK && answer==-54321);
            if (cancel) assert(calls==cancel);
            ++refused;
        } else {
            if (status!=INTEGRAL_OK || !(fabs(answer-ref)<=1e-10*(1+fabs(ref))))
                fprintf(stderr,"Integral %s [%.17g..%.17g] status %d: %.17g vs %.17g (%d samples)\n",
                        expr,a,b,(int)status,answer,ref,calls);
            assert(status==INTEGRAL_OK && std::isfinite(answer));
            assert(std::fabs(answer-ref)<=1e-10*(1+fabs(ref)));
            if (ref!=0 && fabs(ref)<1e-10) assert(fabs(answer/ref-1)<1e-10);
            ++verified;
        }
        return calls;
    };
    for (int i=0;i<512;++i) {
        const double a=-6+i/64.0, b=a+(1+i%31)/16.0;
        auto poly=[](double x){ return x*x*x/3-x*x+3*x; };
        auto wave=[](double x){ return -cos(3*x)/3+sin(2*x)/2; };
        run("x^2-2*x+3",a,b,poly(b)-poly(a));
        run("sin(3*x)+cos(2*x)",b,a,wave(a)-wave(b));
        run("1/(1+x^2)",a,b,atan(b)-atan(a));
        run("exp(x)",b,a,exp(a)-exp(b));
    }
    assert(run("x^2",0,1,1./3.)==17);
    run("x^4",-2,2,64./5.);
    run("x^7",0,1,.125);
    run("sin(x)",0,180,360/M_PI,true);
    run("sin(x)",0,2*M_PI,0);
    run("abs(x-.123)",0,1,0.5-.123+.123*.123);
    run("sqrt(x)",0,1,2./3.);
    run("sqrt(1-x^2)",-1,1,M_PI/2);
    run("1/(x+1e-6)",0,1,log(1000001.0));
    run("ln(x+1)",0,1,2*log(2.0)-1);
    run("1e-20*x",0,1,5e-21);
    run("1e-310",0,1e-20,NAN);
    run("x",1,1,0);
    run("1/x",0,0,NAN);
    run("1/x^2",-1,1,NAN);
    run("sqrt(x)",-1,1,NAN);
    run("x",1,std::nextafter(1.,2.),NAN);
    run("x",-1e308,1e308,NAN);
    for (auto f : {"1/(x-.5)", "1/(x-.50000000001)", "1/(x-.125)^2",
                   "1/sin(3*x-.123)", "1/sqrt((x-.123)^2)", "tan(x)", "x^x",
                   "exp(-1e8*(x-.123)^2)", "sin(2048*pi*x)", "cos(256*pi*x)"})
        run(f,0,1,NAN);
    for (int i=1;i<64;++i) {
        char f[64];
        snprintf(f,sizeof f,"1/(x-%.17g)", (i+.12345)/64.);
        run(f,0,1,NAN); // not on a quadrature node
    }
    run("1e15*x+1",-1,1,NAN);
    run("1/(1+1e8*(x-.123)^2)",0,1,(atan(8770.)+atan(1230.))/1e4);
    run("exp(-1e4*(x-.123)^2)",0,1,sqrt(M_PI)/100);
    for (int stop : {1,2,3,8,17,32,73})
        run("sqrt(x)",0,1,NAN,false,stop);
    printf("PASS %d signed integrals, %d refusals/cancels; max %d evaluations\n",verified,refused,max_calls);
}

static volatile unsigned checksum;
static double bench(const CalcRpnImplEvalFn &eval, bool cached) {
    CalcPlotData out;
    auto t = std::chrono::steady_clock::now();
    for (int i = 0; i < 300; ++i) {
        double xmax = 6.5 + 0.001*i;
        if (cached) rasterizeRpnField(eval, CalcNeverAbortFn{}, -6.5, xmax, -2.5, 2.5, &out);
        else rasterizeImplicitField(eval, CalcNeverAbortFn{}, -6.5, xmax, -2.5, 2.5, 64, 24, &out);
        checksum += out.implicit_bits[i];
    }
    return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now()-t).count()/300;
}

// Full-scan oracle from bb78f4c. Do not use production pruning here.
template<class Evaluate>
bool scanAllRoots(Evaluate evaluate, double x_min, double x_max, double near_x,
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

// Compare the cursor-first solver to a full left-to-right scan, including
// exact samples, ties, gaps, poles, clipping and off-window cursor positions.
static void testMeasurements() {
    CalcPlotData grid;
    grid.x_min = -6.5;
    grid.x_max = 6.5;
    grid.valid = grid.used_fast_rpn = true;
    grid.count = 256;
    auto point = [&](int i) { return grid.x_min + 13.0 / 255 * i; };
    int calls = 0, rejects = 0;
    double x, y, slope;
    for (int i = 0; i < 4096; ++i) {
        const double centre = ((i * 1583) % 4093 - 2046) / 281.0;
        bool minimum = i % 2 == 0;
        const double k = (minimum ? 1 : -1) * (1 + i % 17);
        auto curve = [&](double q, double &out) {
            ++calls;
            out = k * (q - centre) * (q - centre);
            return true;
        };
        for (int j = 0; j < 256; ++j) {
            double v;
            curve(point(j), v);
            grid.samples.y[j] = static_cast<float>(v);
        }
        calls -= 256;
        const CalcMeasure m(curve);
        const double exact = std::min(6.5, std::max(-6.5, centre));
        assert(m.extreme(-6.5, 6.5, minimum, &grid, x, y));
        assert(std::fabs(x - exact) < 1e-8);
        assert(std::fabs(y - k*(exact-centre)*(exact-centre)) < 1e-10);
        assert(m.slope(0.123, 13, slope, y));
        assert(std::fabs(slope - 2*k*(0.123-centre)) < 1e-7);
        if (i < 256) {
            // Deliberately unaligned poles, including a one-sided divergence
            // and a same-sign pole. No valid maximum in the open interval.
            const double pole = (i - 128) / 53.123;
            auto singular = [&](double q, double &z) {
                z = 1.0 / (q - pole);
                if (i % 2) z *= z;
                return std::isfinite(z);
            };
            for (int j = 0; j < 256; ++j) {
                double v;
                singular(point(j), v);
                grid.samples.y[j] = (float)v;
            }
            if (!CalcMeasure(singular).extreme(-6.5, 6.5, false, &grid, x, y)) ++rejects;
        }
    }
    printf("PASS 4096 measured extrema and slopes: %d samples; rejected %d/256 poles\n",
           calls, rejects);
    assert(calls < 4096 * 62 && rejects == 256);
    auto cusp = [](double q, double &v) { v = std::fabs(q); return true; };
    auto vertical = [](double q, double &v) { v = std::cbrt(q); return true; };
    auto cube = [](double q, double &v) { v = q*q*q; return true; };
    auto pole = [](double q, double &v) { v = 1 / q; return true; };
    auto sine = [](double q, double &v) { v = std::sin(q); return true; };
    auto domain = [](double q, double &v) { v = std::sqrt(q-0.123); return q >= 0.123; };
    auto flat = [](double, double &v) { v = 7; return true; };
    auto lifted = [](double q, double &v) { v = 1e9 + (q-.123)*(q-.123); return true; };
    assert(!CalcMeasure(cusp).slope(0, 13, slope, y));
    assert(!CalcMeasure(vertical).slope(0, 13, slope, y));
    assert(!CalcMeasure(pole).slope(0, 13, slope, y));
    assert(!CalcMeasure(domain).slope(0.123, 13, slope, y));
    assert(!CalcMeasure(sine).slope(1e200, INFINITY, slope, y));
    assert(CalcMeasure(cube).slope(0, 13, slope, y) && std::fabs(slope) < 1e-12);
    assert(CalcMeasure(sine).slope(0.123, 13, slope, y) && std::fabs(slope-std::cos(.123)) < 1e-9);
    assert(CalcMeasure(sine).slope(0, 1e-13, slope, y) && std::fabs(slope-1) < 1e-9);
    assert(CalcMeasure(domain).extreme(-6.5, 6.5, true, nullptr, x, y) && std::fabs(x-.123) < 1e-8);
    assert(CalcMeasure(flat).extreme(-6.5, 6.5, true, nullptr, x, y) && x == -6.5 && y == 7);
    for (int j = 0; j < 256; ++j) {
        double v;
        lifted(point(j), v);
        grid.samples.y[j] = static_cast<float>(v);
    }
    assert(CalcMeasure(lifted).extreme(-6.5, 6.5, true, &grid, x, y) && std::fabs(x-.123) < .001);
    assert(!CalcMeasure(flat).extreme(-1e308, 1e308, true, nullptr, x, y));
    assert(!CalcMeasure(domain).extreme(-5, -3, true, nullptr, x, y));
}

static void testDirectRoots() {
    unsigned calls=0;
    auto check=[&](const char *text, double target, double near, double expected,
                   double lo=-6.5, double hi=6.5) {
        Program p{};
        assert(p.parse(text,false));
        CalcPlotInverse expr{p.op,p.arg,p.consts,p.len};
        CalcRootPoint result{123,456,789};
        unsigned probes=0;
        auto evaluate=[&](CalcRootPoint &r) {
            ++probes;
            if (!evalRpnProgram(p.op,p.arg,p.consts,p.len,r.x,0,false,&r.y)) return false;
            r.residual=r.y-target;
            return true;
        };
        bool found=expr.solve(target,lo,hi,near,evaluate,result);
        assert(probes<=2);
        calls+=probes;
        if (std::isnan(expected)) {
            assert(!found && result.x==123 && result.y==456);
        } else {
            assert(found && result.x==expected && result.y==target && result.residual==0);
        }
    };
    check("(x-0.123)^2",0,0,.123);
    check("(x-0.123)^4",0,0,.123);
    check("2-3*abs(x-0.123)",2,0,.123);
    check("sqrt(x+2)",0,3,-2);
    check("sqrt(1-x^2)",0,0,-1);
    check("sqrt(1-x^2)",2,0,NAN);
    check("sqrt(x-0.125)",-0.5,0,NAN);
    check("sqrt(x-0.125)",0.5,0,0.375);
    check("x*(0*x)",0,0,NAN);
    check("(x-0.123)^2+(x-0.124)^2",0,0,NAN);
    check("-(x+1)^3",0,0,-1);
    check("2*(x+1)/3",2,-6,2);
    check("1.25-x",0,0,1.25);
    check("(x-0.25)^2",.25,.25,-.25);
    check("(x-0.25)^2",.25,1,.75);
    check("abs(x)",2,0,-2);
    check("(x-1)*(x-2)",0,1e300,2,0,1e300);
    check("(x-1)*(x-2)",0,-1e300,1,-1e300,3);
    check("(x-0.5)*(x+0.5)",0,1,.5,.5,3);
    check("(x-0.5)*(x+0.5)",0,0,-.5,-.5,.5);
    check("x-1",0,0,NAN,1.01,2);
    check("x-1",0,NAN,NAN);
    check("x-1",0,0,NAN,-1e308,1e308);
    for (const char *text:{"(x-0.123)^2+1e-20","0*x","abs(x)+1e-20",
                           "1/(x-0.123)","0/(x-0.123)","x/(x+1)","x^(-2)",
                           "x^2-2","x^2+1","(x-1)*(x+1)*x","(x^2-1)^2-1",
                           "sin(x)","floor(x)","(x-1)/0","x/(3-3)"})
        check(text,0,0,NAN);
    // Do not claim a partial proof if a second in-window branch fails.
    Program p{};
    assert(p.parse("(x+1)*(x-1)",false));
    CalcPlotInverse expr{p.op,p.arg,p.consts,p.len};
    CalcRootPoint sentinel{123,456,789};
    for (int bad:{0,1,2}) {
        int n=0;
        auto fail=[&](CalcRootPoint &r) {
            r.residual=0;
            if (++n==1) return true;
            if (bad==1) r.residual=1e-300;
            if (bad==2) r.y=NAN;
            return bad!=0;
        };
        assert(!expr.solve(0,-2,2,-1,fail,sentinel));
        assert(n==2 && sentinel.x==123);
    }
    for (int i=0;i<4096;++i) {
        double a=((i*79)%481-240)/32., b=((i*101)%961-480)/64.;
        double q=((i*23)%4097-2048)/256.;
        char text[112];
        snprintf(text,sizeof(text),"(x-(%.12g))^2*(x-(%.12g))",a,b);
        double best=NAN;
        for (double v:{a,b}) if (std::fabs(v)<=6.5 && (std::isnan(best) ||
            std::fabs(v-q)<std::fabs(best-q) ||
            (std::fabs(v-q)==std::fabs(best-q) && v<best))) best=v;
        check(text,0,q,best);
    }
    printf("Direct roots: 4096 paired cases + boundaries, %u checks, no partial commits\n",calls);
}

static void testRoots() {
    unsigned calls_old = 0, calls_new = 0;
    for (int i = 0; i < 2048; ++i) {
        const double a = ((47*i) % 321 - 160) / 31.0;
        const double b = ((31*i) % 139 - 69) / 11.0;
        const double near_x = ((71*i) % 513 - 256) / 32.0;
        auto f = [&](CalcRootPoint &p) {
            const double x = p.x;
            p.y = x + 1.0;
            switch (i % 8) {
            case 0: p.residual = x-a; break;
            case 1: p.residual = (x-a)*(x-b); break;
            case 2: p.residual = std::sin(x*9+a); break;
            case 3: if (x == b) return false; p.residual = (x-a)/(x-b); break;
            case 4: if (x < a) return false; p.residual = std::sqrt(x-a)-b; break;
            case 5: p.residual = x*x + 1; break;
            case 6: p.residual = (x+6)*(x-6); break;
            default: p.residual = x < a ? -1 : 1;
            }
            return true;
        };
        CalcRootPoint old{}, fast{};
        const bool before = scanAllRoots([&](CalcRootPoint &p) { ++calls_old; return f(p); },
                                         -6, 6, near_x, old);
        const bool after = findCalcRoot([&](CalcRootPoint &p) { ++calls_new; return f(p); },
                                        -6, 6, near_x, fast);
        assert(before == after);
        if (before) assert(old.x == fast.x && old.y == fast.y && old.residual == fast.residual);
    }
    assert(calls_new < calls_old);
    printf("PASS 2048 nearest roots, identical results, evaluator calls %u -> %u\n",
           calls_old, calls_new);
    CalcRootPoint point{};
    int count = 0;
    auto zero = [&](CalcRootPoint &p) { ++count; p.residual = p.x; return true; };
    assert(findCalcRoot(zero, -1, 1, 0, point) && point.x == 0 && count == 1);
    auto pair = [](CalcRootPoint &p) { p.residual = p.x*p.x - 1; return true; };
    assert(findCalcRoot(pair, -2, 2, 0, point) && point.x == -1);
    auto close = [](CalcRootPoint &p) { p.residual = (p.x + 0.01) * (p.x - 0.002); return true; };
    assert(findCalcRoot(close, -1, 1, 0.001, point) && std::fabs(point.x-0.002) < 1e-7);
    auto pole = [](CalcRootPoint &p) { p.residual = 1 / (p.x-0.123); return true; };
    assert(!findCalcRoot(pole, -1, 1, 0, point));
    assert(!findCalcRoot(zero, -1e308, 1e308, 0, point));
    assert(!findCalcRoot(zero, -1, 1, NAN, point));
}

static void scanAutoYRange(CalcPlotData &data, float *sort_scratch) {
    const int max_n = std::min(data.count, CALC_PLOT_MAX_SAMPLES);
    const float *y = data.samples.y;
    float *vals = sort_scratch;
    bool ascending = true, descending = true;
    int n = 0;
    for (int i = 0; i < max_n; i++) {
        if (std::isfinite(y[i]) && fabsf(y[i]) < 1e12f) {
            if (n > 0) {
                ascending &= vals[n - 1] <= y[i];
                descending &= vals[n - 1] >= y[i];
            }
            vals[n++] = y[i];
        }
    }

    if (n == 0) {
        data.y_min_auto = -5.0f;
        data.y_max_auto = 5.0f;
        return;
    }

    if (!ascending) {
        if (descending) std::reverse(vals, vals + n);
        else std::sort(vals, vals + n);
    }

    float raw_min = vals[0];
    float raw_max = vals[n - 1];
    float q1 = vals[n / 4];
    float q3 = vals[(3 * n) / 4];
    float iqr = q3 - q1;

    float lo = raw_min;
    float hi = raw_max;
    /* Protect against vertical asymptotes (tan(x), 1/x) flattening the view */
    if (n >= 16 && iqr > 1e-5f && (raw_max - raw_min) > 4.0f * iqr) {
        lo = vals[n / 20];
        hi = vals[n - 1 - (n / 20)];
        float fence_lo = q1 - 2.5f * iqr;
        float fence_hi = q3 + 2.5f * iqr;
        if (lo < fence_lo) lo = fence_lo;
        if (hi > fence_hi) hi = fence_hi;
    }

    float span = hi - lo;
    if (span < 1e-4f) {
        float mid = 0.5f * (lo + hi);
        lo = mid - 2.0f;
        hi = mid + 2.0f;
    } else {
        float pad = span * 0.15f;
        lo -= pad;
        hi += pad;
    }

    // Clipping a range wholly outside ±1e6 used to invert the viewport.
    if (lo < 1e6f && hi > -1e6f) {
        if (lo < -1e6f) lo = -1e6f;
        if (hi > 1e6f) hi = 1e6f;
    }
    if (!(hi > lo)) {
        const float pad = std::max(2.0f, fabsf(lo) * 1e-5f);
        lo -= pad;
        hi += pad;
    }
    data.y_min_auto = lo;
    data.y_max_auto = hi;
}

// Keep the old sort policy as an independent oracle, including the exact
// IEEE cutoff, asymptote fences, padding and viewport clamp.
static void testAutoY() {
    float scratch[CALC_PLOT_MAX_SAMPLES];
    uint32_t state = 39;
    auto next = [&]() { state = state * 1664525U + 1013904223U; return state; };
    const float edge[] = {
        -0.0f, 0.0f, -INFINITY, INFINITY, NAN,
        std::numeric_limits<float>::denorm_min(), -std::numeric_limits<float>::denorm_min(),
        std::numeric_limits<float>::min(), -std::numeric_limits<float>::min(),
        std::nextafter(1e12f, 0.f), 1e12f, std::nextafter(1e12f, INFINITY),
        std::nextafter(-1e12f, 0.f), -1e12f, std::nextafter(-1e12f, -INFINITY),
        1e6f, -1e6f, 2e6f, -2e6f, 1e-5f, -1e-5f, 1e-4f, -1e-4f
    };
    for (int i = 0; i < 8192; ++i) {
        CalcPlotData data;
        data.count = i % 257;
        for (int j = 0; j < data.count; ++j) {
            const uint32_t bits = next();
            float value;
            switch (i % 8) {
            case 0: std::memcpy(&value, &bits, sizeof(bits)); break;
            case 1: value = edge[bits % (sizeof(edge) / sizeof(*edge))]; break;
            case 2: value = (j % 20 == 1) ? 1e9f : float(bits % 117); break;
            case 3: value = (j % 17 == 0) ? -1e8f : float(bits % 23); break;
            case 4: value = (j % 3) ? (j - 124.5f) : NAN; break;
            case 5: value = i - j * .001f; break;
            case 6: value = edge[(i / 8) % (sizeof(edge) / sizeof(*edge))]; break;
            default: value = std::sin(j * .029f + i); break;
            }
            data.samples.y[j] = value;
        }
        CalcPlotData oracle;
        oracle.count = data.count;
        oracle.samples = data.samples;
        scanAutoYRange(oracle, scratch);
        uint32_t ranks[CALC_PLOT_MAX_SAMPLES];
        calcPlotAutoYRange(data, ranks);
        assert(!memcmp(data.samples.y, oracle.samples.y, sizeof(data.samples.y)));
        assert(!memcmp(&data.y_min_auto, &oracle.y_min_auto, sizeof(float)));
        assert(!memcmp(&data.y_max_auto, &oracle.y_max_auto, sizeof(float)));
    }
    puts("PASS 8192 Auto Y full-sort comparisons (bounds bit-identical)");
}

static void testLiteralPowers() {
    Program p;
    for (int exponent : {2, 3}) {
        const uint8_t original[] = {OP_VAR_X, OP_CONST, OP_POW};
        const uint8_t args[] = {0, 0, 0};
        const double constants[] = {double(exponent)};
        assert(p.parse(exponent == 2 ? "x^2" : "x**3", false));
        assert(p.len == 2 && p.op[1] == (exponent == 2 ? OP_SQUARE : OP_CUBE));
        for (double x : {-1e308, -1e150, -2., -1e-150, -0., 0., 1e-200, 1e-5, 3., 1e150, 1e308}) {
            double expected = 0, actual = 0;
            bool ok = evalRpnProgram(original, args, constants, 3, x, 0, false, &expected);
            assert(evalRpnProgram(p.op, p.arg, p.consts, p.len, x, 0, false, &actual) == ok);
            if (ok) assert(!memcmp(&actual, &expected, sizeof(actual)));
        }
    }
    double v;
    assert(p.parse("-x^2+x^2^3", false));
    assert(evalRpnProgram(p.op, p.arg, p.consts, p.len, 2, 0, false, &v) && v == 252);
    assert(p.parse("x^(-2)", false));
    assert(evalRpnProgram(p.op, p.arg, p.consts, p.len, 2, 0, false, &v) && v == .25);
}

// Compare with the pre-optimization arithmetic, not the fast path itself.
static void classification() {
    uint64_t state = 0xd019486691d4ed97ULL;
    auto randomFinite = [&]() {
        state ^= state << 13; state ^= state >> 7; state ^= state << 17;
        double v;
        memcpy(&v, &state, sizeof v);
        assert(plotFinite(v) == std::isfinite(v));
        assert(plotZero(v) == (v == 0.0));
        return std::isfinite(v) ? v : 0.0;
    };
    auto check = [](double a, double b, double c, double d) {
        double lo = a, hi = a;
        for (double v: {b,c,d}) {
            if (v < lo) lo = v; else if (v > hi) hi = v;
        }
        const bool old = (lo <= 0 && hi >= 0) ||
                         ((lo > 0 ? lo : -hi) < .75*(hi-lo));
        assert(implNearContour(a,b,c,d) == old);
    };
    for (unsigned i=0; i<65536; ++i) {
        double a = randomFinite(), b = randomFinite();
        double c = randomFinite(), d = randomFinite();
        check(a,b,c,d);
        check(fabs(a),fabs(b),fabs(c),fabs(d));
        // Near the strict 7:3 cutoff a rounded division or a sign shortcut
        // can move one cell between the coarse and refined sets.
        double hi = fabs(a)*(7./3.);
        if (std::isfinite(hi)) {
            for (double edge: {nextafter(hi,0.),hi,nextafter(hi,INFINITY)}) {
                if (!std::isfinite(edge)) continue;
                check(fabs(a),edge,edge,fabs(a));
                check(-edge,-fabs(a),-edge,-fabs(a));
            }
        }
    }
    const double tiny = std::numeric_limits<double>::denorm_min();
    const double big = std::numeric_limits<double>::max();
    check(-0.,-tiny,-tiny,-tiny);
    check(0.,-0.,tiny,-tiny);
    check(tiny,tiny,2*tiny,2*tiny);
    check(-3*tiny,-3*tiny,-7*tiny,-7*tiny);
    check(big,big,big,big);
    assert(plotZero(-0.) && plotZero(0.) && !plotZero(tiny));
    assert(!plotFinite(NAN) && !plotFinite(INFINITY) && !plotFinite(-INFINITY));
    printf("PASS implicit classification: 65536 quads, cutoffs, +/-0, subnormals\n");
}

int main(int argc, char **) {
    classification();
    testAutoY();
    testLiteralPowers();
    testMeasurements();
    testAnalyticSlope();
    testIntegral();
    testRoots();
    testDirectRoots();
    Program p;
    assert(!p.parse("y=x=2", true));
    assert(!p.parse("y=", true));
    assert(!p.parse((std::string(80, '-')+"x").c_str(), false));
    assert(!p.parse((std::string(95, '(')+"x"+std::string(95, ')')).c_str(), false));
    assert(p.parse("y=-2**2+2^-1+x", false));
    double v;
    assert(evalRpnProgram(p.op, p.arg, p.consts, p.len, 1, 0, false, &v) && v == -2.5);
    assert(evalSimpleNumericExpr("-2*pi", false, &v) && fabs(v + 2.0 * M_PI) < 1e-12);
    assert(evalSimpleNumericExpr("pi/4", false, &v) && fabs(v - 0.25 * M_PI) < 1e-12);
    assert(evalSimpleNumericExpr("sqrt(2)", false, &v) && fabs(v - sqrt(2.0)) < 1e-12);
    assert(!evalSimpleNumericExpr("x+1", false, &v));
    assert(!evalSimpleNumericExpr("1.2.3", false, &v));
    assert(!evalSimpleNumericExpr("0^0", false, &v));
    assert(!evalSimpleNumericExpr("sign(exp(1000))", false, &v));
    assert(!evalSimpleNumericExpr("1/(1e300*1e300)", false, &v));
    assert(!evalSimpleNumericExpr("1e-400", false, &v));
    assert(!evalSimpleNumericExpr("1e-400+1", false, &v));
    assert(evalSimpleNumericExpr("0e-999", false, &v) && v==0);
    assert(evalSimpleNumericExpr("1e-309", false, &v) && v>0);
    assert(evalSimpleNumericExpr("1e155^-2", false, &v) && v > 0 && v < 1e-309);
    assert(evalSimpleNumericExpr("asin(sin(30))", true, &v) && fabs(v - 30.0) < 1e-12);
    std::string many = "1";
    for (int i = 2; i <= 24; ++i) many += "+" + std::to_string(i);
    assert(p.parse((many + "+1").c_str(), false));
    assert(evalRpnProgram(p.op, p.arg, p.consts, p.len, 0, 0, false, &v) && v == 301);
    assert(!p.parse((many + "+25").c_str(), false));
    assert(p.parse("x^2+y^2=1", true));
    CalcRpnImplEvalFn circle{p.op, p.arg, p.consts, p.len, false};
    CalcPlotData out, reference;
    assert(!rasterizeRpnField(circle, [](){ return true; }, -2, 2, -2, 2, &out));
    assert(out.aborted && !out.valid && !out.implicit_bits);
    int pulse = 5;
    assert(!rasterizeRpnField(circle, [&](){ return --pulse == 0; }, -2,2,-2,2,&out));
    assert(out.aborted && !out.valid && !out.implicit_bits);
    assert(rasterizeRpnField(circle, CalcNeverAbortFn{}, -2, 2, -2, 2, &out));
    auto bits = out.implicit_bits;
    reference.adoptResult(out);
    assert(reference.valid && bits && reference.implicit_bits == bits);
    assert(!out.valid && !out.implicit_bits);
    reference.adoptResult(reference);
    assert(reference.implicit_bits == bits);
    out.resetMetadata();
    out.valid = true;
    out.samples.y[0] = 2.0f;
    reference.adoptResult(out);
    assert(reference.valid && !reference.implicit_bits && reference.samples.y[0] == 2.0f);
    out.samples.y[0] = NAN;
    out.samples.y[1] = 1;
    assert(p.parse("sqrt(x)", false));
    refineRpnPlotEdges(p.op, p.arg, p.consts, p.len, -1, 2, 2, false, &out);
    assert(out.edge_count == 1 && out.samples.edges[0].x1 == 0);
    int checked = 0;
    for (const char *raw : {"x^2+y^2=1","sin(x)+cos(y)=0.5","x=2","y^2=1",
                            "y^2-x^2=1","x^2/y=1","sqrt(x)+y=1","y=x+sin(y)",
                            "sin(x*y)=0.2","tan(x)+y=0","exp(y)*cos(x)=1","1/x+y=2",
                            "sqrt(x*y)-x=1", "sqrt(y-x)+y=0"}) {
        assert(p.parse(raw, true));
        for (bool deg : {false, true}) {
            CalcRpnImplEvalFn fn{p.op,p.arg,p.consts,p.len,deg};
            for (int i = 0; i < 12; ++i) {
                double x1 = -6.5 + i*0.1, y1 = -2.5 + i*0.07;
                assert(rasterizeImplicitField(fn, CalcNeverAbortFn{}, x1, 6.5, y1, 2.5, 64, 24, &reference));
                assert(rasterizeRpnField(fn, CalcNeverAbortFn{}, x1, 6.5, y1, 2.5, &out));
                assert(out.valid == reference.valid);
                assert(out.y_min_auto == reference.y_min_auto && out.y_max_auto == reference.y_max_auto);
                assert(!memcmp(out.implicit_bits, reference.implicit_bits, CALC_PLOT_IMPL_BYTES));
                ++checked;
            }
            // Single-poll event while preparing axes, and mid-subdivision.
            for (int tick : {7,500}) {
                int probe = tick;
                assert(!rasterizeRpnField(fn,[&](){ return --probe == 0; }, -6,6,-2,2,&out));
                assert(out.aborted && !out.valid && probe == 0);
            }
            int remaining = 10;
            assert(!rasterizeRpnField(fn, [&](){ return --remaining <= 0; }, -6, 6, -2, 2, &out));
            assert(out.aborted && !out.valid);
            if (argc > 1 && !deg) {
                double base = bench(fn, false), fast = bench(fn, true);
                printf("%s %.1f -> %.1f us, %.2fx\n", raw, base, fast, base/fast);
            }
        }
    }
    printf("PASS plot %d bitmap/range comparisons and cancellation\n", checked);
}
