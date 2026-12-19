"""v3.7 input candidate: replay the manual examples and optionally capture 4bpp LCD pairs."""
import argparse
from pathlib import Path
from argument_edit import submit
from keypad import run, KEYS
from fatfs import FatFs
from edition import png

KEYS.update(ALPHA=56, POW=49)


def check(elf):
    submit(elf, 'SH PLUS 2 POW X SH DOWN SH DOWN 1 SH DOWN ALPHA RP ALPHA ALPHA',
           'sum(2^x,x,1,m)', '2^(m+1)-2')
    vol = FatFs()
    run(elf, vol, 'X ENTER . . SH PLUS SH ENTER SH DOWN SH DOWN NEG 2 SH DOWN NEG 1 ENTER . . HOME')
    assert b'sum(ans,x,-2,-1)\t-3' in vol.files['/calc_history.txt']
    submit(elf, 'SH PLUS SH ENTER SH 5 0 SH 6 SH DOWN BS ALPHA SLASH ALPHA ALPHA SH DOWN 0 SH DOWN 1 0',
           'sum(ans[0],n,0,10)')
    print('PASS manual keys: symbolic bound, negative bounds, recurrence-index submission')


def frame(elf, keys):
    frames = []
    def obs(c, key, fb):
        if key is not None:
            frames.append(bytes(c.u.mem_read(fb, 128 * 127)))
    run(elf, FatFs(), keys + ' HOME', observe=obs, settings=True)
    return frames[len(keys.split()) - 1]


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('elf', type=Path)
    ap.add_argument('--baseline', type=Path)
    ap.add_argument('--image', type=Path)
    args = ap.parse_args()
    check(args.elf)
    if args.image:
        assert args.baseline
        pairs = [('F2', 'F2'), ('SH PLUS', 'SH PLUS'), ('SH 3 PLUS F2 6', 'SH 3 PLUS F2 0'),
                 ('F5', 'F5'), ('SH HOME', 'SH HOME'), ('F5 F4 ALPHA ALPHA', 'SH HOME F2 DOWN DOWN F5 F6 ALPHA ALPHA')]
        png(args.image, [frame(elf, keys) for pair in pairs
                         for elf, keys in zip((args.baseline, args.elf), pair)], 2, 2)
