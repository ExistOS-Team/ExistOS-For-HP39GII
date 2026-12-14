"""Linked ARM926 3D navigation. Dynamic blocks and instruction hooks count
different things; neither measures cycles, page misses, or real LCD speed.
"""
import argparse
import hashlib
from collections import deque
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0
from keypad import KEYS
from surface import Surface


def area(v):
    return sum((r-l+1)*(b-t+1) for l, t, r, b in v.transfers)


def actions(path, old=False):
    v = Surface(path, measure=True)
    first = v.settle()
    blocks, pixels, views = [], [], [first]
    for key in ('RIGHT', 'F5', 'F6'):
        v.blocks = 0
        v.transfers.clear()
        views.append(v.tick(key))
        blocks.append(v.blocks)
        pixels.append(area(v))
    assert v.calls == 51 and v.rows == 25
    assert views[1] == views[3] != views[2]
    if not old:
        assert max(pixels[1:]) < 7200
    v.finish()
    # Separate instruction pass avoids changing the translated-block counts.
    v = Surface(path)
    v.settle()
    count = 0

    def record(uc, addr, size, data):
        nonlocal count
        count += 1

    hook = v.u.hook_add(UC_HOOK_CODE, record)
    v.u.ctl_flush_tb()
    insns = []
    for key, frame in zip(('RIGHT', 'F5', 'F6'), views[1:]):
        count = 0
        assert v.tick(key) == frame
        insns.append(count)
    v.u.hook_del(hook)
    v.finish()
    print('RIGHT/Trace/Back: blocks', blocks, 'instructions', insns, 'LCD', pixels)
    return views, blocks, insns


def gallery(path):
    v = Surface(path)
    frames = [v.settle()]
    for i in range(6):
        if i:
            v.tick('F2')
            frames.append(v.settle(24))
        # Include clipped zoom, all quadrants, both mesh and shade,
        # undefined vertices, marker near/off screen, back and reset.
        for k in ('RIGHT '*5+'UP', 'PLUS '*4, 'RIGHT '*7, 'F3', 'RIGHT '*6,
                  'DOWN '*5, 'F5', 'UP '*11, 'LEFT '*11, 'F6', 'F3', 'BS'):
            frames.append(v.tick(k))
    assert v.rows == 150
    print('gallery', len(frames), hashlib.sha256(b''.join(frames)).hexdigest()[:16],
          'stack', v.finish())
    return frames


def shortcuts(path):
    v = Surface(path)
    first = v.settle()
    for digit, step in (('4', 'LEFT'), ('6', 'RIGHT'), ('2', 'DOWN'), ('8', 'UP')):
        one = v.tick(digit)
        assert one != first
        assert v.tick('BS') == first
        assert v.tick((step+' ')*6) == one
        assert v.tick('BS') == first
    assert (v.calls, v.rows) == (50, 25)
    v.transfers.clear()
    assert v.tick('BS') == first and not v.transfers
    # A batch in one input tick must not leave the wrong marker/softkeys.
    fifo = deque()

    def more(u, addr, size, data):
        if u.reg_read(UC_ARM_REG_R0) == 0xffffffff and fifo:
            u.reg_write(UC_ARM_REG_R0, KEYS[fifo.popleft()] | 0x10000)

    addr = v.c.sym['ll_vm_pop_key'] & ~1
    hook = v.u.hook_add(UC_HOOK_CODE, more, begin=addr, end=addr)
    v.u.ctl_flush_tb()
    for command in ('F5 RIGHT', 'LEFT F6 RIGHT', 'F5 F6', 'NUM PLUS',
                    'F5 LEFT F5', 'BS F6', 'ENTER ON ENTER', 'ON'):
        key, *rest = command.split()
        fifo.extend(rest)
        painted = v.tick(key)
        assert not fifo and painted == v.force(), command
    v.u.hook_del(hook)
    for k in ('BS', 'F5', 'RIGHT '*11, 'PLUS '*4, 'UP '*11, 'F6',
              'F5', 'BS', 'F6', 'F3', 'F5', 'ON'):
        assert v.tick(k) == v.force(), k
    assert v.rows == 25
    v.finish()


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('firmware')
    ap.add_argument('--baseline')
    args = ap.parse_args()
    shortcuts(args.firmware)
    new = actions(args.firmware)
    frames = gallery(args.firmware)
    if args.baseline:
        old = actions(args.baseline, True)
        assert old[0] == new[0] and gallery(args.baseline) == frames
        assert all(a > 2*b for a, b in zip(old[1], new[1]))
        assert all(a > b for a, b in zip(old[2], new[2]))
    print('PASS exact rotations, trace enter/exit, key bursts, clipped edges and holes')
