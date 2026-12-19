"""Release QA: linked Calc math/storage, desktop, Python and 3D compositor.
PYTHONPATH=build/arm-sim python3 -B tests/arm/phase4.py System/sys.elf
No real panel, scheduler or persistent storage is used.
"""
import argparse
from pathlib import Path
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_PC as PC, UC_ARM_REG_R0 as R0, UC_ARM_REG_LR as LR, UC_ARM_REG_R1 as R1, UC_ARM_REG_R2 as R2
from cas_root_scope import Calc, ev
from fatfs import FatFs, PRIMARY, ALTERNATE, snapshot
from keypad import KEYS, run, TEXT, RETURN, word
from python_app import PythonKeys
from surface import Surface
from draft_motion import Screen
from desktop_panel import Desktop, Volume


def poles(path):
    # No ordinary integral across these real poles. Zero would be a
    # principal value. Test assignment and a fresh worker, not just text.
    disk = FatFs({PRIMARY:snapshot(5,b'q\t19\n')})
    c = Calc(path, volume=disk)
    bad = ('1/x,x,-1,1', '1/x,x,1,-1', '1/(x-1),x,0,2', '1/(2*x+1),x,-2,1',
           '2/x,x,-1,1', 'x^(-1),x,-1,1', '1/x,x,-1/3,1/3', '1/x,x,-pi,pi',
           'tan(x),x,-2,2', 'tan(x),x,0,pi', 'tan(x),x,-pi,pi',
           '1/x,x,-2,1', '1/x,x,-1.,1.', '1/x^3,x,-1,1',
           'cos(x)/x,x,-1,1', 'cos(x)^2/x,x,-1,1', 'sin(x)^2/x^3,x,-1,1',
           'sin(x)^3/x^4,x,-1,1', 'sin(1/x)^2/x,x,-1,1',
           'x/(1+x^2),x,-oo,oo', '1/x,x,-oo,oo', 'x^3/(1+x^4),x,-oo,oo',
           'x/(x^2-1)^2,x,-oo,oo')
    for arg in bad:
        old = ev(c,'43/47')
        result = ev(c,'q:=int('+arg+')')
        assert result == (4,'undef',''), (arg,result)
        assert ev(c,'ans') == old and ev(c,'q')[1] == '19'
    for dec, deg in [(True,False), (False,True)]:
        old = ev(c,'43/47')
        assert ev(c,'q:=int(1/x,x,-1,1)',dec,deg)[0] == 4
        assert ev(c,'ans') == old and ev(c,'q')[1] == '19'
    # As on a successful int(), Giac records assumptions even when empty.
    payload = b'assumptions\t[]\nq\t19\n'
    assert c.shutdown() == payload and disk.writes == 1
    assert disk.files == {PRIMARY:snapshot(5,b'q\t19\n'),ALTERNATE:snapshot(6,payload)}
    fresh = Calc(path,volume=FatFs(disk.files))
    assert ev(fresh,'q')[1] == '19' and fresh.shutdown() is None
    print('PASS',len(bad)+2,'pole refusals including DEC, DEG, q and Ans, old slot and reopen')


def boundary(path):
    checks = {
        'int(sin(x)^2/x,x,-1,1)':'0', 'int(sin(x)^4/x,x,-1,1)':'0',
        'int(sin(2*x)^2/x,x,-1,1)':'0', 'int(sin(x)^5/x^4,x,-1,1)':'0',
        'int(cos(1/x)/x,x,-1,1)':'0', 'int(sqrt(abs(x))/x,x,-1,1)':'0',
        'int(x/(1+x^2)^2,x,-oo,oo)':'0', 'int(x/(1+x^4),x,-oo,oo)':'0',
        'int(1/(1+x^2),x,-oo,oo)':'pi', 'int(sin(x)/x,x,-oo,oo)':'pi',
        'int(x^3,x,-1,1)':'0', 'int(x/(1+x^2),x,-2,2)':'0',
        'int(sin(x)^3/x^2,x,-1,1)':'0', 'int(sin(x)^3/(1+x^2),x,-1,1)':'0',
        'int(tan(x),x,-pi/4,pi/4)':'0', 'int(1/x,x,1,2)':'ln(2)',
        'int((x^2-1)/(x-1),x,0,2)':'4', 'int(sin(3*x),x,0,2*pi)':'0',
        'int(sqrt(1-x^2),x,0,1)':'1/4*pi',
        'texpand(tan(0*x))':'0', 'texpand(tan(-64*x))':'-tan(64*x)',
        'solve(tan(x)*tan(0*x)=1,x)':'[]',
        'solve(tan(-x)*tan(2*x)=-1,x)':'list[-1/6*pi,1/6*pi]',
        'solve(tan(x)*tan(x)=1,x)':'list[-1/4*pi,1/4*pi]',
        'solve(tan(2*x)*tan(4*x)=1,x)':'list[-5/12*pi,-1/12*pi,1/12*pi,5/12*pi]',
        'factor(0)':'0','factor(x^2+1)':'x^2+1',
        'partfrac((x+2)/(x^2-1))':'3/2/(x-1)-1/2/(x+1)',
        'partfrac(1/(x-1)^2)':'1/(x-1)^2',
        'laplace(x^2,x,s)':'2/s^3', "desolve(y'=0,y)":'c_0', "desolve(y'=y,y)":'c_0*exp(x)',
        'det([[1,2],[2,4]])':'0', 'fsolve(1/x,x,-1..1)':'[]',
        'fsolve(1/(x-1/3),x,0..1)':'[]', 'fsolve(tan(x),x,1..2)':'[]',
        'fsolve(x^2+1,x,-1..1)':'[]', 'fsolve((1e-180)*(x-1),x,0..2)':'[1]',
        'fsolve(x-2,x,[0,2])':'[2]'}
    c = Calc(path)
    for expr, want in checks.items():
        got = ev(c,expr)
        assert got[:2] == (0,want), (expr,got)
    assert ev(c,'inv([[1,2],[2,4]])')[0] == 4 and ev(c,'ans')[1] == '[2]'
    eq = 'solve(tan(x)*tan(2*x)=1,x)'
    assert ev(c,eq,False,True)[:2] == (0,'list[-30,30]')
    for setup, want, x in [('assume(x>0)','list[1/6*pi]','x'),('x:=1','list[-1/6*pi,1/6*pi]','1'),
                            ('complex_mode(1)','list[-1/6*pi,1/6*pi]','x')]:
        c = Calc(path)
        assert ev(c,setup)[0] == 0
        assert ev(c,eq)[:2] == (0,want) and ev(c,'x')[1] == x
    assert ev(c,'solve(x^2+1,x)')[:2] == (0,'list[i,-i]')
    print('PASS',len(checks),'exact controls plus singular matrix, DEG, assumptions, binding and complex mode')


def settings(path):
    # Use the linked config writer, not a hand-made legacy JSON fixture.
    primary = '/existos_config.json'
    backup = '/existos_config.bak'
    seed = FatFs()
    run(path,seed,'SH HOME DOWN RIGHT DOWN RIGHT DOWN RIGHT F6 HOME',settings=True)
    assert list(seed.files) == [primary] and not seed.handles
    for cap in (None, 0, 127, len(seed.files[primary])-1, 'failed', 'corrupt'):
        disk = FatFs(seed.files)
        if cap == 'failed':
            disk.fail_save = True
        elif isinstance(cap,int):
            disk.short_write = cap
        run(path,disk,'SH HOME DOWN RIGHT F6 HOME',settings=True)
        assert disk.writes == 1 and not disk.handles and disk.files[primary] == seed.files[primary]
        if cap == 'failed':
            assert backup not in disk.files
        elif cap == 'corrupt':
            disk.files[backup] = b'{not json'
        elif cap is not None:
            assert len(disk.files[backup]) == cap
        else:
            assert b'"generation": 2' in disk.files[backup]
        fresh = FatFs(disk.files)
        run(path,fresh,'1 SLASH 7 ENTER . . HOME',settings=True)
        data = b'E\t1/7\t1/7\t1.42857e-1\n' if cap is None else b'A\t1/7\t1.42857e-1\t1/7\n'
        assert fresh.files['/calc_history.txt'] == snapshot(1,data) and not fresh.handles
        assert fresh.files[primary] == seed.files[primary]
    print('PASS settings commit, 3 short writes, create error, corrupted second slot and 6 fresh reopens')


def pickers(path):
    KEYS['VARS'] = 24
    def visit(seq,desk=False):
        bars, frames = [], []
        def observe(c, key, fb):
            if key is not None:
                # Record the bar belonging to this frame. The desktop
                # may paint Apps again during the final HOME teardown.
                frames.append((bytes(c.u.mem_read(fb,128*127)),len(bars)))
                return
            def bar(u, pc, size, tag):
                p = u.reg_read(R1)
                labels = [bytes(u.mem_read(c.read32(p+4*i),7)).split(b'\0')[0] for i in range(6)]
                bars.append((labels,u.reg_read(R2)))
            addr = (c.sym.get('_ZN10UI_SoftBar5paintEP10UI_DisplayPKPKcibbi') or c.sym['_ZN10UI_SoftBar5paintEP10UI_DisplayPKPKcibb']) & ~1
            c.u.hook_add(UC_HOOK_CODE,bar,begin=addr,end=addr)
        disk = FatFs({PRIMARY:snapshot(1,b'q\t19\n')})
        run(path,disk,seq+' HOME',observe=observe,desk=desk)
        assert not disk.writes and not disk.handles
        raw,n=frames[-1]
        return raw, bars[:n]
    catalog, bars = visit('MATH')
    assert bars[-1][0][-2:] == [b'Insert',b'Back'] and bars[-1][1] == 0xffffffff, bars[-1]
    assert visit('MATH DOWN F5')[0] == visit('MATH DOWN ENTER')[0] != catalog
    v, bars = visit('VARS . .')
    assert bars[-1][0][0] == b'Ins' and bars[-1][0][4] == b'Insert' and bars[-1][1] == 0xffffffff
    assert visit('VARS . . F1')[0] == visit('VARS . . F5')[0] == visit('VARS . . ENTER')[0] != v
    assert visit('1 PLUS MATH ON')[0] == visit('1 PLUS MATH F6')[0] == visit('1 PLUS MATH APPS')[0]
    # KEY_0 must reach the same Keys page as the Lab shortcut.
    assert visit('.',desk='0')[0] == visit('F4',desk='4')[0]
    d = Desktop(path,Volume())
    KEYS['ALPHA'] = 56
    seen = []
    def tool(u,pc,size,tag):
        seen.append((u.reg_read(R1),d.num('shift'),d.num('alpha')))
        u.reg_write(R0,0)
        u.reg_write(PC,u.reg_read(LR))
    pc = d.sym['RunStudyTool'] & ~1
    d.u.hook_add(UC_HOOK_CODE,tool,begin=pc,end=pc)
    d.u.ctl_flush_tb()
    d.tick('ALPHA SH')
    assert d.num('alpha') and d.num('shift')
    if 'RunCalcSlots' in d.sym:
        # R7 deliberately assigns printed Notes (Shift+0) to Files. It
        # must never call Lab Keys, and both modifiers must still clear.
        d.verify('0')
        assert not seen and d.num('curPage')==1 and d.text('fm_path_buf')==b'/'
        assert not d.num('alpha') and not d.num('shift')
        d.verify('HOME')
        d.tick('ALPHA')
        assert d.num('alpha') and not d.num('shift')
    # Keep the original exact Lab Keys/launcher and modifier regression on
    # unshifted 0 in R7, or on the original legacy input when replaying R6.
    d.verify('0')
    assert seen == [(KEYS['0'],0,0)] and not d.num('alpha') and not d.num('shift')
    print('PASS Catalog F5, VARS F1/F5, ENTER, modal ON/F6/APPS and desktop 0')


def wake(path):
    # UI_Resume drains its pre-resume FIFO. Inject the *next* press
    # after that drain, before a single idle frame can be painted.
    count = 0
    for py in (True,False):
        def start():
            if py:
                return PythonKeys(path,{'/a.py':b'x = 5\n'*50})
            app = Surface(path)
            app.settle()
            return app
        a,b = start(),start()
        b.u.mem_write(b.c.sym['g_ui_framebuffer'],bytes(b.u.mem_read(b.fb,128*127)))
        b.fb = b.c.sym['g_ui_framebuffer']
        b.u.mem_write(TEXT,word(b.fb))
        sc = Screen(b)
        keys = ('SH SH DOWN ENTER DOWN SH UP RIGHT LEFT ENTER LEFT RIGHT SH SH F6 ON' if py
                else 'SH SH RIGHT LEFT F5 RIGHT UP F6 PLOT RIGHT DOWN F2 F6 F1 RIGHT LEFT ON MATH ON')
        for key in keys.split():
            expect = a.tick(key)
            u = b.u
            ctx = u.context_save()
            for fn in ('UI_Suspend','UI_Resume'):
                u.reg_write(LR,RETURN)
                u.emu_start(b.c.sym[fn],RETURN)
            u.context_restore(ctx)
            assert b.c.read32(TEXT)==b.fb and bytes(u.mem_read(b.fb,128*127))==b'\xff'*(128*127)
            sc.lcd.clear()
            sc.lcd.pixels[:] = b'\xa5'*(128*127)
            flag = b.c.sym['UIForceRefresh']
            u.mem_write(flag,b'\1')
            got = b.tick(key)
            assert not u.mem_read(flag,1)[0]
            assert got == sc.lcd.pixels == expect and sc.lcd.area() >= 256*127,(py,key,sc.lcd.area())
            count += 1
        sc.close()
        print('PASS same tick',('Python' if py else 'Surface'),len(keys.split()),'stack',a.finish(),b.finish())
    print('PASS',count,'suspend/resume + first key, entire LCD vs uninterrupted reference')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    p.add_argument('groups',nargs='*')
    args = p.parse_args()
    for name in args.groups or ('poles','boundary','settings','pickers','wake'):
        globals()[name](args.elf)
