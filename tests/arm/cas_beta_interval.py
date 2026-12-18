"""Beta interval tails: an exact finite binomial identity, no production beta oracle."""
import math
import sys
from fractions import Fraction

from numeric import Calc, answer


def survival(a, b, y):
    n = a + b - 1
    return sum(math.comb(n, j) * y**j * (1-y)**(n-j) for j in range(b, n+1))


def run(path):
    c = Calc(path)
    inputs = [
        (2, 3, 20, 0),
        (2, 3, 20, 21),
        (4, 5, 12, 0),
        (7, 2, 27, 28),
        (3, 7, 12, 13),
        (20, 31, 8, 9),
        (2, 3, 6, 0),
        (1, 8, 7, 9),       # elementary shapes exercise the same interval route
        (8, 1, 22, 24),
        (2, 3, 7, 7),       # empty
        (2, 3, 8, 7),       # existing signed reversed behavior
        (2, 3, 2, 3),       # moderate right tail
        (60, 2, 2, 3),      # right of 1/2, but well *below* the mean
    ]
    for a, b, k, j in inputs:
        low = Fraction(1, 2**k)
        high = Fraction(1, 2**j) if j else Fraction(0)
        want = float(survival(a,b,low) - survival(a,b,high))
        lo = f"1.-1./2^{k}"
        hi = f"1.-1./2^{j}" if j else "1."
        for dec in (False, True):
            actual = float(answer(c, f"betad_cdf({a}.,{b}.,{lo},{hi})", dec))
            assert math.isclose(actual,want,rel_tol=2e-9,abs_tol=0), (a,b,k,j,dec,actual,want)
    # Mixed inputs retain the exact rational complement, not subtraction
    # of a rounded near-one numerator from 1.
    lo = Fraction(123456788, 123456789)
    want = float(survival(2,3,1-lo))
    for dec in (False, True):
        got = float(answer(c, "betad_cdf(2.,3.,123456788/123456789,1)", dec))
        assert math.isclose(got,want,rel_tol=2e-9,abs_tol=0), (got,want)
    print("PASS 28 independently referenced Beta interval/control results")


if __name__ == "__main__":
    run(sys.argv[1])
