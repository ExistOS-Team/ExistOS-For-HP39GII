#!/usr/bin/env python3
"""Real Calc keys for power capture and safe repeated structure edits."""
import argparse
from pathlib import Path
from fd import KEYS
from natural_equation import run

KEYS.update(XY=49, ABC=26)


def check(elf):
    for keys, command, answer in (
        ('2 X2 X2', '(2^2)^2', '16'),
        ('2 XY 3 RIGHT X2', '(2^(3))^2', '64'),
        ('2 X2 ABC 3', '((2^2)/(3))', '4/3'),
        ('2 X2 ABC BS', '2^2', '4'),
        ('2 XY 3 RIGHT XY 2', '(2^(3))^(2)', '64'),
        ('2 XY 3 X2', '2^(3^2)', '512'),
        ('NEG 2 X2 X2', '-(2^2)^2', '-16'),
        ('LP NEG 2 RP X2 X2', '((-2)^2)^2', '16'),
        ('1 ABC 2 ABC 3', '((1)/(((2)/(3))))', '3/2'),
    ):
        req, rows = run(elf, keys + ' ENTER . .')
        assert req == [command], (keys, req)
        assert rows[-1][1:3] == [command.encode(), answer.encode()], (keys, rows)
    print('PASS Calc power templates: full left operand, sign/slot boundaries, undo, nested fraction')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf', type=Path)
    check(parser.parse_args().elf)
