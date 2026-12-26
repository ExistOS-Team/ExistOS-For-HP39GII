/* Parameter help in catalog order; audit alongside CalcCatalogZhDetail.h. */
    "Function, variable(s), optional order", // diff
    "Expr, var; both limits or neither", // int
    "Expr, var, point; -1 left, 1 right", // limit
    "Function, variable, center, order", // series
    "List, or expr., index, lower, upper", // sum
    "ODE, unknown function", // desolve
    "Equation, input, output [, order]", // implicit_diff
    "Function, original var, transform var", // laplace
    "Transform, transform var, original var", // ilaplace
    "List, or expr., index, lower, upper", // product
    "Function, variable=center, order", // taylor
    "Expr, var; both limits or neither", // integrate
    "Sequence, index, transform variable", // ztrans
    "Transform, image var, sequence index", // invztrans
    "Function, variable, pole", // residue
    "Function, variable; minimum point", // fMin
    "Function, variable; maximum point", // fMax
    "Function, variable; real domain", // domain
    "Function, variable, lower, upper", // arcLen
    "Scalar function, list of variables", // grad
    "Vector field, three variables", // curl
    "Vector field, three variables", // divergence
    "Scalar function, list of variables", // hessian
    "Scalar function, list of variables", // laplacian
    "Vector field, list of variables", // potential
    "Function, var, period, cosine index", // fourier_an
    "Function, var, period, sine term index", // fourier_bn
    "Function, var, period, complex index", // fourier_cn
    "Integrand u'*v, antiderivative u", // ibpdv
    "Function, variable; variation table", // tabvar
    "Function, variable, truncation, order", // pade
    "Expression to simplify", // simplify
    "Polynomial to factor", // factor
    "Expression to expand", // expand
    "Expression, variable=value", // subst
    "Rational expression; partial fractions", // partfrac
    "Constraint, e.g. x>0", // assume
    "Rational expression; standard form", // normal
    "Polynomial; factor over complex C", // cfactor
    "Rational expression; fractions over C", // cpartfrac
    "Expression; combine like terms", // collect
    "Rational expression; normalize", // ratnormal
    "Fraction; numerator", // numer
    "Fraction; denominator", // denom
    "Polynomial, variable, degree", // coeff
    "Polynomial, variable; degree", // degree
    "Dividend, divisor, variable; quotient", // quo
    "Dividend, divisor, variable; remainder", // rem
    "Rational expr; split out polynomial", // propfrac
    "Expression; complete the square", // canonical_form
    "Fraction; [numerator, denominator]", // f2nd
    "Two polynomials; GCD and Bezout", // egcd
    "Polynomials a,b,c, variable; a*u+b*v=c", // abcuv
    "Two polynomials, elimination variable", // resultant
    "Polynomial, evaluation point", // horner
    "X list, Y list, variable", // lagrange
    "Dividend, divisor, truncation order", // divpc
    "Order; Legendre polynomial", // legendre
    "Order; Hermite polynomial", // hermite
    "Order; first-kind Chebyshev polynomial", // tchebyshev1
    "Expression; list variable names", // lname
    "Expression; list operands", // op
    "Expression, item; check containment", // has
    "Polynomial; factors and multiplicities", // factors
    "Order; cyclotomic coefficients", // cyclotomic
    "Complex expression; expand real/imag", // evalc
    "Decimal; try converting to a fraction", // float2rational
    "Coefficient list, evaluation point", // polyEval
    "Coefficient list, variable", // poly2symb
    "Polynomial, variable; coefficient list", // symb2poly
    "Equation or expr=0, variable", // solve
    "List of equations, list of unknowns", // linsolve
    "Equation or expr=0, var, start value", // fsolve
    "Equation or expr=0, variable; complex", // csolve
    "Expression, variable; real zeros", // zeros
    "Expression, variable; complex zeros", // czeros
    "Coefficient list; numerical roots", // proot
    "Polynomial, variable; roots and counts", // roots
    "Recurrence equation, term such as u(n)", // rsolve
    "Function, variable, starting value", // newton
    "Expression list, variables to remove", // eliminate
    "Square matrix; determinant", // det
    "Matrix; reduced row echelon form", // rref
    "Invertible square matrix; inverse", // inv
    "Square matrix; eigenvalues", // eigenvals
    "Matrix; exchange rows and columns", // tran
    "Square matrix; eigenvectors", // eigenvects
    "Matrix; rank", // rank
    "Two vectors of the same length", // dot
    "Two 3D vectors; cross product", // cross
    "Square matrix; sum of diagonal entries", // trace
    "Square matrix, polynomial variable", // charpoly
    "Size; identity matrix", // idn
    "Matrix; LU factorization", // lu
    "Matrix; QR factorization", // qr
    "Matrix; singular value decomposition", // svd
    "Square matrix; Jordan form", // jordan
    "Real symmetric positive-def. matrix", // cholesky
    "List of vectors; orthonormal basis", // gramschmidt
    "Matrix; nullspace basis", // ker
    "Matrix; column space basis", // image
    "Vector; Euclidean length", // l2norm
    "List; put its values on the diagonal", // diag
    "Square matrix, variable; minimal poly", // pmin
    "Matrix; condition number", // cond
    "Real matrix; sqrt of sum of squares", // frobenius_norm
    "Polynomial, variable; companion matrix", // companion
    "List of nodes; Vandermonde matrix", // vandermonde
    "Size; Hilbert matrix", // hilbert
    "Same-size matrices; entrywise product", // hadamard
    "List, number of columns", // list2mat
    "Matrix; flatten to list", // mat2list
    "Matrix; number of rows", // rowdim
    "Matrix; number of columns", // coldim
    "Matrix; dimensions", // dim
    "Vector; sum of absolute components", // l1norm
    "Vector; largest absolute component", // linfnorm
    "Two points; distance", // distance
    "Row count, column count, fill value", // matrix
    "Matrices with equal row count; join", // augment
    "Matrix, column index (starts at 0)", // col
    "Matrix, row index (starts at 0)", // row
    "Matrix; largest absolute column sum", // colnorm
    "Matrix; largest absolute row sum", // rownorm
    "Matrix, two row indices (start at 0)", // rowSwap
    "Matrix, two column indices (0-based)", // colSwap
    "Two points; squared distance", // distance2
    "Matrix, first/last row/col (0-based)", // submatrix
    "Block rows, columns, list of blocks", // blockmatrix
    "Expression; expand trig or exp", // texpand
    "Expression; simplify trig or exp", // tsimplify
    "Expression; collect trig terms", // tcollect
    "Expression; linearize trig or exp", // lin
    "Trig expression; use complex exp", // trig2exp
    "Complex exponential; use trig", // exp2trig
    "Trig expression; use tan(x/2)", // halftan
    "Expression; combine logarithms", // lncollect
    "Trig expression; rewrite with sine", // trigsin
    "Trig expression; rewrite with cosine", // trigcos
    "Trig expression; rewrite with tangent", // trigtan
    "Value, logarithm base", // logb
    "Y, X coordinates; quadrant angle", // atan2
    "Angle; 1/cos(angle)", // sec
    "Angle; 1/sin(angle)", // csc
    "Angle; 1/tan(angle)", // cot
    "Number or expression; hyperbolic sine", // sinh
    "Value; hyperbolic cosine", // cosh
    "Value; hyperbolic tangent", // tanh
    "Number or expression; inverse sinh", // asinh
    "Number or expression; inverse cosh", // acosh
    "Number or expression; inverse tanh", // atanh
    "Angle in current RAD or DEG mode", // sin
    "Angle in current RAD or DEG mode", // cos
    "Angle in current RAD or DEG mode", // tan
    "Number; inverse sine gives an angle", // asin
    "Number; inverse cosine gives an angle", // acos
    "Number; inverse tangent gives an angle", // atan
    "Exponent; raise e to that power", // exp
    "Value; natural log (base e)", // ln
    "Value; base-10 logarithm", // log10
    "Number; inverse cotangent", // acot
    "Number; inverse secant", // asec
    "Number; inverse cosecant", // acsc
    "Number or expression; 1/tanh", // coth
    "Number or expression; 1/cosh", // sech
    "Number or expression; 1/sinh", // csch
    "Number or expression; inverse coth", // acoth
    "Expression; rewrite acos with asin", // acos2asin
    "Expression; rewrite asin with acos", // asin2acos
    "Expression; rewrite atan with asin", // atan2asin
    "Expression; rewrite atan with acos", // atan2acos
    "Expression; expand exp of a sum", // expexpand
    "Expression; decimal approximation", // approx
    "Approximate value; try exact fraction", // exact
    "Integer; factor into primes", // ifactor
    "Two integers; greatest common divisor", // gcd
    "Two integers; least common multiple", // lcm
    "Total count, chosen count; unordered", // comb
    "Total count, chosen count; ordered", // perm
    "Integer; test whether prime", // isprime
    "Integer; first prime strictly above it", // nextprime
    "Integer; last prime strictly below it", // prevprime
    "Dividend, divisor; integer quotient", // iquo
    "Dividend, divisor; integer remainder", // irem
    "Base, integer exponent, modulus", // powmod
    "Positive integer; count coprime", // euler
    "Positive integer; list divisors", // idivis
    "Two integers; GCD and Bezout coeffs", // iegcd
    "Integers a,b,c; solve a*u+b*v=c", // iabcuv
    "Congruence pairs [remainder, modulus]", // ichinrem
    "Nonnegative integer; factorial", // factorial
    "Value or expression; square root", // sqrt
    "Radicand, root degree; real root", // surd
    "Number; absolute value", // abs
    "Real number; sign gives -1, 0 or 1", // sign
    "Real number; round down to integer", // floor
    "Real number; round up to integer", // ceil
    "Value [, number of decimal places]", // round
    "Real number; fractional part", // frac
    "Complex number; real component", // re
    "Complex number; imaginary component", // im
    "Complex number; reverse imaginary sign", // conj
    "Complex number; argument (angle)", // arg
    "Object; give [radius, angle]", // polar_coordinates
    "Value; gamma function", // Gamma
    "Two shape parameters; beta function", // Beta
    "Value; error function", // erf
    "Value; complementary error function", // erfc
    "Value; Riemann zeta function", // Zeta
    "Value; digamma function", // Psi
    "Integer index; Bernoulli number", // bernoulli
    "Quantity with units; simplify units", // usimplify
    "Quantity with units; convert to SI", // mksa
    "Value, unit; list to set drops repeats", // convert
    "Quantity, unit to factor out", // ufactor
    "Variable name; clear assigned value", // purge
    "Term count, or exponent and term count", // harmonic
    "Two integers; bitwise AND", // bitand
    "Two integers; bitwise OR", // bitor
    "Two integers; bitwise XOR", // bitxor
    "Two integers; count differing bits", // hamdist
    "Integer, modulus; symmetric remainder", // smod
    "Dividend, divisor; quotient, remainder", // iquorem
    "Real number; truncate toward zero", // trunc
    "Integer; test for even", // even
    "Integer; test for odd", // odd
    "Positive integer; list divisors", // divisors
    "Integer; list prime factors and counts", // ifactors
    "Integer a, positive odd denominator", // jacobi_symbol
    "Integer a, odd prime denominator", // legendre_symbol
    "Text; get character codes", // asc
    "List of character codes; make text", // char
    "Dividend, divisor; a-floor(a/b)*b", // fmod
    "Derivative order, argument", // polygamma
    "Data list; arithmetic mean", // mean
    "Data list; population std. dev. (n)", // stddev
    "Data list; variance", // variance
    "Data list; median", // median
    "Data list; five-number summary", // quartiles
    "List; sort in ascending order", // sort
    "Expression, index, start, end", // seq
    "List or text; length", // size
    "Data list; smallest value", // min
    "Data list; largest value", // max
    "Paired X and Y data lists; covariance", // covariance
    "Paired X and Y lists; Pearson r", // correlation
    "Paired X and Y lists; slope, intercept", // linear_regression
    "X list, Y list, polynomial degree", // polynomial_regression
    "Mean, std. dev., evaluation point", // normald
    "Mean, std. dev., upper cutoff", // normal_cdf
    "Mean, std. dev., cumulative prob.", // normal_icdf
    "Trials, success chance, successes", // binomial
    "Trials, success chance, max successes", // binomial_cdf
    "Trials, success prob., cumulative p", // binomial_icdf
    "Degrees of freedom, evaluation point", // student
    "Degrees of freedom, upper cutoff", // student_cdf
    "Degrees of freedom, cumulative prob.", // student_icdf
    "Degrees of freedom, evaluation point", // chisquare
    "Degrees of freedom, upper cutoff", // chisquare_cdf
    "Degrees of freedom, cumulative prob.", // chisquare_icdf
    "Mean event count, observed event count", // poisson
    "Mean event count, upper count", // poisson_cdf
    "Numerator df, denominator df, cutoff", // snedecor_cdf
    "Numerator df, denominator df, cum. p", // snedecor_icdf
    "Rate, evaluation point", // exponential
    "Rate, upper cutoff", // exponential_cdf
    "Success prob., first success trial", // geometric
    "Success prob., upper trial number", // geometric_cdf
    "No arguments; random value in [0,1)", // rand
    "Lower and upper integers (inclusive)", // randint
    "Data list; sample std. dev. (n-1)", // stddevp
    "List; reverse order", // reverse
    "List; running sums", // cumSum
    "List, item to append", // append
    "Two lists; join end to end", // concat
    "List/text, start (0-based), length", // mid
    "Value or predicate, list", // remove
    "Nested list; flatten to one level", // flatten
    "Mean event count, cumulative prob.", // poisson_icdf
    "Numerator df, denominator df, point", // snedecor
    "Uniform lower, upper, cutoff", // uniform_cdf
    "Uniform lower, upper, point", // uniform
    "Uniform lower, upper, cumulative prob.", // uniform_icdf
    "Success probability, cumulative prob.", // geometric_icdf
    "Rate, cumulative probability", // exponential_icdf
    "Value, data list; count equal entries", // count_eq
    "Value, data list; count lesser entries", // count_inf
    "Value, list; count greater entries", // count_sup
    "Data list; neighbor differences", // deltalist
    "List; first item", // head
    "List; all but the first item", // tail
    "Data list; relative frequencies", // frequencies
    "Data list, probability; quantile", // quantile
    "Paired X,Y lists; y=a*x^b, gives b,a", // power_regression
    "Two shape parameters, evaluation point", // betad
    "Two shape parameters, upper cutoff", // betad_cdf
    "Two shape parameters, cumulative prob.", // betad_icdf
    "Shape, rate, evaluation point", // gammad
    "Shape, rate, upper cutoff", // gammad_cdf
    "Shape, rate, cumulative probability", // gammad_icdf
    "Location, scale, evaluation point", // cauchy
    "Location, scale, upper cutoff", // cauchy_cdf
    "Location, scale, cumulative prob.", // cauchy_icdf
    "Shape, scale, evaluation point", // weibull
    "Shape, scale, upper cutoff", // weibull_cdf
    "Shape, scale, cumulative probability", // weibull_icdf
    "List, rule such as x->expression", // map
    "Target successes, success p, failures", // negbinomial
    "Target successes, success p, max fails", // negbinomial_cdf
    "Target successes, success p, cum. p", // negbinomial_icdf
    "Paired X,Y lists; y=a*b^x, gives b,a", // exponential_regression
    "Paired X,Y; y=a*ln(x)+b, gives a,b", // logarithmic_regression
    "Integrand, variable, lower, upper", // nInt
    "Condition, value if true, else value", // piecewise
    "Real part, imaginary part", // complex
    "List; sort from largest to smallest", // sortd
    "Nonempty list; pick one item", // choice
    "Nonempty list; randomly reorder", // shuffle
    "List or text, number from the start", // left
    "List or text, number from the end", // right
    "List, value; indices starting at 0", // find
    "Predicate, list; keep matching items", // select
    "Equal-length lists; pair by index", // zip
    "Factor, matrix, src, dest. (0-based)", // mRowAdd
    "Polar [r,angle] or complex value", // rectangular_coordinates
    "Poly; root or bracket, multiplicity", // realroot
    "Start, stop, count; both ends", // linspace
    "Start, stop (excl.), optional step", // range
    "List, items to prepend", // prepend
    "List, shift count; positive goes left", // rotate
    "List, count; positive left, fill zero", // shift
    "Factor, matrix, row (0-based)", // mRow
    "Matrix; basis for the row space", // rowspace
    "Matrix, pivot row and col (0-based)", // pivot
    "Data list, first edge, bin width", // classes
    "Mean, std. dev.; empty gives N(0,1)", // randNorm
    "Trial count, success probability", // randbinomial
    "Condition or equation; true/false", // evalb
    "Integrand, variable, lower, upper", // romberg
    "Nonnegative degree; polynomial in x", // tchebyshev2
    "Degree, variable, parameter; 0 standard", // laguerre
    "Data list; lower quartile Q1", // quartile1
    "Data list; upper quartile Q3", // quartile3
    "Numeric list; discrete Fourier transform", // fft
    "Coefficient list; inverse DFT", // ifft
    "Nonzero vector; unit vector", // normalize
    "X list, Y list, variable, degree", // spline
    "List; pairs of value and count", // count
    "Two data lists; covariance, correlation", // covariance_correlation
    "Value; true if finite", // isfinite
    "Matrix, source row, target row (0-based)", // rowAdd
    "Expression, variable; polynomial test", // is_polynomial
    "Expr; acos using atan", // acos2atan
    "Expr; asin using atan", // asin2atan
    "Expr; cos as sin/tan", // cos2sintan
    "Expr; sin as cos*tan", // sin2costan
    "Expr; tan as sin/cos", // tan2sincos
    "Expr; (1-cos(2x))/sin(2x)", // tan2cossin2
    "Expr; sin(2x)/(1+cos(2x))", // tan2sincos2
    "Expression; expand trig terms", // trigexpand
    "Expression; exp and log to powers", // exp2pow
    "Expression; expand logarithms", // lnexpand
    "Square matrix, exponent", // matpow
    "Positive definite matrix, RHS list", // conjugate_gradient
    "Matrix, RHS; Jacobi iteration", // jacobi_linsolve
    "Rows, columns, min, max", // randmatrix
    "Size, min, max", // randvector
    "Success probability; failures count", // randgeometric
    "Start, stop (exclusive)", // randrange
    "List of polygon vertex coordinates", // area
    "Polynomial coeffs, highest first", // realproot
    "Expression, variable; singularities", // singular
    "Integrand, variable, lower, upper", // gaussquad
    "Two-row data, min, max, step > 0", // linear_interpolate
    "Trial count, count list, probabilities", // multinomial
    "Expression; powers to exp and log", // pow2exp
    "Expression, function (e.g. exp)", // combine
    "Legs a,b; same length unit", // pythagorean
    "Radius r; area in square units", // circle_area
    "Radius r; volume in cubic units", // sphere_volume
    "Radius r, height h; same length unit", // cylinder_volume
    "Base b, perpendicular height h", // triangle_area
    "Positive integer n, first a, difference d", // arithmetic_sum
    "First a, ratio q, positive integer n", // geometric_sum
    "a != 0, b, c; roots of ax^2+bx+c=0", // quadratic_roots
    "Initial a, decimal rate r, periods n", // compound_growth
    "Expr, variable, positive step (0.001)", // nDeriv
    "Expr, variable, nonzero step (0.001)", // avgRC
    "RHS f(t,y), interval, y, initial y0", // odesolve
    "Coordinate list or complex; x value", // abscissa
    "A,B,C points; angle BAC in RAD/DEG", // angle
    "Matrix; basis vectors as columns", // colspace
    "Four point coordinates; cross-ratio", // cross_ratio
    "Observed counts, class probabilities", // chisquaret
    "Period increments, start time, initial total", // logistic_regression
    "[mean,n], null mean, sigma, 0 two-sided", // normalt
    "Positive degrees of freedom", // randchisquare
    "Positive rate", // randexp
    "Two positive degrees of freedom", // randfisher
    "Recurrent class sizes, transient count", // randmarkov
    "Probabilities, values; draw one value", // randmultinomial
    "Count; random order of 0..n-1", // randperm
    "Positive mean", // randpoisson
    "Positive degrees of freedom", // randstudent
    "List, head count, tail count", // accumulate_head_tail
    "Expression; complex logs, RAD mode", // atrig2ln
    "OR of equations; extract RHS values", // exp2list
    "Value list, variable", // list2exp
    "Expression; exp/log to trig", // expln2trig
    "Quoted ordinary mathematical string", // expr
    "Interval a..b; center value", // interval2center
    "Expression; expand sum in exponent", // powexpand
    "Polynomial; rational roots", // rationalroot
    "Term, [n,k]; k=1..n, n to infinity", // sum_riemann
    "Polynomial, variable, maximum degree", // truncate
    "Data list, threshold; empirical CDF", // cdf
    "Data list, probability; inverse CDF", // icdf
    "[mean,n],mu0,SD,0;1 not reject", // studentt
    "Matrix A, vector b; Gauss-Seidel solve", // gauss_seidel_linsolve
    "Matrix, row index or range; zero-based", // delrows
    "Matrix,col or range; zero-based", // delcols
    "Square M; charpoly & adjoint coeffs", // adjoint_matrix
    "[x,y,z]; radius, elevation, azimuth", // rectangular2spherical
    "[radius,elevation,azimuth]; XYZ", // spherical2rectangular
    "Point coordinates; y component", // ordinate
    "Three points; 1 if collinear, else 0", // is_collinear
    "Real x; 0 if negative, 1 otherwise", // Heaviside
    "Delta; 0 off zero, infinite at zero", // Dirac
    "Exponential integral; numeric x", // Ei
    "Sine integral; numeric input for value", // Si
    "Cosine integral; positive numeric x", // Ci
    "Equation; left side minus right side", // equal2diff
    "Equation; returns its two sides", // equal2list
    "Expression,var; callable function", // unapply
    "Function -> its derivative function", // function_diff
    "Expression; true if infinite", // isinf
    "Expression; true if undefined/NaN", // isnan
    "Class center list, first left endpoint", // center2interval
    "Rewrite trig & hyperbolic expression", // halftan_hyp2exp
    "Iteration,[var,index],initial value", // seqsolve
    "Two rows X,Y; start, stop, step", // parabolic_interpolate
    "Expression,var; derivative zeros", // critical
    "F, lower, upper, var; F(b)-F(a)", // preval
    "Matrix; zero entries above diagonal", // lower
    "Matrix; zero entries below diagonal", // upper
    "Two lists; 1 if first subset of second", // is_included
    "Two lines; 1 if parallel, else 0", // is_parallel
    "Two lines; 1 if perpendicular", // is_perpendicular
    "Four points; 1 if on same circle", // is_concyclic
    "Four 3D points; 1 if coplanar, else 0", // is_coplanar
