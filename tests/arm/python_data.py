"""HOME -> 2 -> F5 -> F4: typed Python data, not print scraping or slot I/O.
Run --baseline path/to/opt17/sys.elf for same-toolchain %g comparisons.
"""
import argparse
import hashlib
import sys, math, struct, random
from pathlib import Path
from unicorn import UC_HOOK_CODE, UC_HOOK_BLOCK
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_PC
from python_app import PythonKeys
from python_input import Prompt
from python_flow import Meter, repaint

from calc import Calc,TEXT,RESULT


def cases():
    rng=random.Random(39)
    basic=[0.,-0.,1.,-7.,2.5,1.25,1.75,9.995,999.5,0.00009995,0.0001,1e-5,1/7,-1/9,math.pi,math.e,2.0**53-1,-2.0**53]
    typical=[(x,d) for d in (1,2,7,9,11,13,17) for a in basic for x in (a,math.nextafter(a,math.inf),math.nextafter(a,-math.inf))]
    wide=[(math.ldexp(rng.uniform(-1,1),rng.randint(-1073,1023)),rng.randint(1,17)) for _ in range(100)]
    wide.extend((v,d) for v in [math.ulp(0.),sys.float_info.min,sys.float_info.max] for d in (1,7,13,17))
    return typical,wide
def fmt(path,legacy):
    c=Calc(path)
    work=0
    def count(*args):
        nonlocal work
        work+=1
    c.u.hook_add(UC_HOOK_BLOCK,count)
    c.u.ctl_flush_tb()
    c.u.mem_write(TEXT,b'%.*g\0')
    out=[]
    for group in cases():
        work=0
        diff=[]
        for x,d in group:
            data=struct.pack('<d',x)
            if legacy:
                c.call(c.sym['snprintf'],RESULT,32,TEXT,d,stack=data)
            else:
                c.call(c.sym['_ZN12calc_decimal6formatERA32_cdi'],RESULT,0,*struct.unpack('<II',data),stack=struct.pack('<I',d))
            value=bytes(c.u.mem_read(RESULT,32)).split(b'\0',1)[0].decode()
            expected=format(x,f'.{d}g')
            if value!=expected:diff.append((x,d,value,expected))
        assert not diff, diff[:3]
        out.append((len(group),work))
    c.shutdown()
    return out

bad=b'''cases = [
 ([],), ([0]*25,), ([1,2],[3]), ("123",),
 ([True],), (["1"],), ([None],), ([float("nan")],),
 ([float("inf")],), ([2**53],), ([-2**53-1],),
 ((k for k in range(3)),), ([[0]],), (), ([1],[1],[1])]
for args in cases:
 try:
  show_data(*args)
  print("BAD")
 except ValueError:
  print("range")
 except TypeError:
  print("type")
 except OverflowError:
  print("integer")
print("done")'''


class Reports:
    """Read the real rendered report, and check that it is not a Calc slot."""
    def __init__(self,w):
        self.rows=[]
        self.alloc=[]
        self.w=w
        # The optional residuals cache is the last argument. Preserve the
        # pre-cache ABI when this suite is used for a two-image comparison.
        name='_ZN10stats_view4drawEP10UI_DisplayRK9CalcStats9StatsPagejiRNS_5TraceE'
        a=w.c.sym[name+'Pc' if name+'Pc' in w.c.sym else name]&~1
        w.u.hook_add(UC_HOOK_CODE,self.inspect,begin=a,end=a)
        a=w.c.sym['_malloc_r']&~1
        w.u.hook_add(UC_HOOK_CODE,self.allocate,begin=a,end=a)
        w.u.ctl_flush_tb()

    def inspect(self,u,pc,size,data):
        assert not self.w.worker and not self.w.disk.handles
        assert self.w.c.read32(u.reg_read(UC_ARM_REG_SP))==0
        report,page,point=[u.reg_read(UC_ARM_REG_R0+i) for i in (1,2,3)]
        raw=bytes(u.mem_read(report,544))
        self.rows.append((page,point,raw))

    def allocate(self,u,pc,size,data):
        self.alloc.append(u.reg_read(UC_ARM_REG_R0+1))

    def verify(self,page,x,y=None):
        mode,cursor,raw=self.rows[-1]
        assert mode==page and cursor<len(x)
        values=struct.unpack_from('<13d2B',raw)
        assert values[-2:]==(len(x),int(y is not None))
        pairs=struct.unpack_from('<48d',raw,160)
        assert pairs[:2*len(x):2]==tuple(x)
        if y is not None:
            assert pairs[1:2*len(x):2]==tuple(y)
        return values


def stops(path):
    # Refuse the data allocation alone. The VM can report MemoryError,
    # then return to a clean, runnable preview and release its arena.
    w=PythonKeys(path,{'/oom.py':b'show_data([1,2,3])'})
    w.tick('DOWN F5')
    seen=Reports(w)
    failed=[]
    def fail(u,pc,size,data):
        if u.reg_read(UC_ARM_REG_R0+1)==576:
            failed.append(True)
            u.reg_write(UC_ARM_REG_R0,0)
            u.reg_write(UC_ARM_REG_PC,u.reg_read(UC_ARM_REG_LR))
    a=w.c.sym['_malloc_r']&~1
    hook=w.u.hook_add(UC_HOOK_CODE,fail,begin=a,end=a)
    w.u.ctl_flush_tb()
    assert b'MemoryError' in w.execute() and failed
    w.u.hook_del(hook)
    w.u.ctl_flush_tb()
    assert w.tick('F4')==w.tick('F6 MATH') and not seen.rows
    w.tick('F6 F5')
    assert not w.execute()
    w.tick('F4')
    seen.verify(1,[1,2,3])
    w.finish()
    w=PythonKeys(path,{'/wait.py':b'show_data([1,2])\nwhile True: pass'})
    seen=Reports(w)
    w.tick('DOWN F5')
    for action in ('deadline','ON','HOME'):
        assert b'Execution stopped' in w.execute(action)
        if action!='HOME':
            assert w.tick('F4')==w.tick('F6 MATH') and not seen.rows
            w.tick('F6 F5')
    w.finish()


def check(path):
    stops(path)
    frames,stacks=[],[]
    script=Path(__file__).resolve().parents[2].joinpath('examples/python/fit.py').read_bytes()
    w=PythonKeys(path,{'/fit.py':script})
    seen=Reports(w)
    w.tick('F5')
    assert b'F4 Data' in w.execute()
    frames.append(repaint(w,'F4'))
    seen.verify(4,[1,2,3],[5,7,9])
    w.tick('F6 F6 F6 DOWN ENTER')
    # Rerunning the Data page must use this preview, not reread the file.
    w.disk.files['/fit.py']=b"print('wrong version')"
    w.tick('F5')
    assert b'Expect y = 2x + 3' in w.execute()
    result=w.frames[-1]
    seen.alloc.clear()
    for key in 'F4 RIGHT F3 F1 F1 F2 F2 NUM F4 DOWN UP LEFT RIGHT'.split():
        frames.append(repaint(w,key))
    assert not seen.alloc,seen.alloc
    assert seen.verify(4,[1,2,3,4,5],[5,7,9,11,13])[10:13]==(2.,3.,1.)
    assert {s[0] for s in seen.rows}==set(range(1,7))
    assert w.tick('F6')==result
    assert w.tick('F4')==frames[-1]
    w.tick('F5')
    assert b'Expect y = 2x + 3' in w.execute()
    assert w.tick('F4')==frames[-1]
    stacks.append(w.finish())

    w=PythonKeys(path,{'/one.py':b'''from gc import collect
x=[1,2,3,4]
show_data(x)
x[0]=7
del x
collect()
'''})
    w.tick('DOWN F5')
    assert not w.execute()
    seen=Reports(w)
    frames.append(repaint(w,'F4'))
    assert seen.verify(1,[1,2,3,4])[0]==2.5
    frames.append(repaint(w,'F2'))
    seen.verify(5,[1,2,3,4])
    assert w.tick('F3 F4')==frames[-1]
    assert w.tick('NUM')==frames[-2]
    stacks.append(w.finish())

    w=PythonKeys(path,{'/v.py':b'show_data([2],[3])\nshow_data((-2**53+1,2**53-1))\n'+bad})
    seen=Reports(w)
    w.tick('DOWN F5')
    msg=w.execute()
    assert msg.splitlines()==[b'range']*3+[b'type']*4+[b'range']*2+[b'integer']*2+[b'type']*4+[b'done'],msg
    frames.append(repaint(w,'F4'))
    seen.verify(1,[-2**53+1,2**53-1])
    stacks.append(w.finish())

    w=PythonKeys(path,{'/many.py':b'''x=[i/8 for i in range(24)]
for i in range(12):
    show_data(x,[2*t+i for t in x])
'''})
    seen=Reports(w)
    w.tick('DOWN F5')
    assert not w.execute()
    data_alloc=[size for size in seen.alloc if 544<=size<=584]
    assert len(data_alloc)==1,data_alloc
    seen.alloc.clear()
    frames.append(repaint(w,'F4'))
    assert seen.verify(4,[i/8 for i in range(24)],[i/4+11 for i in range(24)])[10:13]==(2.,11.,1.)
    partial=full=0
    for key in ['RIGHT']*24+['LEFT']*24:
        m=Meter(w)
        frame=w.tick(key)
        partial+=m.get()[0]
        w.u.mem_write(w.c.sym['UIForceRefresh'],b'\1')
        m=Meter(w)
        assert w.tick('.')==frame
        full+=m.get()[0]
        frames.append(frame)
    assert not seen.alloc and partial*2<full
    stacks.append(w.finish())

    # Success, then no publication, then an uncaught exception and ON
    # after publication. No stale Data softkey or result survives.
    w=Prompt(path,b'''k=int(input("k? "))
if k:
 show_data([1],[k])
if k==2: print(1/0)
if k==3: input("stop")
print("done")''')
    seen=Reports(w)
    w.tick('DOWN F5')
    assert b'done' in w.interact(['1 ENTER'])
    frames.append(w.tick('F4'))
    seen.verify(4,[1],[1])
    t=len(seen.rows)
    for commands,expected in [(['0 ENTER'],b'done'),(['2 ENTER'],b'ZeroDivisionError'),
                              (['3 ENTER','ON'],b'Execution stopped')]:
        w.tick('F5')
        assert expected in w.interact(commands)
        help_screen=w.tick('F4')
        assert help_screen==w.tick('F6 VIEWS') and len(seen.rows)==t
        w.tick('F6')
    w.tick('F5')
    assert b'done' in w.interact(['1 ENTER'])
    w.tick('F4')
    seen.verify(4,[1],[1])
    stacks.append(w.finish('APPS'))
    assert w.events==['launchCalc']
    print('one snapshot allocation',data_alloc,'48 partial/full blocks',partial,full)
    print('PASS Python data',len(frames),'frames',hashlib.sha256(b''.join(frames)).hexdigest()[:16],
          'UI/worker stack',*map(max,zip(*stacks)))


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf')
    p.add_argument('--baseline')
    args=p.parse_args()
    if args.baseline:
        print('legacy decimal [ordinary/edge, wide]',fmt(args.baseline,True))
    print('stats decimal [ordinary/edge, wide]',fmt(args.elf,False))
    check(args.elf)
