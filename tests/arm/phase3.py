"""Phase 3. Real linked ARM UI; emulated FIFO, FatFs, suspend boundary and LCD.
PYTHONPATH=build/arm-sim python3 -B tests/arm/phase3.py done.elf [--baseline base.elf]
"""
import argparse
from hashlib import sha256
from types import SimpleNamespace
from pathlib import Path
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_R1
from keypad import run, TEXT, RETURN, word
from fatfs import FatFs
from editor import replay
from desktop_panel import Desktop, Volume, listing, string
from python_app import PythonKeys
from draft_motion import Screen
from surface import Surface
from section import LCD


SQUARE = 'SYMB X X2 ENTER . . '
RESUME = (
    '1 PLUS 2', '1 SLASH 2 ENTER . . UP F4', 'SH F6', 'SH F5 8 F5', 'SH F5 1',
    'F1 DOWN', 'MATH F4', 'SH 4 .', SQUARE, SQUARE+'NUM .', SQUARE+'PLOT . .',
    SQUARE+'PLOT . . 8', 'SYMB SYMB F5', 'SH HOME', 'SH 7 .', '1 SH F1', 'SH VIEWS'
)


def check(elf, baseline):
    digest=sha256()
    labels=set()
    total=0

    def record(x):
        nonlocal total
        total+=1
        digest.update(x)
        return x

    def bar(c):
        # Observe every dynamic label before clipping. Include blank slots.
        a=(c.sym.get('_ZN10UI_SoftBar5paintEP10UI_DisplayPKPKcibbi') or c.sym['_ZN10UI_SoftBar5paintEP10UI_DisplayPKPKcibb']) & ~1
        def observe(u,addr,size,data):
            p=u.reg_read(UC_ARM_REG_R1)
            for i in range(6):
                addr=c.read32(p+4*i)
                if addr:
                    s=string(u,addr,8)
                    assert len(s)<=6,(i,s)
                    labels.add(s)
        c.u.hook_add(UC_HOOK_CODE,observe,begin=a,end=a)
        c.u.ctl_flush_tb()

    def restore(path,keys,previous=False):
        # The normal keypad fixture points at a synthetic display. Bind the
        # same display to the real shared 4bpp store used by UI_Resume.
        screen=None
        frames=[]
        def tick(c,key,unused):
            nonlocal screen
            u,fb=c.u,c.sym['g_ui_framebuffer']
            if key is None:
                u.mem_write(TEXT,word(fb))
                screen=Screen(SimpleNamespace(u=u,c=c,fb=fb))
                if not previous:bar(c)
                return
            raw=bytes(u.mem_read(fb,128*127))
            frames.append(raw)
            if not previous:
                assert raw==screen.lcd.pixels,(keys,key,'LCD')
                record(raw)
            if len(frames)==len(keys.split()):
                # Call the two linked display entry points at the suspend
                # boundary. Preserve the live foreground stack and registers.
                ctx=u.context_save()
                for fn in ('UI_Suspend','UI_Resume'):
                    u.reg_write(UC_ARM_REG_LR,RETURN)
                    u.emu_start(c.sym[fn],RETURN)
                u.context_restore(ctx)
                assert c.read32(TEXT)==fb and set(u.mem_read(fb,128*127))=={255}
                # SystemUICheckSuspendPoint sets this flag after UI_Resume.
                u.mem_write(c.sym['UIForceRefresh'],b'\1')
                screen.lcd.clear()
            elif len(frames)==len(keys.split())+1 and not previous:
                assert not u.mem_read(c.sym['UIForceRefresh'],1)[0]
                assert screen.lcd.area()>=256*127,(keys,screen.lcd.area())
                screen.lcd.clear()
            elif not previous and len(frames)>len(keys.split())+1:
                assert not screen.lcd,'forced refresh repeated'
        run(path,FatFs(),keys+' . . HOME',observe=tick)
        return frames[-1]==frames[-2]==frames[-3]

    if baseline:
        before=sum(restore(baseline,k,True) for k in RESUME)
        print('Baseline restored',before,'/',len(RESUME))
    for seq in RESUME:assert restore(elf,seq),seq
    print('PASS restored',len(RESUME),'states, LCD nibble comparison and idle frame')

    def calc(seq,desk=False):
        f=[]
        def observe(c,k,fb):
            if k is None:bar(c)
            else:f.append(record(bytes(c.u.mem_read(fb,128*127))))
        run(elf,FatFs(),seq+' HOME',observe=observe,desk=desk)
        return f[-1]

    for pref in ('F1 DOWN','F2 RIGHT','F5 DOWN DOWN','MATH DOWN'):
        assert calc(pref+' ENTER .')==calc(pref+' F5 .'),pref
    assert calc('F1 SH F5')==calc('F5')
    assert calc('. F6',desk='0')==calc('F4 F6',desk='4')
    assert calc('.',desk='0')==calc('F4',desk='4')
    for seq,a,b in [(SQUARE+'NUM . ','SH DOWN','F2'),(SQUARE+'NUM . ','ON','F6'),
                    ('SH F5 2 ','SH DOWN','RIGHT'),('SH F5 6 ','SH DOWN','RIGHT')]:
        assert calc(seq+a)==calc(seq+b),(seq,a,b)
    print('PASS 11 key equivalents')

    def moves(path):
        keys='SH F5 '+'RIGHT RIGHT DOWN LEFT LEFT UP '*4
        ticks,h=replay(path,keys)
        assert not h and ticks[1].frame==ticks[-1].frame
        return [x.pixels for x in ticks[2:]]
    pixels=moves(elf)
    assert max(pixels)==min(pixels)==2*76*24+256*13
    print('24 Lab moves, LCD pixels:',sum(moves(baseline)) if baseline else '-',sum(pixels))

    pages=listing(31,'reverse')
    text=b''.join(b'line %03d\n'%n for n in range(60))
    d=Desktop(elf,Volume({b'/':pages},{b'/File000.txt':text}))
    bar(d.c)
    def step(k):return record(d.verify(k))
    root=step('F2')
    step('SH')
    assert step('DOWN')==step('MINUS PLUS') and d.num('fm_sel')==5
    assert step('SH UP')==root
    step('MATH SH DOWN F5')
    assert d.num('fm_sel')==4
    assert step('0')==root
    first=step('ENTER')
    assert d.num('viewer_active')
    step('SH DOWN')
    assert d.num('viewer_top')>1 and step('SH UP')==first
    assert step('F4')==step('F1 9') and step('ON')==root
    assert not d.num('viewer_active')
    step('ON')
    assert d.num('curPage')==0
    step('F5 SH DOWN')
    assert d.num('set_sel')==5
    for key in ('F5','ENTER','F6','ON'):
        step('ENTER')
        assert d.num('clock_edit_mode')
        step(key)
        assert not d.num('clock_edit_mode') and d.num('set_sel')==5
    step('SH UP ON')
    assert d.num('curPage')==0 and d.num('set_sel')==0 and not d.volume.writes
    print('PASS Files, search, viewer, settings and clock; stack',d.stack)

    def python_shift(path,previous=False):
        w=PythonKeys(path,{'/a.py':b''.join(b'x = %d\n'%i for i in range(60))})
        sc=Screen(w)
        def step(k):
            sc.lcd.clear()
            f=w.tick(k)
            assert f==sc.lcd.pixels
            pixels=sc.lcd.area()
            w.u.mem_write(w.c.sym['UIForceRefresh'],b'\1')
            assert f==w.tick('.')==sc.lcd.pixels,(k,'force')
            if not previous:record(f)
            return f,pixels
        if not previous:bar(w.c)
        lib=step('.')[0]
        alt,lib_area=step('SH')
        assert lib!=alt and step('SH')[0]==lib
        source=step('DOWN ENTER')[0]
        _,src_area=step('SH')
        if not previous:
            page=step('DOWN')[0]
            assert page!=source and step('SH UP')[0]==source
            assert step('RIGHT')[0]==page and step('LEFT')[0]==source
            assert step('SH UP')[0]==source
            assert step('ENTER')[0]!=source and not w.started
            assert step('F6')[0]==source
        sc.close()
        w.finish()
        return lib_area,src_area
    now=python_shift(elf)
    assert now==(160+256*15,160)
    print('PASS Python Shift library/source LCD pixels:',python_shift(baseline,True) if baseline else '-',now)

    v=Surface(elf)
    v.settle()
    bar(v.c)
    v.transfers=lcd=LCD(v)
    initial=v.tick('F1 X PLUS 1 DOT '+'2 '*80+' ENTER . . . .')
    for k in ('SH','SH','F1','SH','SH','ON','MATH','ON','PLOT','F2','ON'):
        lcd.clear()
        f=record(v.tick(k))
        if k=='SH':assert 0<lcd.area()<=1200
        assert f==lcd.pixels==v.force(),k
    assert f==initial
    print('PASS 3D long title and partial Shift, stack',v.finish())
    print('PASS frames',total,'labels',len(labels),'digest',digest.hexdigest())


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf',type=Path)
    parser.add_argument('--baseline',type=Path)
    args=parser.parse_args()
    check(args.elf,args.baseline)
