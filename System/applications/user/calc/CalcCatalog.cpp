#include "CalcCatalog.h"
#include "../workbench/InputAssist.h"

#include <stddef.h>
#include <string.h>

static const char *const kCatNames[CAT_COUNT] = {
    "All", "Calc", "Alg", "Solve", "Mat", "Trig", "Num", "Stat"
};

/* Audited Giac CAS commands stored strictly in .rodata (0 B RAM).
 * Names and templates are intended for the trimmed on-device Giac build.
 * Within each category, commands are ordered logically; `freq` drives search
 * ranking and [All] browse order, while `CAT_FLAG_QUICK` avoids duplicating
 * F1 CAS / F2 Func / dedicated hardware-key functions on [All]'s front pages. */
struct SourceRow { const char *name,*tmpl,*hint; uint8_t cat; int8_t cursor_back; uint8_t freq,flags; };
// Authoritative human-reviewed data used for compile-time contracts and the offline codec.
static constexpr SourceRow kCatalog[] = {
    /* ==================== Calculus & Transforms (CAT_CALC) ==================== */
    { "diff",          kDiffTemplate,        "diff(f,x[,n]) / Jacobian",  CAT_CALC, 4,   1, CAT_FLAG_QUICK },
    { "int",           kIntTemplate,         "int(f,x[,a,b]) integral",   CAT_CALC, 5,   2, CAT_FLAG_QUICK },
    { "limit",         kLimitTemplate,       "limit(f,x,pt[,dir])",       CAT_CALC, 6,   7, CAT_FLAG_QUICK },
    { "series",        "series(,x,0,5)",     "series(f,x,pt,order)",      CAT_CALC, 7,   8, CAT_FLAG_QUICK },
    { "sum",           kSumTemplate,        "sum(expr,x,lo,hi)",         CAT_CALC, kSumCursorBack,  10, CAT_FLAG_QUICK },
    { "desolve",       "desolve(,y)",        "desolve(ode,y) ODE",        CAT_CALC, 3,  11, CAT_FLAG_NONE  },
    { "implicit_diff", "implicit_diff(,x,y)","Implicit diff", CAT_CALC, 5,  12, CAT_FLAG_NONE  },
    { "laplace",       "laplace(,x,s)",      "laplace(f,x,s)",            CAT_CALC, 5,  18, CAT_FLAG_NONE  },
    { "ilaplace",      "ilaplace(,s,x)",     "ilaplace(F,s,x)",           CAT_CALC, 5,  19, CAT_FLAG_NONE  },
    { "product",       kProductTemplate,     "product(expr,x,a,b)",       CAT_CALC, 5,  29, CAT_FLAG_NONE  },
    { "taylor",        "taylor(,x=0,5)",     "taylor(f,x=pt,order)",      CAT_CALC, 7,  46, CAT_FLAG_NONE  },
    { "integrate",     kIntegrateTemplate,   "integrate(f,x[,a,b])",      CAT_CALC, 5,  95, CAT_FLAG_QUICK },
    { "ztrans",        "ztrans(,n,z)",       "ztrans(seq,n,z) Z-xform",   CAT_CALC, 5,  28, CAT_FLAG_NONE  },
    { "invztrans",     "invztrans(,z,n)",    "invztrans(F,z,n) inv Z",    CAT_CALC, 5,  48, CAT_FLAG_NONE  },
    { "residue",       "residue(,x,)",      "residue(f,x,pt)",           CAT_CALC, 4,  44, CAT_FLAG_NONE  },
    { "fMin",          "fMin(,x)",           "fMin(f,x) min point",       CAT_CALC, 3,  38, CAT_FLAG_NONE  },
    { "fMax",          "fMax(,x)",           "fMax(f,x) max point",       CAT_CALC, 3,  39, CAT_FLAG_NONE  },
    { "domain",        "domain(,x)",         "domain(f,x) real domain",   CAT_CALC, 3,  42, CAT_FLAG_NONE  },
    { "arcLen",        "arcLen(,x,,)",     "arcLen(f,x,a,b) length",    CAT_CALC, 5,  58, CAT_FLAG_NONE  },
    { "grad",          "grad(,[x,y])",       "grad(f,[x,y,...])",         CAT_CALC, 7,  27, CAT_FLAG_NONE  },
    { "curl",          "curl(,[x,y,z])",     "curl(F,[x,y,z])",           CAT_CALC, 9,  64, CAT_FLAG_NONE  },
    { "divergence",    "divergence(,[x,y,z])","Divergence",    CAT_CALC, 9,  65, CAT_FLAG_NONE  },
    { "hessian",       "hessian(,[x,y])",    "hessian(f,[x,y,...])",      CAT_CALC, 7,  66, CAT_FLAG_NONE  },
    { "laplacian",     "laplacian(,[x,y])",  "Laplacian",    CAT_CALC, 7,  67, CAT_FLAG_NONE  },
    { "potential",     "potential(,[x,y])",  "potential(F,vars)",         CAT_CALC, 7,  88, CAT_FLAG_NONE  },
    { "fourier_an",    "fourier_an(,x,,)", "Fourier cos coeff",         CAT_CALC, 5,  74, CAT_FLAG_NONE  },
    { "fourier_bn",    "fourier_bn(,x,,)", "Fourier sin coeff",         CAT_CALC, 5,  75, CAT_FLAG_NONE  },
    { "fourier_cn",    "fourier_cn(,x,,)", "Complex Fourier",     CAT_CALC, 5,  76, CAT_FLAG_NONE  },
    { "ibpdv",         "ibpdv(,)",           "Integration by parts",   CAT_CALC, 2,  90, CAT_FLAG_NONE  },
    { "tabvar",        "tabvar(,x)",         "tabvar(f,x) variation",     CAT_CALC, 3,  89, CAT_FLAG_NONE  },
    { "pade",          "pade(,x,,)",       "pade(f,x,N,p) Pade",        CAT_CALC, 5,  96, CAT_FLAG_NONE  },

    /* ==================== Algebra & Polynomials (CAT_ALG) ==================== */
    { "simplify",      "simplify()",         "simplify(expr)",            CAT_ALG,  1,   4, CAT_FLAG_QUICK },
    { "factor",        "factor()",           "factor(poly)",              CAT_ALG,  1,   5, CAT_FLAG_QUICK },
    { "expand",        "expand()",           "expand(expr)",              CAT_ALG,  1,   6, CAT_FLAG_QUICK },
    { "subst",         "subst(,x=)",         "subst(expr,x=val)",         CAT_ALG,  4,   9, CAT_FLAG_QUICK },
    { "partfrac",      "partfrac()",         "partfrac(rat_expr)",        CAT_ALG,  1,  10, CAT_FLAG_QUICK },
    { "assume",        "assume()",           "assume(x>0) constraint",    CAT_ALG,  1,  20, CAT_FLAG_NONE  },
    { "normal",        "normal()",           "normal(rat_expr)",          CAT_ALG,  1,  26, CAT_FLAG_NONE  },
    { "cfactor",       "cfactor()",          "cfactor(poly) over C",      CAT_ALG,  1,  36, CAT_FLAG_NONE  },
    { "cpartfrac",     "cpartfrac()",        "partfrac over C",           CAT_ALG,  1,  56, CAT_FLAG_NONE  },
    { "collect",       "collect()",          "collect(expr)",             CAT_ALG,  1,  47, CAT_FLAG_NONE  },
    { "ratnormal",     "ratnormal()",        "ratnormal(expr)",           CAT_ALG,  1,  62, CAT_FLAG_NONE  },
    { "numer",         "numer()",            "numer(frac)",               CAT_ALG,  1,  54, CAT_FLAG_NONE  },
    { "denom",         "denom()",            "denom(frac)",               CAT_ALG,  1,  55, CAT_FLAG_NONE  },
    { "coeff",         "coeff(,x,)",         "coeff(poly,x,deg)",         CAT_ALG,  4,  57, CAT_FLAG_NONE  },
    { "degree",        "degree(,x)",         "degree(poly,x)",            CAT_ALG,  3,  59, CAT_FLAG_NONE  },
    { "quo",           "quo(,,x)",           "quo(p,q,x) poly quot",      CAT_ALG,  4,  68, CAT_FLAG_NONE  },
    { "rem",           "rem(,,x)",           "rem(p,q,x) poly rem",       CAT_ALG,  4,  69, CAT_FLAG_NONE  },
    { "propfrac",      "propfrac()",         "propfrac(p/q)",             CAT_ALG,  1,  72, CAT_FLAG_NONE  },
    { "canonical_form","canonical_form()",   "complete square",           CAT_ALG,  1,  63, CAT_FLAG_NONE  },
    { "f2nd",          "f2nd()",             "f2nd(frac)->[num,den]",     CAT_ALG,  1,  84, CAT_FLAG_NONE  },
    { "egcd",          "egcd(,)",            "egcd(p,q) poly Bezout",     CAT_ALG,  2,  82, CAT_FLAG_NONE  },
    { "abcuv",         "abcuv(,,,x)",        "a*u+b*v=c poly solver",     CAT_ALG,  5,  94, CAT_FLAG_NONE  },
    { "resultant",     "resultant(,,x)",     "resultant(p,q,x)",          CAT_ALG,  4,  86, CAT_FLAG_NONE  },
    { "horner",        "horner(,)",          "horner(poly,val)",          CAT_ALG,  2,  85, CAT_FLAG_NONE  },
    { "lagrange",      "lagrange(,,x)",      "lagrange(X,Y,x) interp",    CAT_ALG,  4,  70, CAT_FLAG_NONE  },
    { "divpc",         "divpc(,,)",         "divpc(p,q,n) power ser",    CAT_ALG,  3,  97, CAT_FLAG_NONE  },
    { "legendre",      "legendre()",         "Legendre poly P_n(x)",      CAT_ALG,  1,  98, CAT_FLAG_NONE  },
    { "hermite",       "hermite()",          "Hermite poly H_n(x)",       CAT_ALG,  1,  99, CAT_FLAG_NONE  },
    { "tchebyshev1",   "tchebyshev1()",      "Chebyshev poly T_n(x)",     CAT_ALG,  1, 100, CAT_FLAG_NONE  },

    { "lname", "lname()", "list variable names", CAT_ALG, 1, 125, CAT_FLAG_NONE },
    { "op", "op()", "operands of expression", CAT_ALG, 1, 125, CAT_FLAG_NONE },
    { "has", "has(,)", "expression contains item", CAT_ALG, 2, 126, CAT_FLAG_NONE },
    { "factors", "factors()", "polynomial factors,powers", CAT_ALG, 1, 127, CAT_FLAG_NONE },
    { "cyclotomic", "cyclotomic()", "cyclotomic coefficients", CAT_ALG, 1, 128, CAT_FLAG_NONE },
    { "evalc", "evalc()", "expand complex expression", CAT_ALG, 1, 129, CAT_FLAG_NONE },
    { "float2rational", "float2rational()", "decimal to fraction", CAT_ALG, 1, 130, CAT_FLAG_NONE },
    { "polyEval", "polyEval([],)", "polyEval(coeffs,x)", CAT_ALG, 3, 176, CAT_FLAG_NONE },
    { "poly2symb", "poly2symb([],x)", "List to poly", CAT_ALG, 4, 177, CAT_FLAG_NONE },
    { "symb2poly", "symb2poly(,x)", "Poly to list", CAT_ALG, 3, 178, CAT_FLAG_NONE },

    /* ==================== Equations & Solvers (CAT_SOLVE) ==================== */
    { "solve",         "solve(,x)",          "expr=0 or equation",     CAT_SOLVE, 3,  3, CAT_FLAG_QUICK },
    { "linsolve",      "linsolve([],[x,y])", "linsolve(eqs,vars)",        CAT_SOLVE, 8, 13, CAT_HOME_2  },
    { "fsolve",        "fsolve(,x,)",       "fsolve(expr/eq,x,guess)",   CAT_SOLVE, 4, 14, CAT_HOME_1  },
    { "csolve",        "csolve(,x)",         "csolve(expr/eq,x) complex", CAT_SOLVE, 3, 15, CAT_FLAG_NONE  },
    { "zeros",         "zeros(,x)",          "zeros(expr,x)",             CAT_SOLVE, 3, 40, CAT_FLAG_NONE  },
    { "czeros",        "czeros(,x)",         "czeros(expr,x) in C",       CAT_SOLVE, 3, 52, CAT_FLAG_NONE  },
    { "proot",         "proot([])",          "proot(coeffs) roots",       CAT_SOLVE, 2, 43, CAT_FLAG_NONE  },
    { "roots",         "roots(,x)",          "roots(poly,x) w/ mult",     CAT_SOLVE, 3, 53, CAT_FLAG_NONE  },
    { "rsolve",        "rsolve(,u(n))",      "recurrence solver",         CAT_SOLVE, 6, 45, CAT_FLAG_NONE  },
    { "newton",        "newton(,x,)",       "newton(f,x,x0)",            CAT_SOLVE, 4, 60, CAT_FLAG_NONE  },
    { "eliminate", "eliminate([],[])", "Eliminate vars", CAT_SOLVE, 5, 131, CAT_FLAG_NONE },

    /* ==================== Matrix & Linear Algebra (CAT_MAT) ==================== */
    { "det",           "det()",              "det(M) determinant",        CAT_MAT,  1,  12, CAT_FLAG_QUICK },
    { "rref",          "rref()",             "reduced row echelon",       CAT_MAT,  1,  13, CAT_FLAG_QUICK },
    { "inv",           "inv()",              "inv(M) inverse",            CAT_MAT,  1,  16, CAT_HOME_3  },
    { "eigenvals",     "eigenvals()",        "eigenvals(M)",              CAT_MAT,  1,  17, CAT_FLAG_NONE  },
    { "tran",          "tran()",             "tran(M) transpose",         CAT_MAT,  1,  32, CAT_FLAG_NONE  },
    { "eigenvects",    "eigenvects()",       "eigenvects(M)",             CAT_MAT,  1,  33, CAT_FLAG_NONE  },
    { "rank",          "rank()",             "rank(M)",                   CAT_MAT,  1,  34, CAT_FLAG_QUICK },
    { "dot",           "dot(,)",             "dot(u,v) dot product",      CAT_MAT,  2,  35, CAT_FLAG_NONE  },
    { "cross",         "cross(,)",           "cross(u,v) 3D cross",       CAT_MAT,  2,  36, CAT_FLAG_NONE  },
    { "trace",         "trace()",            "trace(M)",                  CAT_MAT,  1,  49, CAT_FLAG_NONE  },
    { "charpoly",      "charpoly(,x)",       "charpoly(M,x)",             CAT_MAT,  3,  50, CAT_FLAG_NONE  },
    { "idn",           "idn()",              "idn(n) identity nxn",       CAT_MAT,  1,  51, CAT_FLAG_NONE  },
    { "lu",            "lu()",               "lu(M) LU decomp",           CAT_MAT,  1,  61, CAT_FLAG_NONE  },
    { "qr",            "qr()",               "qr(M) QR decomp",           CAT_MAT,  1,  62, CAT_FLAG_NONE  },
    { "svd",           "svd()",              "svd(M) singular vals",      CAT_MAT,  1,  63, CAT_FLAG_NONE  },
    { "jordan",        "jordan()",           "jordan(M) Jordan form",     CAT_MAT,  1,  64, CAT_FLAG_NONE  },
    { "cholesky",      "cholesky()",         "cholesky(M) L*L^T",         CAT_MAT,  1,  65, CAT_FLAG_NONE  },
    { "gramschmidt",   "gramschmidt()",      "orthonormal basis",         CAT_MAT,  1,  71, CAT_FLAG_NONE  },
    { "ker",           "ker()",              "ker(M) nullspace",          CAT_MAT,  1,  72, CAT_FLAG_NONE  },
    { "image",         "image()",            "image(M) col space",        CAT_MAT,  1,  73, CAT_FLAG_NONE  },
    { "l2norm",        "l2norm()",           "Euclidean norm",            CAT_MAT,  1,  60, CAT_FLAG_NONE  },
    { "diag",          "diag([])",           "diag(v) diagonal mat",      CAT_MAT,  2,  66, CAT_FLAG_NONE  },
    { "pmin",          "pmin(,x)",           "pmin(M,x) minimal poly",    CAT_MAT,  3,  79, CAT_FLAG_NONE  },
    { "cond",          "cond()",             "cond(M) condition num",     CAT_MAT,  1,  80, CAT_FLAG_NONE  },
    { "frobenius_norm","frobenius_norm()",   "Frobenius matrix norm",     CAT_MAT,  1,  87, CAT_FLAG_NONE  },
    { "companion",     "companion(,x)",      "companion(poly,x)",         CAT_MAT,  3,  92, CAT_FLAG_NONE  },
    { "vandermonde",   "vandermonde([])",    "Vandermonde matrix",        CAT_MAT,  2,  93, CAT_FLAG_NONE  },
    { "hilbert",       "hilbert()",          "hilbert(n) Hilbert mat",    CAT_MAT,  1,  94, CAT_FLAG_NONE  },
    { "hadamard",      "hadamard(,)",        "elementwise product",       CAT_MAT,  2,  95, CAT_FLAG_NONE  },
    { "list2mat", "list2mat([],)", "reshape list, n columns", CAT_MAT, 3, 110, CAT_FLAG_NONE },
    { "mat2list", "mat2list()", "matrix to flat list", CAT_MAT, 1, 111, CAT_FLAG_NONE },

    { "rowdim", "rowdim()", "number of matrix rows", CAT_MAT, 1, 112, CAT_FLAG_NONE },
    { "coldim", "coldim()", "number of matrix columns", CAT_MAT, 1, 113, CAT_FLAG_NONE },
    { "dim", "dim()", "matrix dimensions", CAT_MAT, 1, 114, CAT_FLAG_NONE },
    { "l1norm", "l1norm([])", "sum of absolute values", CAT_MAT, 2, 115, CAT_FLAG_NONE },
    { "linfnorm", "linfnorm([])", "max absolute component", CAT_MAT, 2, 116, CAT_FLAG_NONE },

    { "distance", "distance([],[])", "Point distance", CAT_MAT, 5, 126, CAT_FLAG_NONE },
    { "matrix", "matrix(,,)", "fill matrix(rows,cols,x)", CAT_MAT, 3, 132, CAT_FLAG_NONE },
    { "augment", "augment(,)", "join matrices by columns", CAT_MAT, 2, 133, CAT_FLAG_NONE },
    { "col", "col(,)", "column of matrix (0-based)", CAT_MAT, 2, 134, CAT_FLAG_NONE },
    { "row", "row(,)", "row of matrix (0-based)", CAT_MAT, 2, 135, CAT_FLAG_NONE },
    { "colnorm", "colnorm()", "max absolute column sum", CAT_MAT, 1, 136, CAT_FLAG_NONE },
    { "rownorm", "rownorm()", "max absolute row sum", CAT_MAT, 1, 137, CAT_FLAG_NONE },
    { "rowSwap", "rowSwap(,,)", "swap rows (0-based)", CAT_MAT, 3, 138, CAT_FLAG_NONE },
    { "colSwap", "colSwap(,,)", "swap columns (0-based)", CAT_MAT, 3, 139, CAT_FLAG_NONE },
    { "distance2", "distance2([],[])", "squared distance", CAT_MAT, 5, 140, CAT_FLAG_NONE },
    { "submatrix", "submatrix(,,,,)", "Matrix slice", CAT_MAT, 5, 179, CAT_FLAG_NONE },
    { "blockmatrix", "blockmatrix(,,[])", "Tile blocks", CAT_MAT, 5, 180, CAT_FLAG_NONE },

    /* ==================== Trig, Hyperbolic & Exp/Log (CAT_TRIG) ==================== */
    { "texpand",       "texpand()",          "expand trig/exp",           CAT_TRIG, 1,  21, CAT_FLAG_NONE  },
    { "tsimplify",     "tsimplify()",        "simplify trig/exp",         CAT_TRIG, 1,  22, CAT_FLAG_NONE  },
    { "tcollect",      "tcollect()",         "collect trig terms",        CAT_TRIG, 1,  23, CAT_FLAG_NONE  },
    { "lin",           "lin()",              "linearize exp/trig",        CAT_TRIG, 1,  41, CAT_FLAG_NONE  },
    { "trig2exp",      "trig2exp()",         "trig -> complex exp",       CAT_TRIG, 1,  52, CAT_FLAG_NONE  },
    { "exp2trig",      "exp2trig()",         "complex exp -> trig",       CAT_TRIG, 1,  53, CAT_FLAG_NONE  },
    { "halftan",       "halftan()",          "in terms of tan(x/2)",      CAT_TRIG, 1,  68, CAT_FLAG_NONE  },
    { "lncollect",     "lncollect()",        "combine logarithms",        CAT_TRIG, 1,  51, CAT_FLAG_NONE  },
    { "trigsin",       "trigsin()",          "rewrite in sin(x)",         CAT_TRIG, 1,  77, CAT_FLAG_NONE  },
    { "trigcos",       "trigcos()",          "rewrite in cos(x)",         CAT_TRIG, 1,  78, CAT_FLAG_NONE  },
    { "trigtan",       "trigtan()",          "rewrite in tan(x)",         CAT_TRIG, 1,  79, CAT_FLAG_NONE  },
    { "logb",          "logb(,)",            "logb(x,base)",              CAT_TRIG, 2,  37, CAT_FLAG_NONE  },
    { "atan2",         "atan2(,)",           "atan2(y,x) quadrant",       CAT_TRIG, 2,  45, CAT_FLAG_NONE  },
    { "sec",           "sec()",              "sec(x) = 1/cos(x)",         CAT_TRIG, 1,  56, CAT_FLAG_NONE  },
    { "csc",           "csc()",              "csc(x) = 1/sin(x)",         CAT_TRIG, 1,  57, CAT_FLAG_NONE  },
    { "cot",           "cot()",              "cot(x) = 1/tan(x)",         CAT_TRIG, 1,  58, CAT_FLAG_NONE  },
    { "sinh",          "sinh()",             "hyperbolic sin",            CAT_TRIG, 1,  47, CAT_FLAG_NONE  },
    { "cosh",          "cosh()",             "hyperbolic cos",            CAT_TRIG, 1,  48, CAT_FLAG_NONE  },
    { "tanh",          "tanh()",             "hyperbolic tan",            CAT_TRIG, 1,  49, CAT_FLAG_NONE  },
    { "asinh",         "asinh()",            "inverse sinh",              CAT_TRIG, 1,  61, CAT_FLAG_NONE  },
    { "acosh",         "acosh()",            "inverse cosh",              CAT_TRIG, 1,  62, CAT_FLAG_NONE  },
    { "atanh",         "atanh()",            "inverse tanh",              CAT_TRIG, 1,  63, CAT_FLAG_NONE  },
    { "sin",           "sin()",              "sin(x)",                    CAT_TRIG, 1,  15, CAT_FLAG_QUICK },
    { "cos",           "cos()",              "cos(x)",                    CAT_TRIG, 1,  16, CAT_FLAG_QUICK },
    { "tan",           "tan()",              "tan(x)",                    CAT_TRIG, 1,  17, CAT_FLAG_QUICK },
    { "asin",          "asin()",             "arcsin(x)",                 CAT_TRIG, 1,  25, CAT_FLAG_QUICK },
    { "acos",          "acos()",             "arccos(x)",                 CAT_TRIG, 1,  26, CAT_FLAG_QUICK },
    { "atan",          "atan()",             "arctan(x)",                 CAT_TRIG, 1,  27, CAT_FLAG_QUICK },
    { "exp",           "exp()",              "e^x exponential",           CAT_TRIG, 1,  18, CAT_FLAG_QUICK },
    { "ln",            "ln()",               "natural log",               CAT_TRIG, 1,  19, CAT_FLAG_QUICK },
    { "log10",         "log10()",            "base-10 log",               CAT_TRIG, 1,  28, CAT_FLAG_QUICK },

    { "acot", "acot()", "inverse cotangent", CAT_TRIG, 1, 126, CAT_FLAG_NONE },
    { "asec", "asec()", "inverse secant", CAT_TRIG, 1, 127, CAT_FLAG_NONE },
    { "acsc", "acsc()", "inverse cosecant", CAT_TRIG, 1, 128, CAT_FLAG_NONE },
    { "coth", "coth()", "hyperbolic cotangent", CAT_TRIG, 1, 129, CAT_FLAG_NONE },
    { "sech", "sech()", "hyperbolic secant", CAT_TRIG, 1, 130, CAT_FLAG_NONE },
    { "csch", "csch()", "hyperbolic cosecant", CAT_TRIG, 1, 131, CAT_FLAG_NONE },
    { "acoth", "acoth()", "inverse hyperbolic cot", CAT_TRIG, 1, 141, CAT_FLAG_NONE },
    { "acos2asin", "acos2asin()", "rewrite acos with asin", CAT_TRIG, 1, 142, CAT_FLAG_NONE },
    { "asin2acos", "asin2acos()", "rewrite asin with acos", CAT_TRIG, 1, 143, CAT_FLAG_NONE },
    { "atan2asin", "atan2asin()", "rewrite atan with asin", CAT_TRIG, 1, 144, CAT_FLAG_NONE },
    { "atan2acos", "atan2acos()", "rewrite atan with acos", CAT_TRIG, 1, 145, CAT_FLAG_NONE },
    { "expexpand", "expexpand()", "expand exp of sum", CAT_TRIG, 1, 146, CAT_FLAG_NONE },

    /* ==================== Numbers, Number Theory & Special (CAT_NUM) ==================== */
    { "approx",        "approx()",           "float approximation",       CAT_NUM,  1,  14, CAT_FLAG_QUICK },
    { "exact",         "exact()",            "float -> exact frac",       CAT_NUM,  1,  31, CAT_FLAG_NONE  },
    { "ifactor",       "ifactor()",          "prime factorization",       CAT_NUM,  1,  24, CAT_FLAG_NONE  },
    { "gcd",           "gcd(,)",             "gcd(a,b)",                  CAT_NUM,  2,  25, CAT_HOME_4  },
    { "lcm",           "lcm(,)",             "lcm(a,b)",                  CAT_NUM,  2,  39, CAT_FLAG_QUICK },
    { "comb",          "comb(,)",            "binomial C(n,k)",           CAT_NUM,  2,  37, CAT_FLAG_NONE  },
    { "perm",          "perm(,)",            "permutation P(n,k)",        CAT_NUM,  2,  38, CAT_FLAG_NONE  },
    { "isprime",       "isprime()",          "primality test",            CAT_NUM,  1,  43, CAT_FLAG_NONE  },
    { "nextprime",     "nextprime()",        "next prime > n",            CAT_NUM,  1,  60, CAT_FLAG_NONE  },
    { "prevprime",     "prevprime()",        "prev prime < n",            CAT_NUM,  1,  78, CAT_FLAG_NONE  },
    { "iquo",          "iquo(,)",            "integer quotient",          CAT_NUM,  2,  54, CAT_FLAG_NONE  },
    { "irem",          "irem(,)",            "integer remainder",         CAT_NUM,  2,  50, CAT_FLAG_NONE  },
    { "powmod",        "powmod(,,)",         "powmod(a,n,m)",             CAT_NUM,  3,  55, CAT_FLAG_NONE  },
    { "euler",         "euler()",            "Euler totient phi(n)",      CAT_NUM,  1,  67, CAT_FLAG_NONE  },
    { "idivis",        "idivis()",           "all positive divisors",     CAT_NUM,  1,  68, CAT_FLAG_NONE  },
    { "iegcd",         "iegcd(,)",           "extended integer gcd",      CAT_NUM,  2,  73, CAT_FLAG_NONE  },
    { "iabcuv",        "iabcuv(,,)",         "a*u+b*v=c integer",         CAT_NUM,  3,  83, CAT_FLAG_NONE  },
    { "ichinrem",      "ichinrem([],[])",    "Chinese remainder thm",     CAT_NUM,  5,  74, CAT_FLAG_NONE  },
    { "factorial",     "factorial()",        "n!",                        CAT_NUM,  1,  59, CAT_FLAG_NONE  },
    { "sqrt",          "sqrt()",             "square root",               CAT_NUM,  1,  11, CAT_FLAG_QUICK },
    { "surd",          "surd(,)",           "n-th real root",            CAT_NUM,  2,  52, CAT_FLAG_NONE  },
    { "abs",           "abs()",              "absolute value",            CAT_NUM,  1,  20, CAT_FLAG_QUICK },
    { "sign",          "sign()",             "sign(x) -1/0/1",            CAT_NUM,  1,  69, CAT_FLAG_NONE  },
    { "floor",         "floor()",            "floor(x)",                  CAT_NUM,  1,  51, CAT_FLAG_QUICK },
    { "ceil",          "ceil()",             "ceil(x)",                   CAT_NUM,  1,  52, CAT_FLAG_QUICK },
    { "round",         kRoundTemplate,       "round(x[,digits])",         CAT_NUM,  2,  53, CAT_FLAG_QUICK },
    { "frac",          "frac()",             "fractional part",           CAT_NUM,  1,  75, CAT_FLAG_NONE  },
    { "re",            "re()",               "real part",                 CAT_NUM,  1,  46, CAT_FLAG_NONE  },
    { "im",            "im()",               "imaginary part",            CAT_NUM,  1,  47, CAT_FLAG_NONE  },
    { "conj",          "conj()",             "complex conjugate",         CAT_NUM,  1,  48, CAT_FLAG_NONE  },
    { "arg",           "arg()",              "complex argument",          CAT_NUM,  1,  49, CAT_FLAG_NONE  },
    { "polar_coordinates","polar_coordinates()","To polar",   CAT_NUM,  1,  76, CAT_FLAG_NONE  },
    { "Gamma",         "Gamma()",            "Gamma(x) function",         CAT_NUM,  1,  56, CAT_FLAG_NONE  },
    { "Beta",          "Beta(,)",            "Beta(a,b) function",        CAT_NUM,  2,  71, CAT_FLAG_NONE  },
    { "erf",           "erf()",              "error function erf(x)",     CAT_NUM,  1,  57, CAT_FLAG_NONE  },
    { "erfc",          "erfc()",             "complementary erf(x)",      CAT_NUM,  1,  77, CAT_FLAG_NONE  },
    { "Zeta",          "Zeta()",             "Riemann Zeta(s)",           CAT_NUM,  1,  72, CAT_FLAG_NONE  },
    { "Psi",           "Psi()",              "digamma Psi(x)",            CAT_NUM,  1,  86, CAT_FLAG_NONE  },
    { "bernoulli",     "bernoulli()",        "Bernoulli number B_n",      CAT_NUM,  1,  91, CAT_FLAG_NONE  },
    { "usimplify",     "usimplify()",        "simplify compound units",   CAT_NUM,  1,  82, CAT_FLAG_NONE  },
    { "mksa",          "mksa()",             "convert to SI base units",  CAT_NUM,  1,  83, CAT_FLAG_NONE  },
    { "convert",       "convert(,)",         "convert(val,target_unit)",  CAT_NUM,  2,  84, CAT_FLAG_NONE  },
    { "ufactor",       "ufactor(,)",         "factor out target unit",    CAT_NUM,  2,  85, CAT_FLAG_NONE  },
    { "purge",         "purge()",            "delete variable",           CAT_NUM,  1,  44, CAT_FLAG_NONE  },
    { "harmonic", "harmonic()", "H(n) or H(p,n)", CAT_NUM, 1, 110, CAT_FLAG_NONE },
    { "bitand", "bitand(,)", "integer bitwise AND", CAT_NUM, 2, 111, CAT_FLAG_NONE },
    { "bitor", "bitor(,)", "integer bitwise OR", CAT_NUM, 2, 112, CAT_FLAG_NONE },
    { "bitxor", "bitxor(,)", "integer bitwise XOR", CAT_NUM, 2, 113, CAT_FLAG_NONE },
    { "hamdist", "hamdist(,)", "integer Hamming distance", CAT_NUM, 2, 114, CAT_FLAG_NONE },
    { "smod", "smod(,)", "symmetric mod residue", CAT_NUM, 2, 115, CAT_FLAG_NONE },
    { "iquorem", "iquorem(,)", "integer quotient and rem", CAT_NUM, 2, 116, CAT_FLAG_NONE },

    { "trunc", "trunc()", "truncate toward zero", CAT_NUM, 1, 117, CAT_FLAG_NONE },
    { "even", "even()", "even integer test", CAT_NUM, 1, 147, CAT_FLAG_NONE },
    { "odd", "odd()", "odd integer test", CAT_NUM, 1, 148, CAT_FLAG_NONE },
    { "divisors", "divisors()", "positive divisors", CAT_NUM, 1, 149, CAT_FLAG_NONE },
    { "ifactors", "ifactors()", "integer primes,powers", CAT_NUM, 1, 150, CAT_FLAG_NONE },
    { "jacobi_symbol", "jacobi_symbol(,)", "Jacobi symbol (a,n)", CAT_NUM, 2, 151, CAT_FLAG_NONE },
    { "legendre_symbol", "legendre_symbol(,)", "Legendre symbol", CAT_NUM, 2, 152, CAT_FLAG_NONE },
    { "asc", "asc()", "text to character codes", CAT_NUM, 1, 153, CAT_FLAG_NONE },
    { "char", "char([])", "character codes to text", CAT_NUM, 2, 154, CAT_FLAG_NONE },
    { "fmod", "fmod(,)", "a-floor(a/b)*b", CAT_NUM, 2, 181, CAT_FLAG_NONE },
    { "polygamma", "polygamma(,)", "polygamma(order,x)", CAT_NUM, 2, 182, CAT_FLAG_NONE },

    /* ==================== Statistics & Distributions (CAT_STAT) ==================== */
    { "mean",          "mean([])",           "arithmetic mean",           CAT_STAT, 2,  30, CAT_HOME_5  },
    { "stddev",        "stddev([])",         "std deviation",             CAT_STAT, 2,  41, CAT_FLAG_NONE  },
    { "variance",      "variance([])",       "variance(list)",            CAT_STAT, 2,  45, CAT_FLAG_NONE  },
    { "median",        "median([])",         "median(list)",              CAT_STAT, 2,  46, CAT_FLAG_QUICK },
    { "quartiles",     "quartiles([])",      "5-number quartiles",        CAT_STAT, 2,  66, CAT_FLAG_NONE  },
    { "sort",          "sort([])",           "sort list ascending",       CAT_STAT, 2,  58, CAT_FLAG_NONE  },
    { "seq",           "seq(,x,,)",       "seq(expr,x,a,b)",           CAT_STAT, 5,  42, CAT_FLAG_NONE  },
    { "size",          "size()",             "length of list/str",        CAT_STAT, 1,  59, CAT_FLAG_NONE  },
    { "min",           "min([])",            "minimum of list",           CAT_STAT, 2,  55, CAT_FLAG_NONE  },
    { "max",           "max([])",            "maximum of list",           CAT_STAT, 2,  56, CAT_FLAG_NONE  },
    { "covariance",    "covariance([],[])",  "covariance(X,Y)",           CAT_STAT, 5,  70, CAT_FLAG_NONE  },
    { "correlation",   "correlation([],[])", "Pearson r(X,Y)",            CAT_STAT, 5,  64, CAT_FLAG_NONE  },
    { "linear_regression","linear_regression([],[])","Linear fit",   CAT_STAT, 5,  65, CAT_FLAG_NONE  },
    { "polynomial_regression","polynomial_regression([],[],)","poly fit",CAT_STAT, 6,  85, CAT_FLAG_NONE  },
    { "normald",       "normald(0,1,)",      "normal PDF(m,s,x)",         CAT_STAT, 1,  43, CAT_FLAG_NONE  },
    { "normal_cdf",    "normal_cdf(0,1,)",   "normal CDF(m,s,x)",         CAT_STAT, 1,  40, CAT_FLAG_NONE  },
    { "normal_icdf",   "normal_icdf(0,1,)",  "Normal quantile",     CAT_STAT, 1,  44, CAT_FLAG_NONE  },
    { "binomial",      "binomial(,,)",       "binomial PMF(n,p,k)",       CAT_STAT, 3,  48, CAT_FLAG_NONE  },
    { "binomial_cdf",  "binomial_cdf(,,)",   "binomial CDF(n,p,k)",       CAT_STAT, 3,  53, CAT_FLAG_NONE  },
    { "binomial_icdf", "binomial_icdf(,,)",  "Binom quantile",   CAT_STAT, 3,  71, CAT_FLAG_NONE  },
    { "student",       "student(,)",         "Student-t PDF(df,x)",       CAT_STAT, 2,  67, CAT_FLAG_NONE  },
    { "student_cdf",   "student_cdf(,)",     "Student-t CDF(df,x)",       CAT_STAT, 2,  50, CAT_FLAG_NONE  },
    { "student_icdf",  "student_icdf(,)",    "t quantile",   CAT_STAT, 2,  54, CAT_FLAG_NONE  },
    { "chisquare",     "chisquare(,)",       "chi-square PDF(df,x)",      CAT_STAT, 2,  73, CAT_FLAG_NONE  },
    { "chisquare_cdf", "chisquare_cdf(,)",   "chi-square CDF(df,x)",      CAT_STAT, 2,  61, CAT_FLAG_NONE  },
    { "chisquare_icdf","chisquare_icdf(,)",  "chi-square inv(df,p)",      CAT_STAT, 2,  62, CAT_FLAG_NONE  },
    { "poisson",       "poisson(,)",         "Poisson PMF(lam,k)",        CAT_STAT, 2,  63, CAT_FLAG_NONE  },
    { "poisson_cdf",   "poisson_cdf(,)",     "Poisson CDF(lam,k)",        CAT_STAT, 2,  72, CAT_FLAG_NONE  },
    { "snedecor_cdf",  "snedecor_cdf(,,)",   "F-dist CDF(d1,d2,x)",       CAT_STAT, 3,  80, CAT_FLAG_NONE  },
    { "snedecor_icdf", "snedecor_icdf(,,)",  "F-dist inv(d1,d2,p)",       CAT_STAT, 3,  81, CAT_FLAG_NONE  },
    { "exponential",   "exponential(,)",     "exp PDF(lam,x)",            CAT_STAT, 2,  79, CAT_FLAG_NONE  },
    { "exponential_cdf","exponential_cdf(,)","exp CDF(lam,x)",            CAT_STAT, 2,  82, CAT_FLAG_NONE  },
    { "geometric",     "geometric(,)",       "geom PMF(p,k)",             CAT_STAT, 2,  83, CAT_FLAG_NONE  },
    { "geometric_cdf", "geometric_cdf(,)",   "geom CDF(p,k)",             CAT_STAT, 2,  84, CAT_FLAG_NONE  },
    { "rand",          "rand()",             "rand() uniform [0,1)",             CAT_STAT, 0,  69, CAT_FLAG_NONE  },
    { "randint",       "randint(,)",     "random integer",            CAT_STAT, 2,  68, CAT_FLAG_NONE  },
    { "stddevp", "stddevp([])", "sample std dev (n-1)", CAT_STAT, 2, 110, CAT_FLAG_NONE },
    { "reverse", "reverse([])", "reverse list", CAT_STAT, 2, 111, CAT_FLAG_NONE },
    { "cumSum", "cumSum([])", "cumulative sum of list", CAT_STAT, 2, 112, CAT_FLAG_NONE },
    { "append", "append([],)", "append item to list", CAT_STAT, 3, 113, CAT_FLAG_NONE },
    { "concat", "concat([],[])", "concatenate two lists", CAT_STAT, 5, 114, CAT_FLAG_NONE },
    { "mid", "mid([],,)", "list/str slice (0-based)", CAT_STAT, 4, 115, CAT_FLAG_NONE },
    { "remove", "remove(,[])", "remove matching items", CAT_STAT, 4, 116, CAT_FLAG_NONE },
    { "flatten", "flatten([])", "flatten nested list", CAT_STAT, 2, 117, CAT_FLAG_NONE },
    { "poisson_icdf", "poisson_icdf(,)", "Poisson inv CDF(lam,p)", CAT_STAT, 2, 118, CAT_FLAG_NONE },
    { "snedecor", "snedecor(,,)", "F-dist PDF(d1,d2,x)", CAT_STAT, 3, 119, CAT_FLAG_NONE },
    { "uniform_cdf", "uniform_cdf(,,)", "uniform CDF(a,b,x)", CAT_STAT, 3, 120, CAT_FLAG_NONE },
    { "uniform", "uniform(,,)", "uniform PDF(a,b,x)", CAT_STAT, 3, 121, CAT_FLAG_NONE },
    { "uniform_icdf", "uniform_icdf(,,)", "Uniform quantile", CAT_STAT, 3, 122, CAT_FLAG_NONE },
    { "geometric_icdf", "geometric_icdf(,)", "geom inv CDF(p,q)", CAT_STAT, 2, 123, CAT_FLAG_NONE },
    { "exponential_icdf", "exponential_icdf(,)", "exp inv CDF(lam,p)", CAT_STAT, 2, 124, CAT_FLAG_NONE },
    { "count_eq", "count_eq(,[])", "count equal to value", CAT_STAT, 4, 155, CAT_FLAG_NONE },
    { "count_inf", "count_inf(,[])", "count below value", CAT_STAT, 4, 156, CAT_FLAG_NONE },
    { "count_sup", "count_sup(,[])", "count above value", CAT_STAT, 4, 157, CAT_FLAG_NONE },
    { "deltalist", "deltalist([])", "successive differences", CAT_STAT, 2, 158, CAT_FLAG_NONE },
    { "head", "head([])", "first item", CAT_STAT, 2, 159, CAT_FLAG_NONE },
    { "tail", "tail([])", "all but first item", CAT_STAT, 2, 160, CAT_FLAG_NONE },
    { "frequencies", "frequencies([])", "relative frequencies", CAT_STAT, 2, 161, CAT_FLAG_NONE },
    { "quantile", "quantile([],)", "quantile(list,p)", CAT_STAT, 3, 162, CAT_FLAG_NONE },
    { "power_regression", "power_regression([],[])", "Power fit", CAT_STAT, 5, 163, CAT_FLAG_NONE },
    { "betad", "betad(,,)", "beta PDF(a,b,x)", CAT_STAT, 3, 164, CAT_FLAG_NONE },
    { "betad_cdf", "betad_cdf(,,)", "beta CDF(a,b,x)", CAT_STAT, 3, 165, CAT_FLAG_NONE },
    { "betad_icdf", "betad_icdf(,,)", "beta inv CDF(a,b,p)", CAT_STAT, 3, 166, CAT_FLAG_NONE },
    { "gammad", "gammad(,,)", "gamma PDF(k,rate,x)", CAT_STAT, 3, 167, CAT_FLAG_NONE },
    { "gammad_cdf", "gammad_cdf(,,)", "gamma CDF(k,rate,x)", CAT_STAT, 3, 168, CAT_FLAG_NONE },
    { "gammad_icdf", "gammad_icdf(,,)", "Gamma quantile", CAT_STAT, 3, 169, CAT_FLAG_NONE },
    { "cauchy", "cauchy(,,)", "Cauchy PDF(m,s,x)", CAT_STAT, 3, 170, CAT_FLAG_NONE },
    { "cauchy_cdf", "cauchy_cdf(,,)", "Cauchy CDF(m,s,x)", CAT_STAT, 3, 171, CAT_FLAG_NONE },
    { "cauchy_icdf", "cauchy_icdf(,,)", "Cauchy inv CDF(m,s,p)", CAT_STAT, 3, 172, CAT_FLAG_NONE },
    { "weibull", "weibull(,,)", "Weibull PDF(k,s,x)", CAT_STAT, 3, 173, CAT_FLAG_NONE },
    { "weibull_cdf", "weibull_cdf(,,)", "Weibull CDF(k,s,x)", CAT_STAT, 3, 174, CAT_FLAG_NONE },
    { "weibull_icdf", "weibull_icdf(,,)", "Weibull quantile", CAT_STAT, 3, 175, CAT_FLAG_NONE },
    { "map", "map([],x->)", "map(list,x->expression)", CAT_STAT, 6, 183, CAT_FLAG_NONE },
    { "negbinomial", "negbinomial(,,)", "neg binom PMF(r,p,k)", CAT_STAT, 3, 184, CAT_FLAG_NONE },
    { "negbinomial_cdf", "negbinomial_cdf(,,)", "Neg binom CDF", CAT_STAT, 3, 185, CAT_FLAG_NONE },
    { "negbinomial_icdf", "negbinomial_icdf(,,)", "Neg binom pct.", CAT_STAT, 3, 186, CAT_FLAG_NONE },
    { "exponential_regression", "exponential_regression([],[])", "Exp fit", CAT_STAT, 5, 187, CAT_FLAG_NONE },
    { "logarithmic_regression", "logarithmic_regression([],[])", "Log fit", CAT_STAT, 5, 188, CAT_FLAG_NONE },
    { "nInt", "nInt(,,,)", "Approx. definite int.", CAT_CALC, 4, 189, CAT_FLAG_NONE },
    { "piecewise", "piecewise(,,)", "Piecewise expression", CAT_ALG, 3, 190, CAT_FLAG_NONE },
    { "complex", "complex(,)", "Build complex value", CAT_NUM, 2, 191, CAT_FLAG_NONE },
    { "sortd", "sortd([])", "Sort descending", CAT_STAT, 2, 192, CAT_FLAG_NONE },
    { "choice", "choice([])", "Pick a list item", CAT_STAT, 2, 193, CAT_FLAG_NONE },
    { "shuffle", "shuffle([])", "Shuffle list", CAT_STAT, 2, 194, CAT_FLAG_NONE },
    { "left", "left([],)", "First n items", CAT_STAT, 3, 195, CAT_FLAG_NONE },
    { "right", "right([],)", "Last n items", CAT_STAT, 3, 196, CAT_FLAG_NONE },
    { "find", "find([],)", "Find all positions", CAT_STAT, 3, 197, CAT_FLAG_NONE },
    { "select", "select(,[])", "Filter list", CAT_STAT, 4, 198, CAT_FLAG_NONE },
    { "zip", "zip([],[])", "Pair two lists", CAT_STAT, 5, 199, CAT_FLAG_NONE },
    { "mRowAdd", "mRowAdd(,,,)", "Add scaled row", CAT_MAT, 4, 200, CAT_FLAG_NONE },
    { "rectangular_coordinates", "rectangular_coordinates([])", "To rectangular", CAT_NUM, 2, 201, CAT_FLAG_NONE },
    { "realroot", "realroot()", "Real roots or brackets", CAT_SOLVE, 1, 202, CAT_FLAG_NONE },
    { "linspace", "linspace(,,)", "Evenly spaced points", CAT_STAT, 3, 203, CAT_FLAG_NONE },
    { "range", "range(,)", "Arithmetic list", CAT_STAT, 2, 204, CAT_FLAG_NONE },
    { "prepend", "prepend([],)", "Prepend list items", CAT_STAT, 3, 205, CAT_FLAG_NONE },
    { "rotate", "rotate([],)", "Rotate list", CAT_STAT, 3, 206, CAT_FLAG_NONE },
    { "shift", "shift([],)", "Shift with zeros", CAT_STAT, 3, 207, CAT_FLAG_NONE },
    { "mRow", "mRow(,,)", "Scale one matrix row", CAT_MAT, 3, 208, CAT_FLAG_NONE },
    { "rowspace", "rowspace()", "Row space basis", CAT_MAT, 1, 209, CAT_FLAG_NONE },
    { "pivot", "pivot(,,)", "Pivot row reduction", CAT_MAT, 3, 210, CAT_FLAG_NONE },
    { "classes", "classes([],,)", "Grouped counts", CAT_STAT, 4, 211, CAT_FLAG_NONE },
    { "randNorm", "randNorm(,)", "Normal random draw", CAT_STAT, 2, 212, CAT_FLAG_NONE },
    { "randbinomial", "randbinomial(,)", "Binomial random draw", CAT_STAT, 2, 213, CAT_FLAG_NONE },
    { "evalb", "evalb()", "Evaluate truth value", CAT_ALG, 1, 214, CAT_FLAG_NONE },
    { "romberg", "romberg(,,,)", "Romberg integral", CAT_CALC, 4, 215, CAT_FLAG_NONE },
    { "tchebyshev2", "tchebyshev2()", "Chebyshev U_n(x)", CAT_ALG, 1, 216, CAT_FLAG_NONE },
    { "laguerre", "laguerre(,x,0)", "Laguerre polynomial", CAT_ALG, 5, 217, CAT_FLAG_NONE },
    { "quartile1", "quartile1([])", "Lower quartile", CAT_STAT, 2, 218, CAT_FLAG_NONE },
    { "quartile3", "quartile3([])", "Upper quartile", CAT_STAT, 2, 219, CAT_FLAG_NONE },
    { "fft", "fft([])", "Discrete Fourier transform", CAT_CALC, 2, 220, CAT_FLAG_NONE },
    { "ifft", "ifft([])", "Inverse Fourier transform", CAT_CALC, 2, 221, CAT_FLAG_NONE },
    { "normalize", "normalize([])", "Unit vector", CAT_MAT, 2, 222, CAT_FLAG_NONE },
    { "spline", "spline([],[],x,3)", "Spline interpolation", CAT_CALC, 9, 223, CAT_FLAG_NONE },
    { "count", "count([])", "Count distinct values", CAT_STAT, 2, 224, CAT_FLAG_NONE },
    { "covariance_correlation", "covariance_correlation([],[])", "Covariance and correlation", CAT_STAT, 5, 225, CAT_FLAG_NONE },
    { "isfinite", "isfinite()", "Test finite value", CAT_NUM, 1, 226, CAT_FLAG_NONE },
    { "rowAdd", "rowAdd(,,)", "Add matrix rows", CAT_MAT, 3, 227, CAT_FLAG_NONE },
    { "is_polynomial", "is_polynomial(,x)", "Test polynomial expression", CAT_ALG, 3, 228, CAT_FLAG_NONE },
    { "acos2atan", "acos2atan()", "Rewrite acos via atan", CAT_TRIG, 1, 229, CAT_FLAG_NONE },
    { "asin2atan", "asin2atan()", "Rewrite asin via atan", CAT_TRIG, 1, 230, CAT_FLAG_NONE },
    { "cos2sintan", "cos2sintan()", "Rewrite cos via sin, tan", CAT_TRIG, 1, 231, CAT_FLAG_NONE },
    { "sin2costan", "sin2costan()", "Rewrite sin via cos, tan", CAT_TRIG, 1, 232, CAT_FLAG_NONE },
    { "tan2sincos", "tan2sincos()", "Rewrite tan as sin/cos", CAT_TRIG, 1, 233, CAT_FLAG_NONE },
    { "tan2cossin2", "tan2cossin2()", "Rewrite tan; double angle", CAT_TRIG, 1, 234, CAT_FLAG_NONE },
    { "tan2sincos2", "tan2sincos2()", "Rewrite tan; double angle", CAT_TRIG, 1, 235, CAT_FLAG_NONE },
    { "trigexpand", "trigexpand()", "Expand trig expressions", CAT_TRIG, 1, 236, CAT_FLAG_NONE },
    { "exp2pow", "exp2pow()", "Exponential to power", CAT_TRIG, 1, 237, CAT_FLAG_NONE },
    { "lnexpand", "lnexpand()", "Expand logarithms", CAT_TRIG, 1, 238, CAT_FLAG_NONE },
    { "matpow", "matpow(,)", "Matrix power", CAT_MAT, 2, 239, CAT_FLAG_NONE },
    { "conjugate_gradient", "conjugate_gradient(,)", "Conjugate gradient solver", CAT_SOLVE, 2, 240, CAT_FLAG_NONE },
    { "jacobi_linsolve", "jacobi_linsolve(,)", "Jacobi iteration", CAT_SOLVE, 2, 241, CAT_FLAG_NONE },
    { "randmatrix", "randmatrix(,,,)", "Random integer matrix", CAT_MAT, 4, 242, CAT_FLAG_NONE },
    { "randvector", "randvector(,,)", "Random integer vector", CAT_MAT, 3, 243, CAT_FLAG_NONE },
    { "randgeometric", "randgeometric()", "Geometric random draw", CAT_STAT, 1, 244, CAT_FLAG_NONE },
    { "randrange", "randrange(,)", "Random integer in range", CAT_STAT, 2, 245, CAT_FLAG_NONE },
    { "area", "area([])", "Polygon area", CAT_NUM, 2, 246, CAT_FLAG_NONE },
    { "realproot", "realproot([])", "Real roots from coeffs", CAT_SOLVE, 2, 247, CAT_FLAG_NONE },
    { "singular", "singular(,x)", "Find singularities", CAT_CALC, 3, 248, CAT_FLAG_NONE },
    { "gaussquad", "gaussquad(,x,,)", "Gaussian quadrature", CAT_CALC, 5, 249, CAT_FLAG_NONE },
    { "linear_interpolate", "linear_interpolate(,,,)", "Linear sample interpolation", CAT_CALC, 4, 250, CAT_FLAG_NONE },
    { "multinomial", "multinomial(,[],[])", "Multinomial PMF", CAT_STAT, 7, 251, CAT_FLAG_NONE },
    { "pow2exp", "pow2exp()", "Power to exponential", CAT_TRIG, 1, 252, CAT_FLAG_NONE },
    { "combine", "combine(,)", "Combine selected function", CAT_ALG, 2, 253, CAT_FLAG_NONE },
    { "pythagorean", "subst('sqrt(a^2+b^2)',['a'=,'b'=])", "Hypotenuse", CAT_NUM, 7, 165, CAT_FLAG_FORMULA },
    { "circle_area", "subst('pi*r^2','r'=)", "Circle area", CAT_NUM, 1, 166, CAT_FLAG_FORMULA },
    { "sphere_volume", "subst('4*pi*r^3/3','r'=)", "Sphere volume", CAT_NUM, 1, 167, CAT_FLAG_FORMULA },
    { "cylinder_volume", "subst('pi*r^2*h',['r'=,'h'=])", "Cylinder volume", CAT_NUM, 7, 168, CAT_FLAG_FORMULA },
    { "triangle_area", "subst('b*h/2',['b'=,'h'=])", "Triangle area", CAT_NUM, 7, 169, CAT_FLAG_FORMULA },
    { "arithmetic_sum", "subst('n*(2*a+(n-1)*d)/2',['n'=,'a'=,'d'=])", "Arithmetic series sum", CAT_ALG, 12, 170, CAT_FLAG_FORMULA },
    { "geometric_sum", "subst('limit(a*(1-x^n)/(1-x),x,q)',['a'=,'q'=,'n'=])", "Geometric series sum", CAT_ALG, 12, 171, CAT_FLAG_FORMULA },
    { "quadratic_roots", "subst('[(-b+sqrt(b^2-4*a*c))/(2*a),(-b-sqrt(b^2-4*a*c))/(2*a)]',['a'=,'b'=,'c'=])", "Quadratic root formula", CAT_SOLVE, 12, 172, CAT_FLAG_FORMULA },
    { "compound_growth", "subst('a*(1+r)^n',['a'=,'r'=,'n'=])", "Compound growth", CAT_ALG, 12, 173, CAT_FLAG_FORMULA },
    { "nDeriv", "nDeriv(,x,0.001)", "Numerical derivative", CAT_CALC, 9, 155, CAT_FLAG_NONE },
    { "avgRC", "avgRC(,x,0.001)", "Average rate of change", CAT_CALC, 9, 156, CAT_FLAG_NONE },
    { "odesolve", "odesolve(,t=0..1,y,0)", "Numerical ODE solution", CAT_CALC, 12, 157, CAT_FLAG_NONE },
    { "abscissa", "abscissa([])", "Abscissa of point", CAT_NUM, 2, 157, CAT_FLAG_NONE },
    { "angle", "angle(,,)", "Directed angle BAC", CAT_TRIG, 3, 158, CAT_FLAG_NONE },
    { "colspace", "colspace()", "Column space basis", CAT_MAT, 1, 159, CAT_FLAG_NONE },
    { "cross_ratio", "cross_ratio(,,,)", "Cross-ratio of four points", CAT_NUM, 4, 160, CAT_FLAG_NONE },
    { "chisquaret", "chisquaret([],[])", "Chi-square test statistic", CAT_STAT, 5, 160, CAT_FLAG_NONE },
    { "logistic_regression", "logistic_regression([],0,)", "Logistic growth fit", CAT_STAT, 5, 161, CAT_FLAG_NONE },
    { "normalt", "normalt([,],,,0)", "Normal mean test", CAT_STAT, 7, 162, CAT_FLAG_NONE },
    { "randchisquare", "randchisquare()", "Chi-square random draw", CAT_STAT, 1, 163, CAT_FLAG_NONE },
    { "randexp", "randexp()", "Exponential random draw", CAT_STAT, 1, 164, CAT_FLAG_NONE },
    { "randfisher", "randfisher(,)", "F random draw", CAT_STAT, 2, 165, CAT_FLAG_NONE },
    { "randmarkov", "randmarkov([],0)", "Markov transition matrix", CAT_STAT, 4, 166, CAT_FLAG_NONE },
    { "randmultinomial", "randmultinomial([],[])", "Random category draw", CAT_STAT, 5, 167, CAT_FLAG_NONE },
    { "randperm", "randperm()", "Random permutation", CAT_STAT, 1, 168, CAT_FLAG_NONE },
    { "randpoisson", "randpoisson()", "Poisson random draw", CAT_STAT, 1, 169, CAT_FLAG_NONE },
    { "randstudent", "randstudent()", "Student t random draw", CAT_STAT, 1, 170, CAT_FLAG_NONE },
    { "accumulate_head_tail", "accumulate_head_tail([],,)", "Sum list ends", CAT_STAT, 4, 171, CAT_FLAG_NONE },
    { "atrig2ln", "atrig2ln()", "Inverse trig as complex log", CAT_TRIG, 1, 172, CAT_FLAG_NONE },
    { "exp2list", "exp2list()", "Or equations to list", CAT_ALG, 1, 173, CAT_FLAG_NONE },
    { "list2exp", "list2exp([],x)", "List to OR of equations", CAT_ALG, 4, 174, CAT_FLAG_NONE },
    { "expln2trig", "expln2trig()", "Exp/log to trig", CAT_TRIG, 1, 175, CAT_FLAG_NONE },
    { "expr", "expr()", "Evaluate math string", CAT_ALG, 1, 176, CAT_FLAG_NONE },
    { "interval2center", "interval2center()", "Interval midpoint", CAT_NUM, 1, 177, CAT_FLAG_NONE },
    { "powexpand", "powexpand()", "Expand exponent", CAT_TRIG, 1, 178, CAT_FLAG_NONE },
    { "rationalroot", "rationalroot()", "Rational polynomial roots", CAT_SOLVE, 1, 179, CAT_FLAG_NONE },
    { "sum_riemann", "sum_riemann(,[n,k])", "Riemann sum limit", CAT_CALC, 7, 180, CAT_FLAG_NONE },
    { "truncate", "truncate(,x,)", "Truncate polynomial degree", CAT_ALG, 4, 181, CAT_FLAG_NONE },

    /* R6 ordinary catalog additions */
    { "cdf", "cdf(,)", "Cumulative distribution", CAT_STAT, 2, 110, CAT_FLAG_NONE },
    { "icdf", "icdf(,)", "Inverse distribution / quantile", CAT_STAT, 2, 111, CAT_FLAG_NONE },
    { "studentt", "studentt([,],,,0)", "Student t test; 0 two-sided", CAT_STAT, 7, 112, CAT_FLAG_NONE },
    { "gauss_seidel_linsolve", "gauss_seidel_linsolve(,)", "Gauss-Seidel iteration", CAT_SOLVE, 2, 113, CAT_FLAG_NONE },
    { "delrows", "delrows(,)", "Delete matrix rows", CAT_MAT, 2, 114, CAT_FLAG_NONE },
    { "delcols", "delcols(,)", "Delete matrix columns", CAT_MAT, 2, 115, CAT_FLAG_NONE },
    { "adjoint_matrix", "adjoint_matrix()", "Characteristic & adjoint polys", CAT_MAT, 1, 184, CAT_FLAG_NONE },
    { "rectangular2spherical", "rectangular2spherical([,,])", "XYZ to spherical", CAT_TRIG, 4, 117, CAT_FLAG_NONE },
    { "spherical2rectangular", "spherical2rectangular([,,])", "Spherical to XYZ", CAT_TRIG, 4, 118, CAT_FLAG_NONE },
    { "ordinate", "ordinate()", "Y coordinate", CAT_NUM, 1, 119, CAT_FLAG_NONE },
    { "is_collinear", "is_collinear(,,)", "Are three points collinear?", CAT_NUM, 3, 120, CAT_FLAG_NONE },
    { "Heaviside", "Heaviside()", "Unit step function", CAT_CALC, 1, 121, CAT_FLAG_NONE },
    { "Dirac", "Dirac()", "Dirac delta distribution", CAT_CALC, 1, 122, CAT_FLAG_NONE },
    { "Ei", "Ei()", "Exponential integral", CAT_CALC, 1, 123, CAT_FLAG_NONE },
    { "Si", "Si()", "Sine integral", CAT_CALC, 1, 124, CAT_FLAG_NONE },
    { "Ci", "Ci()", "Cosine integral", CAT_CALC, 1, 125, CAT_FLAG_NONE },
    { "equal2diff", "equal2diff()", "Equation to difference", CAT_ALG, 1, 126, CAT_FLAG_NONE },
    { "equal2list", "equal2list()", "Equation to two sides", CAT_ALG, 1, 127, CAT_FLAG_NONE },
    { "unapply", "unapply(,x)", "Expression to function", CAT_ALG, 3, 128, CAT_FLAG_NONE },
    { "function_diff", "function_diff()", "Derivative of callable function", CAT_CALC, 1, 183, CAT_FLAG_NONE },
    { "isinf", "isinf()", "Test infinity", CAT_NUM, 1, 185, CAT_FLAG_NONE },
    { "isnan", "isnan()", "Test NaN / undefined", CAT_NUM, 1, 186, CAT_FLAG_NONE },
    { "center2interval", "center2interval([],)", "Class centers to intervals", CAT_STAT, 3, 187, CAT_FLAG_NONE },
    { "halftan_hyp2exp", "halftan_hyp2exp()", "Half angle / hyperbolic rewrite", CAT_TRIG, 1, 188, CAT_FLAG_NONE },
    { "seqsolve", "seqsolve(,[x,n],)", "Solve recurrence by iteration", CAT_SOLVE, 8, 129, CAT_FLAG_NONE },
    { "parabolic_interpolate", "parabolic_interpolate(,,,)", "Parabolic interpolation", CAT_NUM, 4, 189, CAT_FLAG_NONE },
    { "critical", "critical(,x)", "Stationary points", CAT_CALC, 3, 109, CAT_FLAG_NONE },
    { "preval", "preval(,,,x)", "F(b)-F(a)", CAT_CALC, 5, 110, CAT_FLAG_NONE },
    { "lower", "lower()", "Lower triangular part", CAT_MAT, 1, 112, CAT_FLAG_NONE },
    { "upper", "upper()", "Upper triangular part", CAT_MAT, 1, 113, CAT_FLAG_NONE },
    { "is_included", "is_included([],[])", "Subset inclusion", CAT_ALG, 5, 131, CAT_FLAG_NONE },
    { "is_parallel", "is_parallel(line(,),line(,))", "Are two lines parallel?", CAT_NUM, 11, 190, CAT_FLAG_NONE },
    { "is_perpendicular", "is_perpendicular(line(,),line(,))", "Are two lines perpendicular?", CAT_NUM, 11, 191, CAT_FLAG_NONE },
    { "is_concyclic", "is_concyclic(,,,)", "Are four points concyclic?", CAT_NUM, 4, 192, CAT_FLAG_NONE },
    { "is_coplanar", "is_coplanar(,,,)", "Are four points coplanar?", CAT_NUM, 4, 193, CAT_FLAG_NONE },

};

static constexpr int kCatalogCount = (int)(sizeof(kCatalog) / sizeof(kCatalog[0]));

// O(1) at runtime. Exact name binding is compiled from the two canonical
// inventories, so reordering or adding entries cannot silently swap help.
static constexpr bool sameName(const char *a,const char *b) {
    while (*a && *a==*b) { ++a; ++b; }
    return *a==*b;
}
// An insertion recipe is data, not the label drawn on a card. Both
// pickers consume it. Reject a typo that changes the command spelling,
// crosses delimiters, or places the initial caret inside a value/token.
static constexpr char catalogCloser(char c) {
    return c=='(' ? ')' : c=='[' ? ']' : c=='{' ? '}' : 0;
}
static constexpr bool catalogRecipesWellFormed() {
    for (const auto &e:kCatalog) {
        int nameLen=0, len=0;
        // Formula lookup labels are intentionally NOT evaluator names:
        // recipes use the existing subst command with quoted symbols.
        const bool formula=e.flags&CAT_FLAG_FORMULA;
        const char *command=formula ? "subst" : e.name;
        for (;command[nameLen];++nameLen)
            if (e.tmpl[nameLen]!=command[nameLen]) return false;
        for (;e.tmpl[len];++len) {}
        if (len<nameLen+2 || e.tmpl[nameLen]!='(' || e.tmpl[len-1]!=')' ||
            e.cursor_back<0 || e.cursor_back>len-nameLen-1) return false;
        const int caret=len-e.cursor_back;
        if (formula && (caret<=nameLen || e.tmpl[caret-1]!='=')) return false;
        if (caret==len && len!=nameLen+2) return false;
        const auto isEdge=[](char c) {
            return c=='(' || c=='[' || c=='{' || c=='=' || c==',';
        };
        const char next=e.tmpl[caret];
        if (caret<len && !isEdge(e.tmpl[caret-1]) &&
            next!=')' && next!=']' && next!='}' && next!=',') return false;
        char stack[32]{};
        unsigned depth=0;
        bool quoted=false,escaped=false;
        for (int i=nameLen;i<len;++i) {
            const char c=e.tmpl[i];
            if (quoted) {
                if (escaped) escaped=false;
                else if (c=='\\') escaped=true;
                else if (c=='"') quoted=false;
                if (i==caret) return false;
            } else if (c=='"') quoted=true;
            else if (const char closer=catalogCloser(c)) {
                if (depth==sizeof(stack)) return false;
                stack[depth++]=closer;
            } else if (c==')' || c==']' || c=='}') {
                if (!depth || stack[--depth]!=c || (!depth && i!=len-1)) return false;
            }
        }
        if (depth || quoted) return false;
    }
    return true;
}
static_assert(catalogRecipesWellFormed(),"MATH/Complete template or initial caret is malformed");

struct GuideCatalogIds {
    uint16_t values[guide::count]{};
    bool complete=true;
    constexpr GuideCatalogIds() {
        for (unsigned n=0;n<guide::count;++n) {
            const char *name=guide::catalog[n].name;
            // In this Giac build log is the natural logarithm. Its help
            // is shared with ln, not the base-10 keyboard operation.
            if (sameName(name,"log")) name="ln";
            unsigned i=0;
            while (i<unsigned(kCatalogCount) && !sameName(name,kCatalog[i].name)) ++i;
            if (i==unsigned(kCatalogCount)) complete=false;
            values[n]=uint16_t(i);
        }
    }
};
static constexpr GuideCatalogIds kGuideIds{};
static_assert(kGuideIds.complete,"Completion command needs an exact Math help link");
int calcCatalogGuideId(unsigned guideIndex) {
    return guideIndex<guide::count ? kGuideIds.values[guideIndex] : -1;
}

static_assert(sizeof(kCatalog) / sizeof(kCatalog[0]) <= CALC_CATALOG_MAX,
              "kCatalog exceeds CALC_CATALOG_MAX");

const char *calcCatalogCatName(uint8_t cat) {
    return (cat < CAT_COUNT) ? kCatNames[cat] : "All";
}

int calcCatalogTotalCount(void) {
    return kCatalogCount;
}

struct StableCatalog {
    CalcCatalogEntry row[kCatalogCount]{};
    constexpr StableCatalog() {
        for (unsigned i=0;i<kCatalogCount;++i) {
            const auto &r=kCatalog[i];row[i]={r.name,r.cat,r.cursor_back,r.freq,r.flags};
        }
    }
};
static constexpr StableCatalog kStableCatalog;
const CalcCatalogEntry *calcCatalogGet(int index) {
    if (index < 0 || index >= kCatalogCount) return NULL;
    return &kStableCatalog.row[index];
}

static constexpr char lowerAscii(char c) {
    return c >= 'A' && c <= 'Z' ? (char)(c + ('a' - 'A')) : c;
}

/* Materialize stable indices in flash at compile time. The menu no longer
 * sorts hundreds of entries on-device every time it opens or search changes. */
// 450 ordinals fit in nine bits. Two byte-addressed planes, no unaligned loads.
struct Ids9 {
    uint8_t lo[kCatalogCount]{},hi[(kCatalogCount+7)/8]{};
    constexpr unsigned operator[](unsigned i) const {
        return lo[i] | (((hi[i>>3]>>(i&7))&1u)<<8);
    }
    constexpr void set(unsigned i,unsigned v) {
        lo[i]=uint8_t(v);unsigned m=1u<<(i&7);
        hi[i>>3]=uint8_t((hi[i>>3]&~m)|(v&256?m:0));
    }
};
static_assert(kCatalogCount<=512,"nine-bit catalog index");
struct CatalogOrder {
    Ids9 idx{};
    constexpr explicit CatalogOrder(bool demoteQuick) {
        for (int i = 0; i < kCatalogCount; ++i) {
            int j = i;
            while (j > 0 && rank(idx[j - 1], demoteQuick) > rank(i, demoteQuick)) {
                idx.set(j,idx[j-1]);
                --j;
            }
            idx.set(j,i);
        }
    }
private:
    static constexpr int rank(int index, bool demoteQuick) {
        const auto &e = kCatalog[index];
        if (!demoteQuick) return e.freq;
        if (e.flags & CAT_FLAG_QUICK) return 256 + e.freq;
        // Numeric roots, systems, inverses, divisibility and averages.
        // This is a stable estimate of everyday use, not usage logging.
        const int home = (e.flags & CAT_HOME_MASK) >> 1;
        return home ? home - 6 : e.freq;
    }
};

static constexpr CatalogOrder kBrowseOrder(true);
static constexpr CatalogOrder kSearchOrder(false);

static constexpr int kWords = (kCatalogCount + 31) / 32;

// No ARMv5 rbit: isolate the first bit, then use the native clz.
static inline unsigned firstBit(uint32_t word) {
    return 31u - unsigned(__builtin_clz(word & (0u-word)));
}

static constexpr int canonicalIndex(const char *name) {
    for (int i=0;i<kCatalogCount;++i)
        if (sameName(name,kCatalog[i].name)) return i;
    return -1;
}

// Search-only synonyms, not inserted CAS syntax. 0 means no match.
static constexpr int kEnglishAliasTargets[]={-1,canonicalIndex("ceil"),
                                             canonicalIndex("tran"),canonicalIndex("eigenvals")};
static_assert(kEnglishAliasTargets[1]>=0 && kEnglishAliasTargets[2]>=0 &&
              kEnglishAliasTargets[3]>=0,"English alias target missing");

int CalcCatalogMatches::operator[](int index) const {
    if (index < 0 || index >= kCatalogCount) return -1;
    if (mode==Browse) return kBrowseOrder.idx[index];
    int group=0;
    if (mode==Ranked) {
        if (index>=end[InitialsInfix]) return -1;
        while (index>=end[group]) ++group;
        if (group) index-=end[group-1];
        if (group==InitialsInfix && englishAlias) {
            if (!index) return kEnglishAliasTargets[englishAlias];
            --index;
        }
    }
    for (int i=0; i<kWords; ++i) {
        for (uint32_t word=bits[group][i]; word; word&=word-1) {
            if (index--) continue;
            const int pos=i*32+firstBit(word);
            return mode==Ranked ? kSearchOrder.idx[pos] : pos;
        }
    }
    return -1;
}

// The physical key legends type A-Z only. A prefix with at least three
// letters may bridge a digit or '_' (e.g. listmat, normalcdf). Do not
// change the short searches "ln"/"lo" or accept an arbitrary subsequence.
// Test literal substrings independently, including punctuation and digits.
static int matchName(const char *s,const char *q,bool canBridge) {
    const char first=*q;
    for (const char *p=s; *p; ++p) {
        if (lowerAscii(*p)!=first) continue;
        int i=1;
        while (q[i] && lowerAscii(p[i])==q[i]) ++i;
        if (!q[i]) return p==s ? 0 : 1;
    }
    if (!canBridge || lowerAscii(*s)!=first) return -1;
    while (*q) {
        while (*s=='_' || (*s>='0' && *s<='9')) ++s;
        if (lowerAscii(*s++)!=*q++) return -1;
    }
    return 0;
}

static constexpr unsigned maxCommandLength() {
    unsigned max=0;
    for (const auto &entry:kCatalog) {
        unsigned len=0;
        for (const char *p=entry.name; *p; ++p) ++len;
        if (len>max) max=len;
    }
    return max;
}
static constexpr unsigned kMaxCommandLength=maxCommandLength();

// The guide's 43 usage examples stay separate. The searchable command
// completion inventory is exactly MATH, in stable ASCII lexical order.
struct CompletionIndex {
    Ids9 id{};
    uint16_t first[27]{};
    bool asciiInitials=true;

    static constexpr bool before(const char *a,const char *b) {
        while (*a && lowerAscii(*a)==lowerAscii(*b)) { ++a; ++b; }
        return lowerAscii(*a)<lowerAscii(*b);
    }
    constexpr CompletionIndex() {
        for (unsigned n=0;n<kCatalogCount;++n) {
            const char *name=kCatalog[n].name;
            asciiInitials &= unsigned(lowerAscii(name[0])-'a')<26;
            unsigned at=n;
            while (at && before(name,kCatalog[id[at-1]].name)) {
                id.set(at,id[at-1]);
                --at;
            }
            id.set(at,n);
        }
        unsigned at=0;
        for (unsigned lead=0;lead<26;++lead) {
            first[lead]=uint16_t(at);
            while (at<kCatalogCount && lowerAscii(kCatalog[id[at]].name[0])==int('a'+lead)) ++at;
        }
        first[26]=uint16_t(at);
    }
};

static_assert(kCatalogCount<=UINT16_MAX,"catalog completion index width");
static constexpr CompletionIndex kCompletionIndex;
static_assert(kCompletionIndex.asciiInitials && kCompletionIndex.first[26]==kCatalogCount,
              "completion index needs letter-led ASCII command names");

// The initial character is already guaranteed by the bucket. Use a bounded
// prefix, not strlen, so the editor can query up to its current cursor.
static int compareCompletionSuffix(const char *name,const char *key,unsigned len) {
    for (unsigned i=1;i<len;++i) {
        const int d=lowerAscii(name[i])-key[i];
        if (d) return d;
    }
    return 0;
}

CalcCatalogPrefixRange calcCatalogCompletionPrefix(const char *prefix,unsigned len) {
    if (!prefix || !len || len>kMaxCommandLength) return {0,0};
    const unsigned lead=lowerAscii(prefix[0])-'a';
    if (lead>=26) return {0,0};
    unsigned lo=kCompletionIndex.first[lead];
    const unsigned end=kCompletionIndex.first[lead+1u];
    if (lo==end) return {0,0};
    if (len==1) return {uint16_t(lo),uint16_t(end-lo)};

    char key[kMaxCommandLength];  // byte zero was already matched by the bucket
    for (unsigned i=1;i<len;++i) {
        const char c=lowerAscii(prefix[i]);
        if (unsigned(c-'a')>=26 && unsigned(c-'0')>=10 && c!='_') return {0,0};
        key[i]=c;
    }
    unsigned hi=end;
    while (lo<hi) {
        const unsigned mid=lo+(hi-lo)/2;
        if (compareCompletionSuffix(kStableCatalog.row[kCompletionIndex.id[mid]].name,key,len)<0) lo=mid+1;
        else hi=mid;
    }
    const unsigned begin=lo;
    if (begin==end || compareCompletionSuffix(kStableCatalog.row[kCompletionIndex.id[begin]].name,key,len))
        return {0,0};
    ++lo;
    hi=end;
    while (lo<hi) {
        const unsigned mid=lo+(hi-lo)/2;
        if (compareCompletionSuffix(kStableCatalog.row[kCompletionIndex.id[mid]].name,key,len)<=0) lo=mid+1;
        else hi=mid;
    }
    return {uint16_t(begin),uint16_t(lo-begin)};
}

int calcCatalogCompletionId(unsigned ordinal) {
    return ordinal<kCatalogCount ? kCompletionIndex.id[ordinal] : -1;
}

// Inverted name index in rank order, and fixed category membership in
// catalog order. The final hit is always verified against the command name.
struct CatalogIndex {
    uint32_t letters[26][kWords]{};
    Ids9 initialRank{}; // one occurrence per command, not 26 mostly-empty bit planes
    uint32_t category[CAT_COUNT][kWords]{};
    uint32_t categoryRanked[CAT_COUNT][kWords]{};
    uint16_t size[CAT_COUNT]{};
    constexpr CatalogIndex() {
        unsigned next[26]{};
        for(unsigned c=0;c<26;++c)next[c]=kCompletionIndex.first[c];
        for (int pos=0; pos<kCatalogCount; ++pos) {
            const unsigned c=kCatalog[pos].cat;
            category[c][pos/32]|=1u<<(pos%32);
            ++size[c];
            const unsigned i=kSearchOrder.idx[pos];
            const uint32_t bit=1u<<(pos%32);
            categoryRanked[kCatalog[i].cat][pos/32]|=bit;
            const unsigned first=lowerAscii(kCatalog[i].name[0])-'a';
            if (first<26) initialRank.set(next[first]++,pos);
            const char *name=kCatalog[i].name;
            for (const char *p=name; *p; ++p) {
                const char lower=lowerAscii(*p);
                const unsigned ch=lower-'a';
                if (ch<26) letters[ch][pos/32]|=bit;
            }
        }
    }
};
static constexpr CatalogIndex kIndex;

// ARMv5 has no native population count. Parallel reduction keeps one-key
// searches independent of how many command names contain the letter.
static inline unsigned countBits(uint32_t x) {
    x-=(x>>1)&0x55555555u;
    x=(x&0x33333333u)+((x>>2)&0x33333333u);
    return (((x+(x>>4))&0x0f0f0f0fu)*0x01010101u)>>24;
}

static __attribute__((noinline)) int matchSingle(uint8_t cat,unsigned letter,
                                                 CalcCatalogMatches *out) {
    using M=CalcCatalogMatches;
    unsigned prefixes=0,names=0;
    for (int i=0;i<kWords;++i) {
        uint32_t all=kIndex.letters[letter][i];
        if (cat!=CAT_ALL) all&=kIndex.categoryRanked[cat][i];
        out->bits[M::NamePrefix][i]=0;
        out->bits[M::NameSubstring][i]=all;
        names+=countBits(all);
    }
    for(unsigned p=kCompletionIndex.first[letter];p<kCompletionIndex.first[letter+1];++p){
        const unsigned pos=kIndex.initialRank[p],w=pos>>5;
        const uint32_t mask=1u<<(pos&31);
        if(out->bits[M::NameSubstring][w]&mask){
            out->bits[M::NamePrefix][w]|=mask;out->bits[M::NameSubstring][w]^=mask;++prefixes;
        }
    }
    out->end[M::NamePrefix]=out->end[M::InitialsExact]=prefixes;
    out->end[M::NameSubstring]=out->end[M::InitialsPrefix]=out->end[M::InitialsInfix]=names;
    return names;
}


// Build-time source generation guard; these helpers and their literals need no
// runtime storage. NUL boundaries separate adjacent fields unambiguously.
static constexpr uint32_t stampText(uint32_t h,const char *s){
    do{h=(h^uint8_t(*s))*16777619u;}while(*s++);return h;
}
static constexpr uint32_t rankedStamp(){
    uint32_t h=2166136261u;for(unsigned i=0;i<kCatalogCount;++i)h=stampText(h,kCatalog[kSearchOrder.idx[i]].name);return h;
}
#include "CalcCatalogPinyinR11.inc"
static_assert(rankedStamp()==kRankStamp,"rerun catalog-pinyin/compact-r11.py after changing catalogue ranks");
static constexpr unsigned searchRank(unsigned i) {
    for(unsigned pos=0;pos<kCatalogCount;++pos) if(kSearchOrder.idx[pos]==i)return pos;
    return 0;
}
static constexpr uint16_t kAliasRank[]={0,searchRank(kEnglishAliasTargets[1]),searchRank(kEnglishAliasTargets[2]),searchRank(kEnglishAliasTargets[3])};
static inline unsigned pinBits(unsigned pos) {
    const uint8_t *b=kPinyinEntries+(pos>>3);
    return (unsigned(b[0])|(unsigned(b[1])<<8)|(unsigned(b[2])<<16))>>(pos&7);
}

static __attribute__((noinline)) int matchPinyin(uint8_t cat,const char *query,
                                                CalcCatalogMatches *out,int names) {
    using M=CalcCatalogMatches;
    const unsigned bucket=(query[0]-'a')*26u+(query[1]-'a');
    const unsigned end=kPinyinBucket[bucket+1];
    unsigned i=kPinyinBucket[bucket];
    if (i==end) return names;

    // Buckets contain full keys in lexical order (exact before extensions),
    // then flagged suffixes. The latter can only add previously unseen rows.
    uint16_t exact=0,prefix=0,inside=0;
    bool haveInside=false;
    while (i<end) {
        const unsigned head=pinBits(i),pos=head&511u,count=(head>>10)&7u;
        const bool suffix=head&512;
        unsigned tail=i+13;
        i=tail+5*count;
        const unsigned word=pos/32,mask=1u<<(pos%32);
        if (cat!=CAT_ALL && !(kIndex.categoryRanked[cat][word]&mask)) continue;
        unsigned j=0;
        for(;query[j+2] && j<count;++j,tail+=5) if((pinBits(tail)&31u)!=unsigned(query[j+2]-'a'))break;
        if(query[j+2])continue;
        if ((out->bits[0][word]|out->bits[1][word]|out->bits[2][word]|out->bits[3][word])&mask) continue;
        if (suffix) {
            if (!haveInside) {
                for (int j=0;j<kWords;++j) out->bits[M::InitialsInfix][j]=0;
                haveInside=true;
            }
            auto &group=out->bits[M::InitialsInfix][word];
            if (!(group&mask)) {group|=mask;++inside;}
        } else if (j==count) {out->bits[M::InitialsExact][word]|=mask;++exact;}
        else {out->bits[M::InitialsPrefix][word]|=mask;++prefix;}
    }
    out->end[M::InitialsExact]+=exact;
    out->end[M::NameSubstring]+=exact;
    out->end[M::InitialsPrefix]=names+exact+prefix;
    return names+exact+prefix+inside;
}

static unsigned englishAlias(const char *query,unsigned length,unsigned first) {
    unsigned id;
    const char *alias;
    switch (length) {
    case 7: if (first!='c'-'a') return 0; id=1; alias="ceiling"; break;
    case 9: if (first!='t'-'a') return 0; id=2; alias="transpose"; break;
    case 11: if (first!='e'-'a') return 0; id=3; alias="eigenvalues"; break;
    default: return 0;
    }
    do { ++query; ++alias; } while (*alias && *alias==*query);
    return *alias ? 0 : id;
}

int calcCatalogFilter(uint8_t cat,const char *query,CalcCatalogMatches *out,int max_out) {
    using M=CalcCatalogMatches;
    if (!out || max_out<=0 || cat>=CAT_COUNT) return 0;
    if (!query || !*query) {
        if (cat==CAT_ALL) {
            out->mode=CalcCatalogMatches::Browse;
            return max_out<kCatalogCount ? max_out : kCatalogCount;
        }
        out->mode=CalcCatalogMatches::Category;
        for (int i=0;i<kWords;++i) out->bits[0][i]=kIndex.category[cat][i];
        const int count=kIndex.size[cat];
        return count<max_out ? count : max_out;
    }

    out->mode=CalcCatalogMatches::Ranked;
    out->englishAlias=0;
    const unsigned first=lowerAscii(*query)-'a';
    if (first<26 && !query[1]) {
        const int count=matchSingle(cat,first,out);
        return count<max_out ? count : max_out;
    }
    uint32_t letters=0;
    bool pinyin=bool(query[1]);
    static_assert(kMaxCommandLength>=kPinyinMaxLength && kMaxCommandLength>=11,
                  "longest search key must fit normalized query");
    char key[kMaxCommandLength+1];
    unsigned len=0;
    for (; query[len]; ++len) {
        if (len==kMaxCommandLength) {
            for (auto &last:out->end) last=0;
            return 0;
        }
        key[len]=lowerAscii(query[len]);
        const unsigned ch=key[len]-'a';
        if (ch<26) letters|=1u<<ch;
        else pinyin=false;
    }
    key[len]='\0';
    const bool bridge=pinyin && len>=3;
    uint32_t candidates[kWords];
    if (letters) {
        const unsigned lead=firstBit(letters);
        for (int i=0;i<kWords;++i) candidates[i]=kIndex.letters[lead][i];
        letters&=letters-1;
        for (; letters; letters&=letters-1) {
            const auto &column=kIndex.letters[firstBit(letters)];
            for (int i=0;i<kWords;++i) candidates[i]&=column[i];
        }
    } else {
        // A direct caller may search for digits/punctuation alone.
        for (auto &word:candidates) word=~uint32_t(0);
        candidates[kWords-1]>>=(32-kCatalogCount%32)%32;
    }
    uint16_t namePrefixes=0,names=0;
    for (int i=0;i<kWords;++i) {
        uint32_t prefix=0,other=0;
        for (uint32_t hits=cat==CAT_ALL ? candidates[i] : (candidates[i]&kIndex.categoryRanked[cat][i]); hits; hits&=hits-1) {
            const unsigned bit=firstBit(hits);
            const int group=matchName(kStableCatalog.row[kSearchOrder.idx[i*32+bit]].name,key,bridge);
            if (group<0) continue;
            if (group) other|=1u<<bit;
            else {prefix|=1u<<bit;++namePrefixes;}
            ++names;
        }
        out->bits[M::NamePrefix][i]=prefix;
        out->bits[M::NameSubstring][i]=other;
        out->bits[M::InitialsExact][i]=out->bits[M::InitialsPrefix][i]=0;
    }
    out->end[0]=out->end[1]=namePrefixes;
    out->end[M::NameSubstring]=out->end[M::InitialsPrefix]=names;
    // Don't visit the pinyin ROM or its code on empty/single-letter searches.
    int count=pinyin && len<=kPinyinMaxLength ? matchPinyin(cat,key,out,names) : names;
    if (pinyin && len>=7) {
        const unsigned a=englishAlias(key,len,first);
        if (a) {
            const unsigned entry=kEnglishAliasTargets[a], pos=kAliasRank[a], word=pos/32;
            const uint32_t mask=1u<<(pos%32);
            if ((cat==CAT_ALL || kStableCatalog.row[entry].cat==cat) &&
                !((out->bits[0][word]|out->bits[1][word]|out->bits[2][word]|out->bits[3][word])&mask)) {
                out->englishAlias=a;
                auto &inside=out->bits[M::InitialsInfix][word];
                if (count>out->end[M::InitialsPrefix] && (inside&mask)) inside&=~mask;
                else ++count;
            }
        }
    }
    out->end[M::InitialsInfix]=count;
    return count<max_out ? count : max_out;
}

#include "CalcCatalogTextR11.inc"
static constexpr uint32_t sourceStamp(){
    constexpr const char *zhName[]={
#include "CalcCatalogZhNames.h"
    };
    constexpr const char *enDetail[]={
#include "CalcCatalogEnDetail.h"
    };
    constexpr const char *zhDetail[]={
#include "CalcCatalogZhDetail.h"
    };
    static_assert(sizeof(zhName)/sizeof(*zhName)==kCatalogCount && sizeof(enDetail)==sizeof(zhName) && sizeof(zhDetail)==sizeof(zhName));
    uint32_t h=2166136261u;
    for(unsigned i=0;i<kCatalogCount;++i){
        const auto &r=kCatalog[i];
        h=stampText(h,r.name);h=stampText(h,r.tmpl);h=stampText(h,r.hint);
        h=stampText(h,zhName[i]);h=stampText(h,enDetail[i]);h=stampText(h,zhDetail[i]);
    }
    return h;
}
static_assert(kTextRows==kCatalogCount && sourceStamp()==kTextStamp,"rerun ui-font/pack-catalog-r11.py after editing catalogue text");
const char *calcCatalogRecipe(int i,CalcCatalogRecipeBuffer &out) {
    const auto *e=calcCatalogGet(i);out[0]=0;if(!e)return out;
    const char *s=reinterpret_cast<const char*>(kTails+kTailOffset[kTailId[i]]);
    char *d=out;
    if(*s=='('){const char *n=e->name;while(*n)*d++=*n++;}
    strcpy(d,s);return out;
}
static const char *readText(int i,unsigned col,CalcCatalogDetailBuffer &out) {
    const auto *e=calcCatalogGet(i);if(!e){out[0]=0;return out;}
    const uint32_t block=kTextBlock[col*kTextBlocks+(unsigned(i)>>2)];
    unsigned offset=uint16_t(block);
    switch(unsigned(i)&3u){
        case 3:offset+=(block>>26)&31; // fall through
        case 2:offset+=(block>>21)&31; // fall through
        case 1:offset+=(block>>16)&31;
    }
    const uint8_t *p=kTextBlob+offset;
    unsigned bit=0;char *d=out;
    if(col&1)*d++=0x1f;
    for(;;){
        const unsigned head=(((unsigned(*p)<<16)|(unsigned(p[1])<<8)|p[2])>>(8-bit))&65535;
        const unsigned fast=kFast[head>>8];
        unsigned n=fast>>12, id=fast&4095;
        if(!n){
            n=9;while(n<kCodeMax && (head>>(16-n))>=kLimit[n])++n;
            id=(head>>(16-n))+kAdjust[n];
        }
        bit+=n;p+=bit>>3;bit&=7;
        const unsigned u=kLeaf[id];
        if(!u){*d=0;return out;}
        if(u==1){const char *s=e->name;while(*s)*d++=*s++;continue;}
        if(u<128){*d++=char(u);continue;}
        if(u>=0xa000&&u<0xc000){
            const uint8_t *s=kPhrase+u-0xa000;unsigned len=*s++;
            do{*d++=char(*s++);}while(--len);continue;
        }
        if(u>=2048){*d++=char(0xe0|(u>>12));*d++=char(0x80|((u>>6)&63));}
        else *d++=char(0xc0|(u>>6));
        *d++=char(0x80|(u&63));
    }
}
const char *calcCatalogShort(int i,bool zh,CalcCatalogDetailBuffer &out) {return readText(i,zh?1:0,out);}
const char *calcCatalogDetailZh(int i,CalcCatalogDetailBuffer &out) {return readText(i,3,out);}
const char *calcCatalogDetailEn(int i,CalcCatalogDetailBuffer &out) {return readText(i,2,out);}
