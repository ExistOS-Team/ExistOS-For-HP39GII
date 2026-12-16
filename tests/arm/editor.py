"""Replay APPS -> Calc and SYMB edits. One key per UI frame
in the linked ARM code, not real bus speed, wall time or task scheduling.
"""
import argparse
import hashlib
from collections import namedtuple
from unicorn import UC_HOOK_CODE, UC_HOOK_BLOCK
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_SP
from keypad import run, ENGINE, TEXT, word
from fatfs import FatFs, snapshot


Tick = namedtuple('Tick', 'key work pixels frame')


def replay(path, keys, natural=False, *, insns=False, blink=False, saved=None):
    ticks = []
    work = pixels = 0
    elapsed = 1
    # Only blink tests advance the clock, on idle ticks and Shift.
    seq = keys.split()
    panel = bytearray(128*127)

    def count(uc, pc, size, opaque):
        nonlocal work
        work += 1

    def now(uc, pc, size, opaque):
        uc.reg_write(UC_ARM_REG_R0, elapsed)

    def observe(c, key, fb):
        nonlocal work, pixels, elapsed
        if key is None:
            u = c.u
            def transfer(uc, pc, size, opaque):
                nonlocal pixels
                buf, x0, y0, x1 = [uc.reg_read(UC_ARM_REG_R0+i) for i in range(4)]
                y1 = c.read32(uc.reg_read(UC_ARM_REG_SP))
                assert buf == fb and 0 <= x0 <= x1 < 256 and 0 <= y0 <= y1 < 127
                pixels += (x1-x0+1)*(y1-y0+1)
                # Only transfer the dirty area. A framebuffer-only comparison
                # would miss a forgotten LCD commit or a stale last nibble.
                src = uc.mem_read(fb, len(panel))
                for row in range(y0, y1+1):
                    start, stop = row*128+(x0>>1), row*128+(x1>>1)+1
                    if x0 & 1:
                        panel[start] = (panel[start]&240) | (src[start]&15)
                        start += 1
                    if not x1&1:
                        stop -= 1
                        panel[stop] = (panel[stop]&15) | (src[stop]&240)
                    panel[start:stop] = src[start:stop]
            callback = ENGINE+0x7f00
            u.mem_write(callback, bytes.fromhex('1eff2fe1'))
            u.mem_write(TEXT+56, word(callback))
            u.hook_add(UC_HOOK_CODE, transfer, begin=callback, end=callback)
            if blink:
                addr = c.sym['ll_get_time_ms']
                u.mem_write(addr & ~1, bytes.fromhex('7047' if addr & 1 else '1eff2fe1'))
                u.hook_add(UC_HOOK_CODE, now, begin=addr & ~1, end=addr & ~1)
            u.hook_add(UC_HOOK_CODE if insns else UC_HOOK_BLOCK, count)
        else:
            assert panel == c.u.mem_read(fb, len(panel)), (key, len(ticks))
            ticks.append(Tick(key, work, pixels, bytes(panel)))
            if blink and len(ticks) < len(seq) and seq[len(ticks)] in ('.', 'SH'):
                elapsed += 501
            work = pixels = 0

    volume = FatFs({'/calc_history.txt': snapshot(1, saved)} if saved else {})
    run(path, volume, keys+' HOME', settings=natural, observe=observe)
    assert [t.key for t in ticks] == seq and ticks[0].pixels
    # Seeded replay starts with generation one in the primary slot; a
    # modified history is committed to the backup slot on the next exit.
    return ticks, volume.files.get('/calc_history.bak', volume.files.get('/calc_history.txt', b''))

def edit(path, insns=False):
    groups = [
        ('cold', '.'),
        ('short', 'LP 1 PLUS 2 RP TIMES 3 SLASH 4 PLUS 5 X2'),
        ('fill', 'PLUS 2 TIMES 3 MINUS 5 SLASH 7 ' * 3 + 'PLUS 9 PLUS'),
        ('tail', '2 PLUS 3 TIMES 4 MINUS 5 TIMES 6 SLASH 7 PLUS'),
        ('move', 'LEFT '*13+'RIGHT '*5),
        ('revise', 'BS BS SIN X 8 RIGHT'),
        ('jump', 'SH LEFT LEFT RIGHT SH RIGHT ON SYMB DOWN'),
        ('open', 'SIN'),
        ('symb', 'X RIGHT PLUS COS X RIGHT PLUS LP 3 TIMES X X2 RP SLASH 1 2'),
        ('finish', 'LEFT LEFT 9 SH LEFT RIGHT SH RIGHT F1 X X2 PLUS F3 X2 F4 4 ENTER . .'),
    ]
    frames, history = replay(path, ' '.join(k for _, k in groups), insns=insns)
    assert not history
    data = {}
    pos = 0
    for name, keys in groups:
        end = pos+len(keys.split())
        part = frames[pos:end]
        data[name] = (sum(f.work for f in part), sum(f.pixels for f in part))
        pos = end
    assert pos == len(frames)
    print('instructions' if insns else 'blocks', 'and pixels:', data)
    return [t.frame for t in frames], data


def display(path, natural):
    keys = ('1 SLASH 2 ENTER . . LP X PLUS 1 RP X2 ENTER . . UP F4 RIGHT F6 UP F3 F3 F6 '
            '1 SLASH ENTER . . 2 ENTER . . UP UP F1 ON 1 PLUS 2 ENTER . . UP F2 PLUS 3 ENTER . .')
    t, h = replay(path, keys, natural)
    assert b'E\t1/2\t1/2\t0.5\nE\t(x+1)^2\t(x+1)^2\n!\t1/\t' in h
    assert h.endswith(b'E\t1/2\t1/2\t0.5\nE\t1+2\t3\nE\t3+3\t6\n')
    # This is now an older card. Its F3 is hidden; a repeated key only
    # repeats the same notice, never changes mode or either result.
    assert t[19].frame != t[20].frame == t[21].frame
    assert t[19].frame[:76*128] == t[20].frame[:76*128]
    assert t[19].frame[92*128:] == t[20].frame[92*128:]
    return [x.frame for x in t], h


def edges(path):
    t, _ = replay(path, '1 PLUS 2 LEFT . . SH . RIGHT SYMB ENTER . . SH . RIGHT', blink=True)
    for p in (3,10):
        assert t[p].frame == t[p+2].frame != t[p+1].frame
        assert 0 < t[p+1].pixels <= 96
        # Blinking on a simultaneous SHIFT/top-bar frame cannot be dropped,
        # while the bottom softkey strip flips to the SHIFT layer and back.
        assert t[p+3].frame[14*128:112*128] == t[p+1].frame[14*128:112*128]
        assert t[p+4].frame[14*128:112*128] == t[p].frame[14*128:112*128]
        assert t[p+3].frame[112*128:] != t[p+1].frame[112*128:]
        assert t[p+3].frame[112*128:] == t[p+4].frame[112*128:]
        assert t[p+5].frame[112*128:] == t[p].frame[112*128:]
    print('blink blocks/pixels', [(t[k].work, t[k].pixels) for k in (4,11)])
    keys = 'LP '*11+'2 ENTER . . SH 5 1 ENTER . .'
    _, h = replay(path, keys, True)
    assert h == snapshot(1,b'E\t'+b'('*11+b'2'+b')'*11+b'\t2\nE\t[1]\t[1]\n')
    # 191 bytes, no room for both closers: keep the draft entirely intact.
    t, h = replay(path, 'LP LP '+'1 '*189+'ENTER . .', True)
    assert not h and t[-4].frame[93*128:] == t[-1].frame[93*128:]


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('--baseline')
    cli.add_argument('--instructions', action='store_true')
    cli.add_argument('elf')
    args = cli.parse_args()
    frames, result = edit(args.elf)
    if args.baseline:
        old_frames, previous = edit(args.baseline)
        assert old_frames == frames
        for group in ['short','tail','move','revise','symb']:
            assert 2*result[group][0] < previous[group][0]
            assert result[group][1] < previous[group][1]
    if args.instructions:
        assert edit(args.elf, True)[0] == frames
        if args.baseline:
            assert edit(args.baseline, True)[0] == frames
    plain, pretty = [display(args.elf, rich) for rich in (False, True)]
    assert pretty[0] != plain[0] and pretty[1] == plain[1]
    if args.baseline:
        assert plain == display(args.baseline, False) and pretty == display(args.baseline, True)
    edges(args.elf)
    all_frames = frames+plain[0]+pretty[0]
    print('PASS Calc/SYMB and 1D/2D history', len(all_frames),
          hashlib.sha256(b''.join(all_frames)).hexdigest()[:16])
