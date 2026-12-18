"""Verify Calc/SYMB display-only constants through linked ARM keypad/LCD."""
import sys
from pathlib import Path
from editor import replay

PI = (0, 0, 0, 0xfc, 0x48, 0x48, 0x48, 0x48, 0x48, 0x84, 0, 0)
INF = (0, 0, 0, 0, 0x6c, 0x92, 0x92, 0x92, 0x6c, 0, 0, 0)


def pixel(frame, x, y):
    b=frame[y*128+x//2]
    return b&15 if x&1 else b>>4


def glyph(frame, x, y, rows, ink=1, paper=15, width=None):
    if width is None:
        width=7 if any(r&2 for r in rows) else 6
    for i, row in enumerate(rows):
        for j in range(width):
            col = x+j
            b = frame[(y+i)*128+col//2]
            color = b & 15 if col & 1 else b >> 4
            if color != (ink if row & (128 >> j) else paper):
                return False
    return True


def check(elf):
    t, history = replay(elf, 'SH 3 LEFT RIGHT ENTER . .', True)
    assert glyph(t[1].frame, 7, 96, PI), 'keyboard pi'
    assert glyph(t[2].frame, 9, 96, PI), 'left of atomic π'
    assert t[1].frame == t[3].frame, 'returning past token restores original LCD pixels'
    assert b'E\tpi\t' in history, history
    # History source is symbolic in the small font (the result already uses Pretty).
    assert any(glyph(t[-1].frame, x, y, PI[2:10], ink=4)
               for x in range(7, 60) for y in range(17, 89)), 'history input π'

    t, history = replay(elf, 'F2 0 LEFT RIGHT SH F1 LEFT F6 ENTER . . UP F4', True)
    assert glyph(t[1].frame, 7, 96, INF), 'F2 infinity'
    assert glyph(t[2].frame, 9, 96, INF), 'left of atomic ∞'
    assert t[1].frame == t[3].frame, 'infinity delta restoration'
    assert glyph(t[6].frame, 9, 96, INF,paper=11), 'Wrap selects every column of ∞'
    assert b'E\tinfinity\t' in history, history
    for frame in (t[-3].frame,t[-1].frame):
        assert any(glyph(frame,x,y,INF[1:11])
                   for x in range(6,246) for y in range(16,90)), 'result ∞ / Pretty'
    assert pixel(t[1].frame,14,97)==1, 'caret exactly seven pixels after ∞'

    t, _ = replay(elf, 'F2 0 PLUS 1 SH LEFT', True)
    assert glyph(t[1].frame, 7, 96, INF)
    # The compact cell's successor is '+' (x=14), not after seven blank cells.
    frame=t[3].frame
    assert any((frame[y*128+x//2] & 15 if x&1 else frame[y*128+x//2]>>4)==1
               for x in range(14,20) for y in range(96,108))


    t, _ = replay(elf, 'SH 3 X LEFT RIGHT', True)
    assert glyph(t[1].frame, 7, 96, PI)
    assert not glyph(t[2].frame, 7, 96, PI), 'identifier suffix invalidates prior glyph'

    t, _ = replay(elf, 'SYMB DOWN ENTER SH 3 LEFT RIGHT ENTER', True)
    assert glyph(t[4].frame, 60, 39, PI), 'SYMB input pi'
    assert glyph(t[5].frame, 62, 39, PI), 'SYMB caret jumps left of π'
    # A freshly painted edit box must exactly match the incremental
    # one, including the generated right delimiter and caret gap.
    for seq in ('SIN SH 3 LEFT', 'SIN SH 3 RIGHT LEFT', 'F2 0 PLUS 1 LEFT', 'F2 0 BS'):
        t, _ = replay(elf, seq+' F2 F6', True)
        assert t[-3].frame[96*128:108*128]==t[-1].frame[96*128:108*128], ('compact delta vs full', seq)
    for expr, col in (('"pi"', 13), ('"a\\\"pi"', 31), ('xpi', 13), ('pi_1', 7)):
        t, _ = replay(elf, 'UP F1', True, saved=f'E\t{expr}\t0\n'.encode())
        assert not glyph(t[-1].frame, col, 96, PI), expr
    text='1+'*20+'infinity+1'
    t, _ = replay(elf, 'UP F1 SH LEFT SH RIGHT LEFT LEFT LEFT .', True,
                  saved=f'E\t{text}\t0\n'.encode())
    assert any(glyph(t[5].frame, x, 96, INF) for x in range(7, 240)), 'panned infinity'
    # Source viewport ends in the middle of two bytes spelling "oo".
    # Earlier π leaves enough visual pixels to render the entire ∞
    # here, even though its second byte is outside the raw viewport.
    text='pi+'+'1+'*18+'oo+1'
    t, _ = replay(elf,'UP F1 SH LEFT',True,saved=f'E\t{text}\t0\n'.encode())
    assert glyph(t[-1].frame,237,96,INF), 'raw right edge preserves full ∞'
    for body, rows, expected in (('+infinity', INF, True), ('pi', PI, True),
                                 ('"+infinity"', INF, False), ('"pi"', PI, False)):
        t, _ = replay(elf, '.', False, saved=f'E\t1\t{body}\n'.encode())
        seen=any(glyph(t[0].frame, x, y, rows)
                 for x in range(180, 246) for y in range(20, 93))
        assert seen==expected, ('plain history result', body)
    # Actual CAS spellings in plain mode, not synthetic result fixtures.
    # F2 CopyR must redisplay the same symbol yet resubmit the unmodified
    # source alias. The negative sign remains separate and takes one cell.
    for key, expr, raw, x in (('NEG','-infinity','-oo',13), ('PLUS','+infinity','oo',7)):
        t, history = replay(elf, key+' F2 0 ENTER . . UP F2 ENTER . .', False)
        assert f'E\t{expr}\t{raw}\nE\t{raw}\t{raw}\n'.encode() in history, history
        assert any(glyph(t[5].frame,xx,yy,INF)
                   for xx in range(222,246) for yy in range(65,91)), ('plain CAS result', raw)
        assert glyph(t[7].frame,x,96,INF), ('raw CopyR displays symbol', raw)
    for body in ('book','infiniteVar','oo2','"inf"','"oo"','`oo`','`left oo right`'):
        t, _ = replay(elf, '.', False, saved=f'E\t1\t{body}\n'.encode())
        assert not any(glyph(t[0].frame,x,y,INF)
                       for x in range(180,246) for y in range(20,93)), ('not a constant', body)

    # Positive pixel evidence: inside a Giac quoted name both letters
    # remain present rather than becoming one infinity cell.
    t, _ = replay(elf, 'UP F1', False, saved=b'E\t`oo`\t0\n')
    o=(0,0,0,0,0,0x70,0x88,0x88,0x88,0x70,0,0)
    assert glyph(t[-1].frame,13,96,o) and glyph(t[-1].frame,19,96,o), 'backquoted literal oo'

    for body, rows in (('+infinity', INF), ('-infinity', INF), ('pi', PI)):
        t, _ = replay(elf, '. UP F4', True, saved=f'E\t1\t{body}\n'.encode())
        for frame in (t[0].frame,t[-1].frame):
            assert any(glyph(frame,x,y,rows[1:11])
                       for x in range(5,246) for y in range(16,91)), ('Pretty constant', body)

    # A visually fitting card must not move if declared storage uses
    # multi-byte spellings. Long rows must pan whole tokens, not letters.
    text='infinity+'*11+'pi'
    t, _ = replay(elf, 'UP RIGHT RIGHT RIGHT', False, saved=f'E\t{text}\t{text}\n'.encode())
    assert all(f.frame==t[0].frame for f in t), 'fitting symbolic card must not pan'
    text='infinity+'*20+'pi'
    t, _ = replay(elf, 'UP RIGHT LEFT', False, saved=f'E\t{text}\t{text}\n'.encode())
    y=next(y for y in range(17,91) if glyph(t[0].frame,21,y,INF[2:10],ink=4,paper=13))
    assert not glyph(t[1].frame,21,y,INF[2:10],ink=4,paper=13)
    assert glyph(t[1].frame,27,y,INF[2:10],ink=4,paper=13), 'three-column pan starts +∞'
    assert t[0].frame==t[2].frame, 'panning back restores the complete card'
    print('PASS Calc/SYMB symbol pixels, signed and plain results, delta, Wrap and glyph-aware history pan')



if __name__ == '__main__':
    check(Path(sys.argv[1]))
