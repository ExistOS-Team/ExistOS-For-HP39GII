#!/usr/bin/env python3
"""Exact and mixed cumSum gate: matched linked ARM instructions/model page reads."""
import argparse
from itertools import accumulate
from pathlib import Path

from cas_release import counts


def list_text(values):
    return "[" + ",".join(map(str, values)) + "]"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("elf", type=Path)
    parser.add_argument("--baseline", type=Path)
    args = parser.parse_args()
    rows = []
    for starting, step in [(1, 1), (-23, 2), (92, -3)]:
        for n in (8, 32, 64, 128):
            values = [starting + step*i for i in range(n)]
            partial = list(accumulate(values))
            if n == 8:
                rows.append(("cumSum(" + list_text(values) + ")", list_text(partial)))
            else:
                first, last = values[0], values[-1]
                rows.append((f"sum(cumSum(seq(x,x,{first},{last},{step})))", str(sum(partial))))
    target_n = len(rows)
    rows += [
        ("cumSum([2147483647,1,-1])", "[2147483647,2147483648,2147483647]"),
        ("cumSum([0,-2147483647,-1,1])", "[0,-2147483647,-2147483648,-2147483647]"),
        ("cumsum([1/2,2,-3/4])", "[1/2,5/2,7/4]"),
        ("cumSum([[1,2],[3,4]],col)", "matrix[[1,3],[3,7]]"),
        ('cumSum(["a","b"])', '["a","ab"]'),
        ("cumSum([])", "0"),
        ("cumSum([1,x,2])", None),
        ("cumSum([1.25,2,-0.5])", None),
    ]
    query = [(expr, False) for expr, _ in rows]
    new = counts(args.elf, query)
    old = counts(args.baseline, query) if args.baseline else new
    for (expr, expected), a, b in zip(rows, old, new):
        assert a[0] == b[0], (expr, a[0], b[0])
        assert b[0][0] == 0, (expr, b[0])
        if expected is not None:
            assert b[0][1].replace(" ", "") == expected, (expr, b[0][1], expected)
        print(expr, "cold", a[1][:3], "->", b[1][:3],
              "repeat", a[2][:3], "->", b[2][:3], flush=True)
    for label, span in [("integer", slice(target_n)), ("controls", slice(target_n, None))]:
        for i, when in [(1, "cold"), (2, "repeat")]:
            results = [tuple(map(sum, zip(*(row[i][:3] for row in panel[span])))) for panel in (old,new)]
            print(label, when, "(instructions, reads, faults)", *results, flush=True)
    print("PASS", len(rows), "cases", flush=True)


if __name__ == "__main__":
    main()
