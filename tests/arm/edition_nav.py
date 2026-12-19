"""v3.6: compare the partial LCD path with an independent forced repaint."""
from pathlib import Path
import sys
from desktop_panel import Desktop,Volume,listing
from python_app import PythonKeys
from draft_motion import Screen
from editor import replay
from keypad import KEYS

def library(elf):
    disk={'/'+('z'*45 if i%3==2 else 'a')+str(i)+'.py':b'print(12)\n' for i in range(17)}
    w=PythonKeys(elf,disk)
    panel=Screen(w)
    counts=[]
    for k in ('DOWN DOWN DOWN DOWN UP UP UP UP '*3+
              'SH UP LEFT SH DOWN DOWN DOWN DOWN RIGHT SH DOWN SH UP UP RIGHT LEFT LEFT LEFT').split():
        panel.lcd.clear()
        f=w.tick(k)
        assert f==panel.lcd.pixels
        counts.append(panel.lcd.area())
        w.u.mem_write(w.c.sym['UIForceRefresh'],b'\1')
        assert f==w.tick('.')==panel.lcd.pixels,(k,len(counts))
    panel.close()
    w.finish()
    assert not w.started and not w.disk.writes
    print('PASS Library',len(counts),'first 24 moves',sum(counts[:24]),'worst',max(counts))
    return counts

def check(elf):
    counts=library(elf)
    # 249x80 library + 256x13 hint + 16x10 SH + 256x15 softkeys.
    assert max(counts)==249*80+256*13+160+256*15
    assert set(counts[:24])=={244*15*2}
    KEYS.update(ALPHA=56)
    d=Desktop(elf,Volume({b'/':listing(13)},{b'/File000.txt':b'0123456789\n'*60}))
    home=d.verify('HOME')
    lower=d.verify('ALPHA')
    upper=d.verify('ALPHA')
    assert home!=lower!=upper and d.verify('ALPHA')==home
    first=d.verify('F2 ENTER')
    page=d.verify('RIGHT')
    assert page!=first and d.verify('F2')==first and d.verify('F3')==page
    assert d.verify('SH UP')==first and d.verify('SH DOWN')==page
    d.verify('LEFT')
    assert not d.num('viewer_active') and not d.volume.writes
    print('PASS sticky alpha and reader page equivalents')
    for cols,prefix in [(1,''),(2,'SYMB ENTER ENTER DOWN X X2 ENTER . . ')]:
        ticks,hist=replay(elf,prefix+'NUM . . '+'DOWN '*8+'UP '*8+'SH VIEWS F6')
        frames=ticks[-19:-2]
        assert not hist and len(frames)==17
        for i,t in enumerate(frames):
            # x=0 is outside every digit, divider and label.
            assert t.frame[29*128]==0xdd
            assert all(t.frame[y*128]==(0x11 if 31<=y<=39 else 0xdd) for y in range(29,42))
            assert t.frame[42*128]==(0xee if i%2==0 else 0xff)
            # Glyphs and dividers must survive paper changes in place.
            for row in range(6):
                paper=13 if not row else 14 if ((i+row)&1) else 15
                y=29+row*13
                quads=t.frame[128*y:128*(y+13)]
                shades={x>>4 for x in quads}|{x&15 for x in quads}
                assert shades=={paper,1,10},(cols,i,row,shades)
            assert t.frame==frames[-1-i].frame
        assert frames[-1].frame==ticks[-1].frame
        print('PASS NUM',cols,'columns',len(frames),'frames, 16 moves',sum(t.pixels for t in frames[1:]))


def prompts(elf,out):
    from edition import png
    from cas_vars import ui
    from fatfs import snapshot
    shots=[]
    payload=snapshot(1,b''.join(b'v%02d\t%d\n'%(i,i)for i in range(14)))
    v,q,d,cards,f,_=ui(elf,'1',keys='VARS . . RIGHT F4 ON . LEFT SH DOWN BS F6 HOME',initial=payload)
    assert f[3]==f[5]==f[6]==f[9]==f[11] and f[2]==f[7] and f[4]==f[10]
    assert not v.writes and cards==[(b'Delete variable?',b'v05',b'ENTER / F5: Delete    F6: Cancel')]*2
    shots.extend([f[2],f[3],f[4]])
    for k in ('SH HOME','F1 RIGHT','F2','F5'):
        t,_=replay(elf,k+' SH DOWN SH UP F6')
        assert t[-6].frame==t[-2].frame!=t[-4].frame,(k,len(t))
        shots.append(t[-4].frame)
    t,_=replay(elf,'PLOT . . MATH DOWN DOWN DOWN DOWN DOWN DOWN DOWN DOWN F6')
    shots.extend([t[-2].frame])
    p=PythonKeys(elf,{})
    for keys in ['SYMB 1 PLUS 2','SH BS','F6 F6','F6 F4']:
        shots.append(p.tick(keys))
    p.tick('F6 F6 F5')
    assert not p.started and not p.disk.writes
    p.finish()
    assert len(shots)==12
    png(out,shots)
    print('PASS 12 additional focus, paging and confirmation states')


if __name__=='__main__':
    elf=Path(sys.argv[1])
    if len(sys.argv)>2 and sys.argv[2]=='--prompts':
        prompts(elf,Path(sys.argv[3]))
    else:
        check(elf)
        if len(sys.argv)>2:
            print('reference comparison')
            library(Path(sys.argv[2]))
