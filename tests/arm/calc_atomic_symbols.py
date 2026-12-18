"""Actual keys of Calc/SYMB; full math tokens are atomic, persisted as ASCII."""
from pathlib import Path
import sys

from argument_edit import seed
from editor import replay
from fd import FatFs, H, session, snapshot

def submitted(elf, keys, expected, original=None):
    entries = seed(original) if original is not None else None
    v=FatFs({H:snapshot(1,entries)} if entries else {})
    req,mode,_=session(elf, keys+' ENTER . .', v)
    assert req == [(expected.encode(),0)] and not mode, (keys,expected,req)
    # Archive uses the same ASCII expression that went to the CAS; do not
    # silently normalise a calculator glyph, symbol alias, or quoted name.
    files=b'\n'.join(v.files.get(p,b'') for p in (H,'/calc_history.bak'))
    assert ('\t'+expected+'\t').encode() in files, (keys,files)

def check(elf):
    for keys, expected, source in (
        ('SH 3 LEFT 2 TIMES','2*pi',None),
        ('F2 0 LEFT 3 TIMES','3*infinity',None),
        ('NEG F2 0 LEFT 2 TIMES','-2*infinity',None),
        ('SH 3 PLUS F2 0 LEFT RIGHT BS 2','pi+2',None),
        ('NEG F2 0 BS 7','-7',None),
        ('SH 3 BS 7','7',None),
        ('UP F1 BS 7','-7','-oo'),
        ('UP F1 BS 7','-7','-inf'),
        ('UP F1 LEFT 2 TIMES','2*oo','oo'),
        ('UP F1 LEFT BS','"p"','"pi"'),
        ('UP F1 LEFT LEFT BS','piot','pilot'),
        ('UP F1 LEFT BS PLUS 2','pi+2','p+i'),
        ('F2 0 SH F1 LEFT SH LP ON SH RP','infinity',None),
        ('SH 3 SH F1 LEFT SH LP ON SH RP','pi',None),
        ('NEG F2 0 SH F1 LEFT SH LP ON SH RP','infinity',None),
        ('F2 0 SH F1 LEFT SH LP ON SH RP PLUS SH 3','infinity+pi',None),
        ('F2 0 SH LP ON SYMB DOWN ENTER SH RP LEFT RIGHT BS SH 3 '
         'ENTER . . ENTER SH LP F6 APPS SH RP','pi',None),
    ):
        submitted(elf,keys,expected,source)
    # Source bounds are byte offsets, not projected columns. Starting
    # beyond forty bytes must not land inside or break an eight-byte name.
    prefix='1+'*22
    for token in ('infinity','oo','pi'):
        submitted(elf,'UP F1 SH LEFT '+'RIGHT '*(len(prefix)+1)+'PLUS 5',
                  prefix+token+'+5+pi',prefix+token+'+pi')

    # Off-to-on and back, same frame after a one-step crossing; movement
    # must repaint only its editor band when there is no viewport shift.
    for keys in ('SH 3 LEFT RIGHT','F2 0 LEFT RIGHT',
                 'NEG F2 0 LEFT RIGHT','SH 3 PLUS F2 0 LEFT RIGHT'):
        frames,h=replay(elf,keys,True)
        assert not h
        assert frames[-1].frame==frames[-3].frame,keys
        assert 0<frames[-2].pixels<512 and 0<frames[-1].pixels<512,(keys,frames[-2].pixels)
    # Before the atom, at the very last column of an otherwise ASCII
    # expression, even seven-pixel infinity must be visible whole.
    boundary='1+'*19+'-oo+1'
    t,_=replay(elf,'UP F1 SH LEFT '+'RIGHT '*40+'LEFT',True,saved=seed(boundary))
    shape=(0x6c,0x92,0x92,0x92,0x6c)
    def dark(frame,x,y):
        b=frame[128*y+x//2]
        return (b & 15 if x & 1 else b >> 4)==1
    for f in t[-3:]:
        assert any(all(dark(f.frame,x+j,y+i)==bool(row & (128>>j))
                       for i,row in enumerate(shape) for j in range(7))
                   for x in range(210,244) for y in range(97,103)),(
                       'right edge split or hid infinity',f.key)
    print('PASS atomic Pi and infinity key movement, whole-token BS/Wrap/clipboard, long row and no visual jump')

if __name__=='__main__':
    check(Path(sys.argv[1]))
