"""2D starter ownership: inspect actual ARM Trace labels and NUM slot IDs."""
import argparse

from slope import drive
from table import probe


def check(path):
    sin1 = b'f1 x=1 y=0.8415'
    parabola1 = b'f1 x=1 y=1'
    parabola2 = b'f2 x=1 y=1'
    cases = (
        # Direct expression -> f1, even when its spelling is the same as the demo.
        ('X X2 PLOT . .', (parabola1, parabola1), (0,)),
        ('SIN X PLOT . .', (sin1, sin1), (0,)),
        # Explicitly choosing f2 must not silently move the entry to f1.
        ('SYMB DOWN X X2 ENTER . . PLOT . .', (parabola2, parabola2), (1,)),
        # Confirmed f1 or a user toggle means that f1 is an actual user curve.
        ('SYMB ENTER ENTER DOWN X X2 ENTER . . PLOT . .', (sin1, parabola2), (0, 1)),
        ('SYMB F2 DOWN X X2 ENTER . . UP F2 PLOT . .', (sin1, parabola2), (0, 1)),
        # Cancelling a draft never claims or deletes an empty slot.
        ('SYMB DOWN ENTER F6 PLOT . .', (sin1, sin1), (0,)),
    )
    for setup, labels, slots in cases:
        header = drive(path, setup, '6 1 ENTER 1 2')
        actual = tuple(t for _, t in header.info[-2:])
        assert actual == labels, (setup, actual, labels)
        table = probe(path, setup+' 6 1 ENTER NUM')[-1]
        expected = [(1+r*.5, s) for r in range(6) for s in slots]
        assert table.samples == expected, (setup, table.samples, expected)
    print('PASS 2D demo ownership: direct input, identical spelling, SYMB f2, '
          'confirmed f1, disabled f1, cancel; Trace labels and NUM columns')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf')
    check(p.parse_args().elf)
