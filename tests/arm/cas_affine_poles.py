"""Ordinary integrals of rational functions with affine poles (ARM, no timings)."""
import math
import sys

from numeric import Calc, begin, take


def run(path):
    c = Calc(path)
    divergent = [
        "int(1/(2*x-1)^2,x,0,1)",          # squared interior pole
        "int(1/(2*x-1)^3,x,0,1)",          # odd pole: PV is not the integral
        "int(1/(2*x-1)^2,x,1,0)",          # reversed orientation
        "int(1/(2*x-1)^2,x,1/2,1)",        # lower endpoint
        "int(1/(2*x-1)^2,x,0,1/2)",        # upper endpoint
        "int(1/(2*x-1)^2,x=0..1)",         # range syntax
        "integrate((2*x-1)^(-2),x,0,1)",   # inverse spelling / alias
        "int((-2+4*x)/(2*x-1)^2,x,0,1)",   # simple pole survives cancellation
        "int((2*x-1)^2/(2*x-1)^3,x,0,1)",  # two root cancellations
        "int(1/(-3*x+1)^2,x,0,1)",         # opposite slope, non-dyadic root
        "int(1/(2*x-1)^2,x,0.5,1)",        # exact dyadic DEC endpoint
    ]
    for expr in divergent:
        begin(c, expr, True)
        c.worker()
        status, text, _ = take(c)
        assert (status, text) == (4, "undef"), (expr, status, text)

    regular = {
        "int((2*x-1)/(2*x-1),x,0,1)": (1, 1e-12),
        "int((2*x-1)^2/(2*x-1)^2,x,0,1)": (1, 1e-12),
        "int(1/(2*x-1)^2,x,1,2)": (1/3, 1e-11),
        "int(1/(2*x-1)^2,x,2,1)": (-1/3, 1e-11),
        "int(1/((2*x-1)^2),x,0.50390625,1)": (63.5, 1e-7),
        "int(1/(2*x-1)^2,x,1/2,1/2)": (0, 1e-12),
        "int(1/sqrt(1-x),x,0,1)": (2, 2e-6),  # integrable endpoint
        # Symmetric cutoff, not a single integral across the pole.
        "int(1/(2*x-1),x,0,1/4)+int(1/(2*x-1),x,3/4,1)": (0, 1e-9),
    }
    for expr, (want, tolerance) in regular.items():
        begin(c, expr, True)
        c.worker()
        status, text, _ = take(c)
        assert status == 0 and math.isclose(float(text), want, rel_tol=0, abs_tol=tolerance), (
            expr, status, text, want)
    print(f"PASS {len(divergent)} divergent affine poles, {len(regular)} convergence/cancellation controls")


if __name__ == "__main__":
    run(sys.argv[1])
