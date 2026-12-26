#!/usr/bin/env python3
"""Natural Calc keyboard navigation must follow literally displayed depth fallback."""
from pathlib import Path
import argparse
from natural_equation_review import run

CASES = (
    ('[[[[[sqrt(4)]]]]]', 'SH LEFT ' + 'RIGHT ' * 11 + 'BS 9',
     '[[[[[sqrt(9)]]]]]'),
    ('[[[[[root(8,3)]]]]]', 'SH LEFT ' + 'RIGHT ' * 13 + 'BS 2',
     '[[[[[root(8,2)]]]]]'),
    ('[[[[[root(8,3)]]]]]', 'SH LEFT ' + 'RIGHT ' * 12 + 'LEFT BS 9',
     '[[[[[root(9,3)]]]]]'),
)
if __name__ == '__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf',type=Path)
    parser.add_argument('--observe',action='store_true')
    args=parser.parse_args()
    for start, keys, expected in CASES:
        req,hist,_=run(args.elf,'UP F1 '+keys+' ENTER . .',start)
        if not args.observe:
            assert req==[expected] and hist[-1][:2]==('E',expected),(start,keys,req,hist)
        print(start, '=>', req, hist[-1])
