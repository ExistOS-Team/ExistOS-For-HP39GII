#include "CalcCatalog.h"

#include <ctype.h>
#include <stddef.h>
#include <string.h>

static const char *const kCatNames[CAT_COUNT] = {
    "All", "Calc", "Alg", "Solve", "Mat", "Trig", "Num", "Stat"
};

/* Curated ~120 Giac CAS commands stored strictly in .rodata (0 B RAM) */
static const CalcCatalogEntry kCatalog[] = {
    /* Calculus (CAT_CALC) */
    { CAT_CALC, "diff",       "diff(,x)",         3, "diff(expr,x) derivative" },
    { CAT_CALC, "integrate",  "integrate(,x)",    3, "integrate(f,x[,a,b])" },
    { CAT_CALC, "int",        "int(,x)",          3, "int(f,x[,a,b]) integral" },
    { CAT_CALC, "limit",      "limit(,x,0)",      5, "limit(f,x,pt[,dir])" },
    { CAT_CALC, "series",     "series(,x,0,5)",   7, "series(f,x,pt,order)" },
    { CAT_CALC, "taylor",     "taylor(,x,0,5)",   7, "taylor(f,x,pt,order)" },
    { CAT_CALC, "sum",        "sum(,k,1,n)",      7, "sum(expr,k,a,b)" },
    { CAT_CALC, "product",    "product(,k,1,n)",  7, "product(expr,k,a,b)" },
    { CAT_CALC, "desolve",    "desolve(,y)",      3, "desolve(ode,y) ODE" },
    { CAT_CALC, "laplace",    "laplace(,x,s)",    5, "laplace(f,x,s)" },
    { CAT_CALC, "ilaplace",   "ilaplace(,s,x)",   5, "ilaplace(F,s,x)" },
    { CAT_CALC, "fourier_an", "fourier_an(,x,T,n)", 7, "Fourier cos coeff" },
    { CAT_CALC, "fourier_bn", "fourier_bn(,x,T,n)", 7, "Fourier sin coeff" },
    { CAT_CALC, "grad",       "grad(,[x,y])",     7, "grad(f,[x,y,...])" },
    { CAT_CALC, "curl",       "curl(,[x,y,z])",   9, "curl([fx,fy,fz],[x,y,z])" },
    { CAT_CALC, "divergence", "divergence(,[x,y,z])", 9, "divergence(F,vars)" },
    { CAT_CALC, "hessian",    "hessian(,[x,y])",  7, "hessian(f,vars)" },
    { CAT_CALC, "jacobian",   "jacobian(,[x,y])", 7, "jacobian(F,vars)" },

    /* Algebra (CAT_ALG) */
    { CAT_ALG,  "simplify",   "simplify()",       1, "simplify(expr)" },
    { CAT_ALG,  "factor",     "factor()",         1, "factor(poly)" },
    { CAT_ALG,  "cfactor",    "cfactor()",        1, "cfactor(poly) over C" },
    { CAT_ALG,  "expand",     "expand()",         1, "expand(expr)" },
    { CAT_ALG,  "normal",     "normal()",         1, "normal(rat_expr)" },
    { CAT_ALG,  "partfrac",   "partfrac()",       1, "partfrac(rat_expr)" },
    { CAT_ALG,  "collect",    "collect()",        1, "collect(expr)" },
    { CAT_ALG,  "ratnormal",  "ratnormal()",      1, "ratnormal(expr)" },
    { CAT_ALG,  "subst",      "subst(,x=)",       4, "subst(expr,x=val)" },
    { CAT_ALG,  "numer",      "numer()",          1, "numer(frac)" },
    { CAT_ALG,  "denom",      "denom()",          1, "denom(frac)" },
    { CAT_ALG,  "coeff",      "coeff(,x,)",       4, "coeff(poly,x,deg)" },
    { CAT_ALG,  "degree",     "degree(,x)",       3, "degree(poly,x)" },
    { CAT_ALG,  "quo",        "quo(,,x)",         4, "quo(p,q,x) poly quot" },
    { CAT_ALG,  "rem",        "rem(,,x)",         4, "rem(p,q,x) poly rem" },
    { CAT_ALG,  "propfrac",   "propfrac()",       1, "propfrac(p/q)" },
    { CAT_ALG,  "canonical_form", "canonical_form()", 1, "complete square" },
    { CAT_ALG,  "f2nd",       "f2nd()",           1, "f2nd(frac)->[num,den]" },

    /* Equations & Solvers (CAT_SOLVE) */
    { CAT_SOLVE, "solve",     "solve(=0,x)",      5, "solve(eq,x) real" },
    { CAT_SOLVE, "csolve",    "csolve(=0,x)",     5, "csolve(eq,x) complex" },
    { CAT_SOLVE, "fsolve",    "fsolve(=0,x,0)",   7, "fsolve(eq,x,guess)" },
    { CAT_SOLVE, "linsolve",  "linsolve([],[x,y])", 9, "linsolve(eqs,vars)" },
    { CAT_SOLVE, "zeros",     "zeros(,x)",        3, "zeros(expr,x)" },
    { CAT_SOLVE, "czeros",    "czeros(,x)",       3, "czeros(expr,x) in C" },
    { CAT_SOLVE, "proot",     "proot([])",        2, "proot(coeffs) roots" },
    { CAT_SOLVE, "isolve",    "isolve(=0,x)",     5, "integer solutions" },
    { CAT_SOLVE, "rsolve",    "rsolve(,u(n))",    6, "recurrence solver" },
    { CAT_SOLVE, "newton",    "newton(,x,0)",     5, "newton(f,x,x0)" },

    /* Matrix & Linear Algebra (CAT_MAT) */
    { CAT_MAT,  "det",        "det()",            1, "det(M) determinant" },
    { CAT_MAT,  "rref",       "rref()",           1, "rref(M) row echelon" },
    { CAT_MAT,  "inv",        "inv()",            1, "inv(M) inverse" },
    { CAT_MAT,  "tran",       "tran()",           1, "tran(M) transpose" },
    { CAT_MAT,  "eigenvals",  "eigenvals()",      1, "eigenvals(M)" },
    { CAT_MAT,  "eigenvects", "eigenvects()",     1, "eigenvects(M)" },
    { CAT_MAT,  "charpoly",   "charpoly(,x)",     3, "charpoly(M,x)" },
    { CAT_MAT,  "rank",       "rank()",           1, "rank(M)" },
    { CAT_MAT,  "trace",      "trace()",          1, "trace(M)" },
    { CAT_MAT,  "dot",        "dot(,)",           2, "dot(u,v) dot product" },
    { CAT_MAT,  "cross",      "cross(,)",         2, "cross(u,v) 3D cross" },
    { CAT_MAT,  "idn",        "idn()",            1, "idn(n) identity nxn" },
    { CAT_MAT,  "lu",         "lu()",             1, "lu(M) LU decomp" },
    { CAT_MAT,  "qr",         "qr()",             1, "qr(M) QR decomp" },
    { CAT_MAT,  "svd",        "svd()",            1, "svd(M) singular vals" },
    { CAT_MAT,  "ker",        "ker()",            1, "ker(M) nullspace" },
    { CAT_MAT,  "image",      "image()",          1, "image(M) col space" },
    { CAT_MAT,  "l2norm",     "l2norm()",         1, "Euclidean norm" },

    /* Trig, Hyperbolic & Exp/Log (CAT_TRIG) */
    { CAT_TRIG, "sin",        "sin()",            1, "sin(x)" },
    { CAT_TRIG, "cos",        "cos()",            1, "cos(x)" },
    { CAT_TRIG, "tan",        "tan()",            1, "tan(x)" },
    { CAT_TRIG, "asin",       "asin()",           1, "arcsin(x)" },
    { CAT_TRIG, "acos",       "acos()",           1, "arccos(x)" },
    { CAT_TRIG, "atan",       "atan()",           1, "arctan(x)" },
    { CAT_TRIG, "sinh",       "sinh()",           1, "hyperbolic sin" },
    { CAT_TRIG, "cosh",       "cosh()",           1, "hyperbolic cos" },
    { CAT_TRIG, "tanh",       "tanh()",           1, "hyperbolic tan" },
    { CAT_TRIG, "asinh",      "asinh()",          1, "inverse sinh" },
    { CAT_TRIG, "acosh",      "acosh()",          1, "inverse cosh" },
    { CAT_TRIG, "atanh",      "atanh()",          1, "inverse tanh" },
    { CAT_TRIG, "exp",        "exp()",            1, "e^x exponential" },
    { CAT_TRIG, "ln",         "ln()",             1, "natural log" },
    { CAT_TRIG, "log10",      "log10()",          1, "base-10 log" },
    { CAT_TRIG, "texpand",    "texpand()",        1, "expand trig/exp" },
    { CAT_TRIG, "tcollect",   "tcollect()",       1, "collect trig terms" },
    { CAT_TRIG, "trigsimplify", "trigsimplify()", 1, "simplify trig expr" },
    { CAT_TRIG, "trig2exp",   "trig2exp()",       1, "trig -> complex exp" },
    { CAT_TRIG, "exp2trig",   "exp2trig()",       1, "complex exp -> trig" },
    { CAT_TRIG, "lin",        "lin()",            1, "linearize exp/trig" },
    { CAT_TRIG, "halftan",    "halftan()",        1, "in terms of tan(x/2)" },
    { CAT_TRIG, "lncollect",  "lncollect()",      1, "combine logarithms" },

    /* Numbers, Complex & Misc (CAT_NUM) */
    { CAT_NUM,  "approx",     "approx()",         1, "float approximation" },
    { CAT_NUM,  "exact",      "exact()",          1, "float -> exact frac" },
    { CAT_NUM,  "ifactor",    "ifactor()",        1, "prime factorization" },
    { CAT_NUM,  "isprime",    "isprime()",        1, "primality test" },
    { CAT_NUM,  "nextprime",  "nextprime()",      1, "next prime > n" },
    { CAT_NUM,  "gcd",        "gcd(,)",           2, "gcd(a,b)" },
    { CAT_NUM,  "lcm",        "lcm(,)",           2, "lcm(a,b)" },
    { CAT_NUM,  "iquo",       "iquo(,)",          2, "integer quotient" },
    { CAT_NUM,  "irem",       "irem(,)",          2, "integer remainder" },
    { CAT_NUM,  "powmod",     "powmod(,,)",       3, "powmod(a,n,m)" },
    { CAT_NUM,  "comb",       "comb(,)",          2, "binomial C(n,k)" },
    { CAT_NUM,  "perm",       "perm(,)",          2, "permutation P(n,k)" },
    { CAT_NUM,  "factorial",  "factorial()",      1, "n!" },
    { CAT_NUM,  "sqrt",       "sqrt()",           1, "square root" },
    { CAT_NUM,  "surd",       "surd(,3)",         3, "n-th real root" },
    { CAT_NUM,  "abs",        "abs()",            1, "absolute value" },
    { CAT_NUM,  "floor",      "floor()",          1, "floor(x)" },
    { CAT_NUM,  "ceil",       "ceil()",           1, "ceil(x)" },
    { CAT_NUM,  "round",      "round(,2)",        3, "round(x,digits)" },
    { CAT_NUM,  "re",         "re()",             1, "real part" },
    { CAT_NUM,  "im",         "im()",             1, "imaginary part" },
    { CAT_NUM,  "conj",       "conj()",           1, "complex conjugate" },
    { CAT_NUM,  "arg",        "arg()",            1, "complex argument" },
    { CAT_NUM,  "purge",      "purge()",          1, "delete variable" },

    /* Statistics & Lists (CAT_STAT) */
    { CAT_STAT, "mean",       "mean([])",         2, "arithmetic mean" },
    { CAT_STAT, "stddev",     "stddev([])",       2, "std deviation" },
    { CAT_STAT, "variance",   "variance([])",     2, "variance(list)" },
    { CAT_STAT, "median",     "median([])",       2, "median(list)" },
    { CAT_STAT, "sort",       "sort([])",         2, "sort list ascending" },
    { CAT_STAT, "seq",        "seq(,k,1,10)",     8, "seq(expr,k,a,b)" },
    { CAT_STAT, "size",       "size()",           1, "length of list/str" },
    { CAT_STAT, "min",        "min([])",          2, "minimum of list" },
    { CAT_STAT, "max",        "max([])",          2, "maximum of list" },
    { CAT_STAT, "binomial",   "binomial(,,)",     3, "binomial(n,p,k)" },
    { CAT_STAT, "normald",    "normald(0,1,)",    1, "normal PDF(m,s,x)" },
    { CAT_STAT, "normal_cdf", "normal_cdf(0,1,)", 1, "normal CDF(m,s,x)" },
    { CAT_STAT, "rand",       "rand()",           0, "uniform [0,1)" },
    { CAT_STAT, "randint",    "randint(1,100)",   0, "random integer" }
};

static const int kCatalogCount = (int)(sizeof(kCatalog) / sizeof(kCatalog[0]));

const char *calcCatalogCatName(uint8_t cat) {
    return (cat < CAT_COUNT) ? kCatNames[cat] : "All";
}

int calcCatalogTotalCount(void) {
    return kCatalogCount;
}

const CalcCatalogEntry *calcCatalogGet(int index) {
    if (index < 0 || index >= kCatalogCount) return NULL;
    return &kCatalog[index];
}

static bool ciStartsWith(const char *s, const char *q) {
    while (*q != '\0') {
        if (*s == '\0') return false;
        if (tolower((unsigned char)*s) != tolower((unsigned char)*q)) return false;
        s++;
        q++;
    }
    return true;
}

static bool ciContains(const char *s, const char *q) {
    if (*q == '\0') return true;
    for (; *s != '\0'; s++) {
        if (ciStartsWith(s, q)) return true;
    }
    return false;
}

int calcCatalogFilter(uint8_t cat, const char *query, uint16_t *out_indices, int max_out) {
    if (out_indices == NULL || max_out <= 0) return 0;
    const char *q = (query != NULL) ? query : "";
    int n = 0;

    /* Pass 1: prefix matches */
    for (int i = 0; i < kCatalogCount && n < max_out; i++) {
        if (cat != CAT_ALL && kCatalog[i].cat != cat) continue;
        if (q[0] == '\0' || ciStartsWith(kCatalog[i].name, q)) {
            out_indices[n++] = (uint16_t)i;
        }
    }
    if (q[0] == '\0') return n;

    /* Pass 2: non-prefix substring matches */
    for (int i = 0; i < kCatalogCount && n < max_out; i++) {
        if (cat != CAT_ALL && kCatalog[i].cat != cat) continue;
        if (!ciStartsWith(kCatalog[i].name, q) && ciContains(kCatalog[i].name, q)) {
            out_indices[n++] = (uint16_t)i;
        }
    }
    return n;
}
