#!/usr/bin/env python3
"""Check Natural's axis through physical keys and linked LCD pixels."""
import argparse
from pathlib import Path

from edition import png
from fd import KEYS
from natural_equation_review import run

KEYS.update(ABC=26)


def dark(frame, x, y):
    n = frame[128*y + x//2]
    return ((n if x % 2 else n >> 4) & 15) < 8


def prefix(frame, top=76, bottom=112):
    # '12+' only: structure and cursor start from x=21.
    return {(x, y) for y in range(top, bottom) for x in range(3, 21)
            if dark(frame, x, y)}


def translated(points, dy):
    return {(x, y+dy) for x, y in points}


def replay(elf, seq, raw, answer):
    req, history, frames = run(elf, seq + " ENTER . .")
    assert req == [raw] and history[-1] == ("E", raw, answer), (req, history)
    return frames


def check(elf, out=None, old=None):
    seq = "1 2 PLUS 3 ABC 4 RIGHT PLUS 5 SH F4 SH F4"
    raw = "12+((3)/(4))+5"
    frames = replay(elf, seq, raw, "71/4")
    ref = prefix(frames[3])
    assert ref
    # Insert, fill, leave denominator, continue typing, shrink again.
    for index in (4, 5, 6, 7, 8, 12):
        assert prefix(frames[index]) == ref, (elf, "axis moved", index)
    # Expanded mode moves the whole panel 23 px upwards; shrinking
    # restores frame alignment without remnants from either layout.
    assert prefix(frames[10], 54, 90) == translated(ref, -23)
    assert prefix(frames[12]) == ref
    # '+' crossing and the filled fraction bar use the same raster row.
    plus_y, = [y for y in range(76,112)
               if all(dark(frames[5], x, y) for x in range(15,20))]
    bar_y, = [y for y in range(76,112)
              if all(dark(frames[5], x, y) for x in range(23,31))]
    assert bar_y == plus_y, (bar_y, plus_y)

    for keys, text, value, before, transitions in (
        ("1 2 PLUS 3 ABC BS", "12+3", "15", 3, (4,5)),
        ("1 2 PLUS 3 X2", "12+3^2", "21", 3, (4,)),
        ("1 2 PLUS SH X2 9 RIGHT", "12+sqrt(9)", "15", 2, (4,5,6)),
    ):
        fs = replay(elf, keys, text, value)
        for i in transitions:
            assert prefix(fs[i]) == prefix(fs[before]), (elf, keys, i)

    # A radicand keeps the surrounding text size. Its fraction rule
    # must line up with the plus even though both fraction slots shrink.
    nested = replay(elf, "SH X2 1 PLUS 3 ABC 4 RIGHT RIGHT",
                    "sqrt(1+((3)/(4)))", "1/2*sqrt(7)")[8]
    nested_plus, = [y for y in range(77,111)
                     if all(dark(nested,x,y) for x in range(17,22)) and
                     dark(nested,19,y-1) and dark(nested,19,y+1)]
    nested_bar, = [y for y in range(76,112)
                    if all(dark(nested,x,y) for x in range(24,34)) and
                    not dark(nested,23,y) and not dark(nested,34,y)]
    assert nested_plus == nested_bar, (nested_plus, nested_bar)

    if old:
        prior = replay(old, seq, raw, "71/4")
        assert prefix(prior[4]) == translated(prefix(prior[3]), -3)
        if out:
            out.mkdir(parents=True, exist_ok=True)
            pair = [f for idx in (3,4,5,8,10,12) for f in (prior[idx],frames[idx])]
            png(out / "axis-genuine-arm-1x.png", pair, 1, 2)
            threshold = bytes(((15 if x >> 4 >= 8 else 0) << 4) |
                              (15 if x & 15 >= 8 else 0) for x in range(256))
            png(out / "axis-genuine-arm-1bit.png",
                [f.translate(threshold) for f in pair], 1, 2)
    print("PASS fixed axis through fraction entry/removal, expansion, powers and radicals; unchanged submissions")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("elf", type=Path)
    p.add_argument("--old-elf", type=Path)
    p.add_argument("--out", type=Path)
    a = p.parse_args()
    check(a.elf, a.out, a.old_elf)
