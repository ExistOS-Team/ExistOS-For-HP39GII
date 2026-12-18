"""Matched ARM foreground workloads of transparent and clipped 4bpp text.
No cycles or real storage bus: count retired instructions and translated blocks
separately, preserving each 4bpp frame on the APPS, 2 and 3D entry paths.
"""
import argparse
import hashlib
from unicorn import UC_HOOK_CODE, UC_HOOK_BLOCK
from editor import replay
from python_app import PythonKeys
from surface import Surface
from scratch import fast as draft


def work(path, insns=False):
    count = 0
    totals = {}
    frames = []

    def bump(uc, addr, size, ctx):
        nonlocal count
        count += 1

    def tick(w, cases):
        nonlocal count
        h = w.u.hook_add(UC_HOOK_CODE if insns else UC_HOOK_BLOCK, bump)
        w.u.ctl_flush_tb()
        for label, keys in cases:
            count = 0
            for key in keys.split():
                frames.append(w.tick(key))
            totals[label] = count
        w.u.hook_del(h)
        w.u.ctl_flush_tb()

    src = b''.join(b'    sum_%02d += math.sqrt(i + j * %d)\r\n' % (i, i+1) for i in range(72))
    w = PythonKeys(path, {'/example.py':src})
    w.tick('DOWN ENTER')
    tick(w, [('preview','RIGHT DOWN UP LEFT'),('help','VIEWS ON'),
             ('files','F6 DOWN UP'),('draft','SYMB F4 ENTER 1 PLUS 2')])
    w.tick('F6 F5')
    stack = w.finish()
    assert frames[3] == frames[5] and frames[4] != frames[3]
    v = Surface(path)
    initial = v.settle()
    tick(v, [('3D-help','VIEWS'),('3D-back','ON')])
    assert frames[-2] != frames[-1] == initial
    v.finish()
    groups = [('enter','.'),
              ('digits','1 PLUS 2 TIMES 3 LEFT RIGHT ON'),
              ('modes','SH HOME DOWN UP F6'),
              ('catalog','MATH DOWN UP F6'),
              ('templates','F1 DOWN UP F6 F2 DOWN UP F6'),
              ('keys','SH VIEWS RIGHT LEFT F6'),
              ('answer','1 SLASH 3 ENTER . .'),
              ('fraction','F3 F3 UP F4 F3 F6 F6'),
              ('integral','F1 2 X X2 LEFT RIGHT ON'),
              ('Sigma','SH PLUS X X2 LEFT RIGHT ON')]
    t, hist = replay(path, ' '.join(keys for _, keys in groups), True, insns=insns)
    assert hist.endswith(b'E\t1/3\t1/3\t0.333333333333\n')
    frames.extend(x.frame for x in t)
    i = 0
    for label, keys in groups:
        j = i + len(keys.split())
        totals[label] = sum(x.work for x in t[i:j])
        i = j
    assert i == len(t)
    print('instr' if insns else 'blocks', totals, 'Python stack', stack[0])
    return frames, totals


def measure(path):
    frames, blocks = work(path)
    other, code = work(path, True)
    assert frames == other
    return frames, blocks, code


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--baseline', help='opt27 ELF built with the same compiler')
    p.add_argument('elf')
    args = p.parse_args()
    frames, blocks, code = measure(args.elf)
    if args.baseline:
        previous, before, old_code = measure(args.baseline)
        assert frames == previous
        for k in ('preview','help','3D-help','modes','catalog','templates','keys'):
            assert 5*blocks[k] < 4*before[k] and 5*code[k] < 4*old_code[k], k
        assert sum(code.values()) < sum(old_code.values()) * 0.8
        print('suite total instructions', sum(old_code.values()), '->', sum(code.values()))
        # Full-screen text got faster too; compare normal edits directly
        # with the previous release, not just the same-build repaint ratio.
        prior, old_frames = draft(args.baseline, False)
        partial, edited = draft(args.elf, False)
        assert old_frames == edited and prior[2] == partial[2]
        assert partial[0] < prior[0], (partial, prior)
        print('68 real draft keys, partial blocks', prior[0], '->', partial[0])
    print('PASS text screens, editors, formulas and 3D:', len(frames), 'frames',
          hashlib.sha256(b''.join(frames)).hexdigest()[:16])
