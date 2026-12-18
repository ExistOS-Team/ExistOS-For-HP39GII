#include "CalcCatalog.h"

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
static constexpr CalcCatalogEntry kCatalog[] = {
    /* ==================== Calculus & Transforms (CAT_CALC) ==================== */
    { "diff",          "diff(,x)",           "diff(f,x) or Jacobian",     CAT_CALC, 3,   1, CAT_FLAG_QUICK },
    { "int",           "int(,x)",            "int(f,x[,a,b]) integral",   CAT_CALC, 3,   2, CAT_FLAG_QUICK },
    { "limit",         "limit(,x,0)",        "limit(f,x,pt[,dir])",       CAT_CALC, 5,   7, CAT_FLAG_QUICK },
    { "series",        "series(,x,0,5)",     "series(f,x,pt,order)",      CAT_CALC, 7,   8, CAT_FLAG_QUICK },
    { "sum",           kSumTemplate,        "sum(expr,x,lo,hi)",         CAT_CALC, kSumCursorBack,  10, CAT_FLAG_QUICK },
    { "desolve",       "desolve(,y)",        "desolve(ode,y) ODE",        CAT_CALC, 3,  11, CAT_FLAG_NONE  },
    { "implicit_diff", "implicit_diff(,x,y)","implicit_diff(eq,x,y[,n])", CAT_CALC, 5,  12, CAT_FLAG_NONE  },
    { "laplace",       "laplace(,x,s)",      "laplace(f,x,s)",            CAT_CALC, 5,  18, CAT_FLAG_NONE  },
    { "ilaplace",      "ilaplace(,s,x)",     "ilaplace(F,s,x)",           CAT_CALC, 5,  19, CAT_FLAG_NONE  },
    { "product",       "product(,x,1,10)",   "product(expr,x,a,b)",       CAT_CALC, 8,  29, CAT_FLAG_NONE  },
    { "taylor",        "taylor(,x=0,5)",     "taylor(f,x=pt,order)",      CAT_CALC, 7,  46, CAT_FLAG_NONE  },
    { "integrate",     "integrate(,x)",      "integrate(f,x[,a,b])",      CAT_CALC, 3,  95, CAT_FLAG_QUICK },
    { "ztrans",        "ztrans(,n,z)",       "ztrans(seq,n,z) Z-xform",   CAT_CALC, 5,  28, CAT_FLAG_NONE  },
    { "invztrans",     "invztrans(,z,n)",    "invztrans(F,z,n) inv Z",    CAT_CALC, 5,  48, CAT_FLAG_NONE  },
    { "residue",       "residue(,x,0)",      "residue(f,x,pt)",           CAT_CALC, 5,  44, CAT_FLAG_NONE  },
    { "fMin",          "fMin(,x)",           "fMin(f,x) min point",       CAT_CALC, 3,  38, CAT_FLAG_NONE  },
    { "fMax",          "fMax(,x)",           "fMax(f,x) max point",       CAT_CALC, 3,  39, CAT_FLAG_NONE  },
    { "domain",        "domain(,x)",         "domain(f,x) real domain",   CAT_CALC, 3,  42, CAT_FLAG_NONE  },
    { "arcLen",        "arcLen(,x,0,1)",     "arcLen(f,x,a,b) length",    CAT_CALC, 7,  58, CAT_FLAG_NONE  },
    { "grad",          "grad(,[x,y])",       "grad(f,[x,y,...])",         CAT_CALC, 7,  27, CAT_FLAG_NONE  },
    { "curl",          "curl(,[x,y,z])",     "curl(F,[x,y,z])",           CAT_CALC, 9,  64, CAT_FLAG_NONE  },
    { "divergence",    "divergence(,[x,y,z])","divergence(F,[x,y,z])",    CAT_CALC, 9,  65, CAT_FLAG_NONE  },
    { "hessian",       "hessian(,[x,y])",    "hessian(f,[x,y,...])",      CAT_CALC, 7,  66, CAT_FLAG_NONE  },
    { "laplacian",     "laplacian(,[x,y])",  "laplacian(f,[x,y,...])",    CAT_CALC, 7,  67, CAT_FLAG_NONE  },
    { "potential",     "potential(,[x,y])",  "potential(F,vars)",         CAT_CALC, 7,  88, CAT_FLAG_NONE  },
    { "fourier_an",    "fourier_an(,x,T,n)", "Fourier cos coeff",         CAT_CALC, 7,  74, CAT_FLAG_NONE  },
    { "fourier_bn",    "fourier_bn(,x,T,n)", "Fourier sin coeff",         CAT_CALC, 7,  75, CAT_FLAG_NONE  },
    { "fourier_cn",    "fourier_cn(,x,T,n)", "Fourier complex coeff",     CAT_CALC, 7,  76, CAT_FLAG_NONE  },
    { "ibpdv",         "ibpdv(,)",           "ibpdv(u*v',v') by parts",   CAT_CALC, 2,  90, CAT_FLAG_NONE  },
    { "tabvar",        "tabvar(,x)",         "tabvar(f,x) variation",     CAT_CALC, 3,  89, CAT_FLAG_NONE  },
    { "pade",          "pade(,x,4,2)",       "pade(f,x,N,p) Pade",        CAT_CALC, 7,  96, CAT_FLAG_NONE  },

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
    { "divpc",         "divpc(,,5)",         "divpc(p,q,n) power ser",    CAT_ALG,  4,  97, CAT_FLAG_NONE  },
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
    { "poly2symb", "poly2symb([],x)", "coeff list to polynomial", CAT_ALG, 4, 177, CAT_FLAG_NONE },
    { "symb2poly", "symb2poly(,x)", "polynomial to coeff vector", CAT_ALG, 3, 178, CAT_FLAG_NONE },

    /* ==================== Equations & Solvers (CAT_SOLVE) ==================== */
    { "solve",         "solve(,x)",          "expr=0 or equation",     CAT_SOLVE, 3,  3, CAT_FLAG_QUICK },
    { "linsolve",      "linsolve([],[x,y])", "linsolve(eqs,vars)",        CAT_SOLVE, 8, 13, CAT_HOME_2  },
    { "fsolve",        "fsolve(,x,0)",       "fsolve(expr/eq,x,guess)",   CAT_SOLVE, 5, 14, CAT_HOME_1  },
    { "csolve",        "csolve(,x)",         "csolve(expr/eq,x) complex", CAT_SOLVE, 3, 15, CAT_FLAG_NONE  },
    { "zeros",         "zeros(,x)",          "zeros(expr,x)",             CAT_SOLVE, 3, 40, CAT_FLAG_NONE  },
    { "czeros",        "czeros(,x)",         "czeros(expr,x) in C",       CAT_SOLVE, 3, 52, CAT_FLAG_NONE  },
    { "proot",         "proot([])",          "proot(coeffs) roots",       CAT_SOLVE, 2, 43, CAT_FLAG_NONE  },
    { "roots",         "roots(,x)",          "roots(poly,x) w/ mult",     CAT_SOLVE, 3, 53, CAT_FLAG_NONE  },
    { "rsolve",        "rsolve(,u(n))",      "recurrence solver",         CAT_SOLVE, 6, 45, CAT_FLAG_NONE  },
    { "newton",        "newton(,x,0)",       "newton(f,x,x0)",            CAT_SOLVE, 5, 60, CAT_FLAG_NONE  },
    { "eliminate", "eliminate([],[])", "eliminate list of vars", CAT_SOLVE, 5, 131, CAT_FLAG_NONE },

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
    { "list2mat", "list2mat([],2)", "reshape list, n columns", CAT_MAT, 4, 110, CAT_FLAG_NONE },
    { "mat2list", "mat2list()", "matrix to flat list", CAT_MAT, 1, 111, CAT_FLAG_NONE },

    { "rowdim", "rowdim()", "number of matrix rows", CAT_MAT, 1, 112, CAT_FLAG_NONE },
    { "coldim", "coldim()", "number of matrix columns", CAT_MAT, 1, 113, CAT_FLAG_NONE },
    { "dim", "dim()", "matrix dimensions", CAT_MAT, 1, 114, CAT_FLAG_NONE },
    { "l1norm", "l1norm([])", "sum of absolute values", CAT_MAT, 2, 115, CAT_FLAG_NONE },
    { "linfnorm", "linfnorm([])", "max absolute component", CAT_MAT, 2, 116, CAT_FLAG_NONE },

    { "distance", "distance([],[])", "distance between points", CAT_MAT, 5, 126, CAT_FLAG_NONE },
    { "matrix", "matrix(,,)", "fill matrix(rows,cols,x)", CAT_MAT, 3, 132, CAT_FLAG_NONE },
    { "augment", "augment(,)", "join matrices by columns", CAT_MAT, 2, 133, CAT_FLAG_NONE },
    { "col", "col(,0)", "column of matrix (0-based)", CAT_MAT, 3, 134, CAT_FLAG_NONE },
    { "row", "row(,0)", "row of matrix (0-based)", CAT_MAT, 3, 135, CAT_FLAG_NONE },
    { "colnorm", "colnorm()", "max absolute column sum", CAT_MAT, 1, 136, CAT_FLAG_NONE },
    { "rownorm", "rownorm()", "max absolute row sum", CAT_MAT, 1, 137, CAT_FLAG_NONE },
    { "rowSwap", "rowSwap(,0,1)", "swap rows (0-based)", CAT_MAT, 5, 138, CAT_FLAG_NONE },
    { "colSwap", "colSwap(,0,1)", "swap columns (0-based)", CAT_MAT, 5, 139, CAT_FLAG_NONE },
    { "distance2", "distance2([],[])", "squared distance", CAT_MAT, 5, 140, CAT_FLAG_NONE },
    { "submatrix", "submatrix(,0,0,1,1)", "M,r0,c0,r1,c1 (0-based)", CAT_MAT, 9, 179, CAT_FLAG_NONE },
    { "blockmatrix", "blockmatrix(,,[])", "tile rows,cols,blocks", CAT_MAT, 5, 180, CAT_FLAG_NONE },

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
    { "surd",          "surd(,3)",           "n-th real root",            CAT_NUM,  3,  52, CAT_FLAG_NONE  },
    { "abs",           "abs()",              "absolute value",            CAT_NUM,  1,  20, CAT_FLAG_QUICK },
    { "sign",          "sign()",             "sign(x) -1/0/1",            CAT_NUM,  1,  69, CAT_FLAG_NONE  },
    { "floor",         "floor()",            "floor(x)",                  CAT_NUM,  1,  51, CAT_FLAG_QUICK },
    { "ceil",          "ceil()",             "ceil(x)",                   CAT_NUM,  1,  52, CAT_FLAG_QUICK },
    { "round",         "round(,2)",          "round(x,digits)",           CAT_NUM,  3,  53, CAT_FLAG_QUICK },
    { "frac",          "frac()",             "fractional part",           CAT_NUM,  1,  75, CAT_FLAG_NONE  },
    { "re",            "re()",               "real part",                 CAT_NUM,  1,  46, CAT_FLAG_NONE  },
    { "im",            "im()",               "imaginary part",            CAT_NUM,  1,  47, CAT_FLAG_NONE  },
    { "conj",          "conj()",             "complex conjugate",         CAT_NUM,  1,  48, CAT_FLAG_NONE  },
    { "arg",           "arg()",              "complex argument",          CAT_NUM,  1,  49, CAT_FLAG_NONE  },
    { "polar_coordinates","polar_coordinates()","[r,theta] polar form",   CAT_NUM,  1,  76, CAT_FLAG_NONE  },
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
    { "legendre_symbol", "legendre_symbol(,)", "Legendre symbol (a,p)", CAT_NUM, 2, 152, CAT_FLAG_NONE },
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
    { "seq",           "seq(,x,1,10)",       "seq(expr,x,a,b)",           CAT_STAT, 8,  42, CAT_FLAG_NONE  },
    { "size",          "size()",             "length of list/str",        CAT_STAT, 1,  59, CAT_FLAG_NONE  },
    { "min",           "min([])",            "minimum of list",           CAT_STAT, 2,  55, CAT_FLAG_NONE  },
    { "max",           "max([])",            "maximum of list",           CAT_STAT, 2,  56, CAT_FLAG_NONE  },
    { "covariance",    "covariance([],[])",  "covariance(X,Y)",           CAT_STAT, 5,  70, CAT_FLAG_NONE  },
    { "correlation",   "correlation([],[])", "Pearson r(X,Y)",            CAT_STAT, 5,  64, CAT_FLAG_NONE  },
    { "linear_regression","linear_regression([],[])","slope,intercept",   CAT_STAT, 5,  65, CAT_FLAG_NONE  },
    { "polynomial_regression","polynomial_regression([],[],2)","poly fit",CAT_STAT, 7,  85, CAT_FLAG_NONE  },
    { "normald",       "normald(0,1,)",      "normal PDF(m,s,x)",         CAT_STAT, 1,  43, CAT_FLAG_NONE  },
    { "normal_cdf",    "normal_cdf(0,1,)",   "normal CDF(m,s,x)",         CAT_STAT, 1,  40, CAT_FLAG_NONE  },
    { "normal_icdf",   "normal_icdf(0,1,)",  "normal inv CDF(m,s,p)",     CAT_STAT, 1,  44, CAT_FLAG_NONE  },
    { "binomial",      "binomial(,,)",       "binomial PMF(n,p,k)",       CAT_STAT, 3,  48, CAT_FLAG_NONE  },
    { "binomial_cdf",  "binomial_cdf(,,)",   "binomial CDF(n,p,k)",       CAT_STAT, 3,  53, CAT_FLAG_NONE  },
    { "binomial_icdf", "binomial_icdf(,,)",  "binomial inv CDF(n,p,q)",   CAT_STAT, 3,  71, CAT_FLAG_NONE  },
    { "student",       "student(,)",         "Student-t PDF(df,x)",       CAT_STAT, 2,  67, CAT_FLAG_NONE  },
    { "student_cdf",   "student_cdf(,)",     "Student-t CDF(df,x)",       CAT_STAT, 2,  50, CAT_FLAG_NONE  },
    { "student_icdf",  "student_icdf(,)",    "Student-t inv CDF(df,p)",   CAT_STAT, 2,  54, CAT_FLAG_NONE  },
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
    { "randint",       "randint(1,100)",     "random integer",            CAT_STAT, 0,  68, CAT_FLAG_NONE  },
    { "stddevp", "stddevp([])", "sample std dev (n-1)", CAT_STAT, 2, 110, CAT_FLAG_NONE },
    { "reverse", "reverse([])", "reverse list", CAT_STAT, 2, 111, CAT_FLAG_NONE },
    { "cumSum", "cumSum([])", "cumulative sum of list", CAT_STAT, 2, 112, CAT_FLAG_NONE },
    { "append", "append([],)", "append item to list", CAT_STAT, 3, 113, CAT_FLAG_NONE },
    { "concat", "concat([],[])", "concatenate two lists", CAT_STAT, 5, 114, CAT_FLAG_NONE },
    { "mid", "mid([],0,1)", "list/str slice (0-based)", CAT_STAT, 6, 115, CAT_FLAG_NONE },
    { "remove", "remove(,[])", "remove matching items", CAT_STAT, 4, 116, CAT_FLAG_NONE },
    { "flatten", "flatten([])", "flatten nested list", CAT_STAT, 2, 117, CAT_FLAG_NONE },
    { "poisson_icdf", "poisson_icdf(,)", "Poisson inv CDF(lam,p)", CAT_STAT, 2, 118, CAT_FLAG_NONE },
    { "snedecor", "snedecor(,,)", "F-dist PDF(d1,d2,x)", CAT_STAT, 3, 119, CAT_FLAG_NONE },
    { "uniform_cdf", "uniform_cdf(,,)", "uniform CDF(a,b,x)", CAT_STAT, 3, 120, CAT_FLAG_NONE },
    { "uniform", "uniform(,,)", "uniform PDF(a,b,x)", CAT_STAT, 3, 121, CAT_FLAG_NONE },
    { "uniform_icdf", "uniform_icdf(,,)", "uniform inv CDF(a,b,p)", CAT_STAT, 3, 122, CAT_FLAG_NONE },
    { "geometric_icdf", "geometric_icdf(,)", "geom inv CDF(p,q)", CAT_STAT, 2, 123, CAT_FLAG_NONE },
    { "exponential_icdf", "exponential_icdf(,)", "exp inv CDF(lam,p)", CAT_STAT, 2, 124, CAT_FLAG_NONE },
    { "count_eq", "count_eq(,[])", "count equal to value", CAT_STAT, 4, 155, CAT_FLAG_NONE },
    { "count_inf", "count_inf(,[])", "count below value", CAT_STAT, 4, 156, CAT_FLAG_NONE },
    { "count_sup", "count_sup(,[])", "count above value", CAT_STAT, 4, 157, CAT_FLAG_NONE },
    { "deltalist", "deltalist([])", "successive differences", CAT_STAT, 2, 158, CAT_FLAG_NONE },
    { "head", "head([])", "first item", CAT_STAT, 2, 159, CAT_FLAG_NONE },
    { "tail", "tail([])", "all but first item", CAT_STAT, 2, 160, CAT_FLAG_NONE },
    { "frequencies", "frequencies([])", "relative frequencies", CAT_STAT, 2, 161, CAT_FLAG_NONE },
    { "quantile", "quantile([],0.5)", "quantile(list,p)", CAT_STAT, 6, 162, CAT_FLAG_NONE },
    { "power_regression", "power_regression([],[])", "fit y=a*x^b, returns b,a", CAT_STAT, 5, 163, CAT_FLAG_NONE },
    { "betad", "betad(,,)", "beta PDF(a,b,x)", CAT_STAT, 3, 164, CAT_FLAG_NONE },
    { "betad_cdf", "betad_cdf(,,)", "beta CDF(a,b,x)", CAT_STAT, 3, 165, CAT_FLAG_NONE },
    { "betad_icdf", "betad_icdf(,,)", "beta inv CDF(a,b,p)", CAT_STAT, 3, 166, CAT_FLAG_NONE },
    { "gammad", "gammad(,,)", "gamma PDF(k,rate,x)", CAT_STAT, 3, 167, CAT_FLAG_NONE },
    { "gammad_cdf", "gammad_cdf(,,)", "gamma CDF(k,rate,x)", CAT_STAT, 3, 168, CAT_FLAG_NONE },
    { "gammad_icdf", "gammad_icdf(,,)", "gamma inv CDF(k,rate,p)", CAT_STAT, 3, 169, CAT_FLAG_NONE },
    { "cauchy", "cauchy(,,)", "Cauchy PDF(m,s,x)", CAT_STAT, 3, 170, CAT_FLAG_NONE },
    { "cauchy_cdf", "cauchy_cdf(,,)", "Cauchy CDF(m,s,x)", CAT_STAT, 3, 171, CAT_FLAG_NONE },
    { "cauchy_icdf", "cauchy_icdf(,,)", "Cauchy inv CDF(m,s,p)", CAT_STAT, 3, 172, CAT_FLAG_NONE },
    { "weibull", "weibull(,,)", "Weibull PDF(k,s,x)", CAT_STAT, 3, 173, CAT_FLAG_NONE },
    { "weibull_cdf", "weibull_cdf(,,)", "Weibull CDF(k,s,x)", CAT_STAT, 3, 174, CAT_FLAG_NONE },
    { "weibull_icdf", "weibull_icdf(,,)", "Weibull inv CDF(k,s,p)", CAT_STAT, 3, 175, CAT_FLAG_NONE },
    { "map", "map([],x->)", "map(list,x->expression)", CAT_STAT, 6, 183, CAT_FLAG_NONE },
    { "negbinomial", "negbinomial(,,)", "neg binom PMF(r,p,k)", CAT_STAT, 3, 184, CAT_FLAG_NONE },
    { "negbinomial_cdf", "negbinomial_cdf(,,)", "neg binom CDF(r,p,k)", CAT_STAT, 3, 185, CAT_FLAG_NONE },
    { "negbinomial_icdf", "negbinomial_icdf(,,)", "neg binom inv(r,p,q)", CAT_STAT, 3, 186, CAT_FLAG_NONE },
    { "exponential_regression", "exponential_regression([],[])", "fit y=a*b^x, returns b,a", CAT_STAT, 5, 187, CAT_FLAG_NONE },
    { "logarithmic_regression", "logarithmic_regression([],[])", "fit y=a*ln(x)+b, gives a,b", CAT_STAT, 5, 188, CAT_FLAG_NONE },

};

static constexpr int kCatalogCount = (int)(sizeof(kCatalog) / sizeof(kCatalog[0]));
static_assert(sizeof(kCatalog) / sizeof(kCatalog[0]) <= CALC_CATALOG_MAX,
              "kCatalog exceeds CALC_CATALOG_MAX");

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

static constexpr char lowerAscii(char c) {
    return c >= 'A' && c <= 'Z' ? (char)(c + ('a' - 'A')) : c;
}

/* Materialize stable indices in flash at compile time. The menu no longer
 * sorts hundreds of entries on-device every time it opens or search changes. */
struct CatalogOrder {
    uint16_t idx[kCatalogCount]{};
    constexpr explicit CatalogOrder(bool demoteQuick) {
        for (int i = 0; i < kCatalogCount; ++i) {
            int j = i;
            while (j > 0 && rank(idx[j - 1], demoteQuick) > rank(i, demoteQuick)) {
                idx[j] = idx[j - 1];
                --j;
            }
            idx[j] = (uint16_t)i;
        }
    }
private:
    static constexpr int rank(int index, bool demoteQuick) {
        const CalcCatalogEntry &e = kCatalog[index];
        if (!demoteQuick) return e.freq;
        if (e.flags & CAT_FLAG_QUICK) return 256 + e.freq;
        // Numeric roots, systems, inverses, divisibility and averages.
        // This is a stable estimate of everyday use, not usage logging.
        const int home = e.flags >> 1;
        return home ? home - 6 : e.freq;
    }
};

static constexpr CatalogOrder kBrowseOrder(true);
static constexpr CatalogOrder kSearchOrder(false);

// Each ordinal refers to a set bit in the prefix or substring pass.
// Iterate only the bytes occupied by this build, not all reserved slots.
int CalcCatalogMatches::operator[](int index) const {
    if (index < 0 || index >= kCatalogCount) return -1;
    if (browse) return kBrowseOrder.idx[index];
    const int group = index >= prefixes;
    if (group) index -= prefixes;
    for (int i = 0; i < (kCatalogCount + 7) / 8; ++i) {
        unsigned byte = bits[group][i];
        if (!byte) continue;
        for (int bit = 0; byte; ++bit, byte >>= 1) {
            if (!(byte & 1)) continue;
            if (!index--) {
                const int pos = i * 8 + bit;
                return ranked ? kSearchOrder.idx[pos] : pos;
            }
        }
    }
    return -1;
}

// The physical key legends type A-Z only. A prefix with at least three
// letters may bridge a digit or '_' (e.g. listmat, normalcdf). Do not
// change the short searches "ln"/"lo" or accept an arbitrary subsequence.
// Test literal substrings independently, including punctuation and digits.
static int matchName(const char *s, const char *q) {
    const char first = lowerAscii(q[0]);
    for (const char *p = s; *p; ++p) {
        if (lowerAscii(*p) != first) continue;
        int i = 1;
        while (q[i] && lowerAscii(p[i]) == lowerAscii(q[i])) ++i;
        if (!q[i]) return p == s ? 0 : 1;
    }
    if (lowerAscii(*s) != first || !q[1] || !q[2]) return -1;
    while (*q) {
        while (*s == '_' || (*s >= '0' && *s <= '9')) ++s;
        const char ch = lowerAscii(*q++);
        if (ch < 'a' || ch > 'z' || lowerAscii(*s++) != ch) return -1;
    }
    return 0;
}

static constexpr int kUsed = (kCatalogCount + 7) / 8;
// Inverted index in flash, already in search rank order. Intersections
// are just a necessary condition: verify adjacency on every surviving name.
struct CatalogLetters {
    uint8_t contains[26][kUsed]{};
    constexpr CatalogLetters() {
        for (int pos = 0; pos < kCatalogCount; ++pos) {
            for (const char *p = kCatalog[kSearchOrder.idx[pos]].name; *p; ++p) {
                const unsigned c = lowerAscii(*p) - 'a';
                if (c < 26) contains[c][pos / 8] |= uint8_t(1u << (pos % 8));
            }
        }
    }
};
static constexpr CatalogLetters kLetters;

int calcCatalogFilter(uint8_t cat, const char *query, CalcCatalogMatches *out, int max_out) {
    if (!out || max_out <= 0) return 0;
    out->ranked = query && *query;
    out->browse = !out->ranked && cat == CAT_ALL;
    if (out->browse) return max_out < kCatalogCount ? max_out : kCatalogCount;
    out->prefixes = 0;
    const int first = out->ranked ? lowerAscii(*query) : 0;
    const bool single = first >= 'a' && first <= 'z' && !query[1];
    int count = 0;
    for (int byte = 0; byte < kUsed; ++byte) {
        unsigned hits = 255;
        if (out->ranked) {
            for (const char *p = query; hits && *p; ++p) {
                const unsigned c = lowerAscii(*p) - 'a';
                if (c < 26) hits &= kLetters.contains[c][byte];
            }
        }
        unsigned prefix = 0, other = 0;
        for (int bit = 0; hits; ++bit, hits >>= 1) {
            if (!(hits & 1)) continue;
            const int pos = byte * 8 + bit;
            if (pos >= kCatalogCount) break;
            const int i = out->ranked ? kSearchOrder.idx[pos] : pos;
            const CalcCatalogEntry &e = kCatalog[i];
            if (cat != CAT_ALL && e.cat != cat) continue;
            // On a single letter the index already proves membership.
            const int group = single ? int(lowerAscii(*e.name) != first) :
                              out->ranked ? matchName(e.name, query) : 0;
            if (group < 0) continue;
            if (group) other |= 1u << bit;
            else { prefix |= 1u << bit; ++out->prefixes; }
            ++count;
        }
        out->bits[0][byte] = uint8_t(prefix);
        out->bits[1][byte] = uint8_t(other);
    }
    return count < max_out ? count : max_out;
}
