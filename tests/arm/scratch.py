"""ARM926 HOME -> 2 -> RAM draft. VM and 4bpp are real; no real clock, RTOS, USB or NAND.
--baseline is the previous same-compiler ELF for the unmodified preview/run control.
The optional editor has no previous version: compare normal and forced full draws.
"""
import argparse
import hashlib
from collections import deque
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_LR, UC_ARM_REG_PC
from python_input import KEYS, Prompt
from python_app import PythonKeys
from python_flow import Meter, repaint
KEYS.update(LOG=36, XY=49, ABC=26)


def run(w, keys, expected):
    w.tick(keys)
    output=w.execute()
    assert output == expected, (keys,output)


def control(path):
    w=PythonKeys(path,{'/a.py':b'print(1)\r\n'})
    m=Meter(w)
    preview=w.tick('DOWN ENTER')
    run(w,'F5',b'1')
    result=w.frames[-1]
    back=w.tick('F1')
    cost=m.get()[0]
    assert back==preview
    w.finish()
    return cost,preview[:128*112]+result


def fast(path,force):
    # A real template, edit inside the parentheses, pan and shorten the
    # active row; compare the same keys, not an idealised glyph micro-loop.
    w=PythonKeys(path,{})
    w.tick('SYMB F4 ENTER')
    keys=('1 PLUS 2 TIMES 3 MINUS 2 PLUS 1 XY 2 '+
          'PLUS 1 '*16+'LEFT '*6+'RIGHT '*6+'BS '*12+'3').split()
    m=Meter(w)
    frames=[]
    for key in keys:
        if force: w.u.mem_write(w.c.sym['UIForceRefresh'],b'\1')
        frames.append(w.tick(key))
    cost=m.get()
    w.tick('F6 F5')
    w.finish()
    return cost,frames


def check(path):
    frames,stacks=[],[]
    def close(w):
        assert not w.disk.writes
        stacks.append(w.finish())
        frames.extend(w.frames)
    w=PythonKeys(path,{})
    home=w.tick('.')
    empty=w.tick('SYMB')
    assert empty!=home and w.tick('VIEWS')!=empty and w.tick('ON')==empty
    assert w.tick('F6')==home and w.tick('SH F1')==empty
    w.tick('F5')
    assert not w.started
    for key in 'F3 LEFT RIGHT F4 RIGHT RIGHT ENTER 3 SH RIGHT ENTER F4 ENTER ALPHA LOG F1 F1'.split():
        repaint(w,key)
    run(w,'F5',b'0\n1\n2')
    run(w,'F5',b'0\n1\n2')
    text=w.tick('F1')
    # A queued F5 cannot wipe a draft before its confirmation was shown.
    fifo=deque()
    def more(u,addr,size,data):
        if u.reg_read(UC_ARM_REG_R0)==0xffffffff and fifo:
            u.reg_write(UC_ARM_REG_R0,KEYS[fifo.popleft()]|0x10000)
    a=w.c.sym['ll_vm_pop_key']&~1
    hook=w.u.hook_add(UC_HOOK_CODE,more,begin=a,end=a)
    w.u.ctl_flush_tb()
    for seq in ('F6 F5','HOME F5','SH BS F5','APPS F5','SH ON F5'):
        first,*rest=seq.split()
        fifo.extend(rest)
        assert w.tick(first)!=text and not fifo and w.tick('F6')==text,seq
    w.u.hook_del(hook)
    w.tick('SH BS F5 F4 ENTER 2 X2')
    run(w,'F5',b'4')
    assert w.tick('F6 F6 F5')==home
    close(w)

    # Exercise every printable glyph in the row fast path. Restore old
    # carets under unchanged characters, cross margins, join two rows.
    w=PythonKeys(path,{'/a.py':bytes(range(32,127))+b'\n'+b'0123456789'*4})
    raw=w.tick('DOWN ENTER')
    w.tick('F1')
    for key in ('RIGHT '*96+'BS '+'LEFT '*96+'F3 UP ENTER SH LEFT BS RIGHT SH RIGHT 7 BS').split():
        repaint(w,key)
    assert w.tick('F6 F5')==raw
    close(w)

    files={'/a.py':b'\xef\xbb\xbfprint(1)\r\n',
           '/b.py':b'print(1)\nprint(2/0)\n',
           '/c.py':b'print(7)\n#'.ljust(1024,b'.'),
           '/d.py':b'print(8)\n#'.ljust(1025,b'.'),
           '/e.py':b'print(9)\n#\xc3\xa9',
           '/f.py':b'print(10)\n#\t',
           '/g.py':b'#\n'*509+b'\n'*6}
    w=PythonKeys(path,files.copy())
    original=w.tick('DOWN ENTER')
    w.tick('F1 SH RIGHT LEFT BS 2')
    run(w,'F5',b'2')
    w.disk.files['/a.py']=b'print(3)\n' # preview remains an immutable snapshot
    run(w,'F5',b'2')
    assert w.tick('F1 F6 F5')==original
    run(w,'F5',b'1')
    first=w.tick('F6 F6 DOWN ENTER')
    w.tick('F1 F5')
    assert b'ZeroDivisionError' in w.execute()
    # Without locating line 2, changing the final digit would edit line 1.
    run(w,'F1 SH RIGHT LEFT BS 4 F5',b'1\n0.5')
    assert w.tick('F6 F6 F5')==first
    w.tick('F5')
    assert b'ZeroDivisionError' in w.execute()
    at_error=w.tick('F1')
    run(w,'SYMB SH RIGHT LEFT BS 1 F5',b'1\n2.0')
    assert w.tick('F1 F6 F5')==at_error
    original=w.tick('F6 DOWN ENTER')
    w.tick('F1 5')
    run(w,'F5',b'7')
    assert w.tick('F1 F6')==original   # refused insertion didn't dirty the copy
    for value in (8,9,10):
        original=w.tick('F6 DOWN ENTER')
        assert w.tick('F1')!=original
        run(w,'F5',str(value).encode())
        assert w.tick('F6')==original
    original=w.tick('F6 DOWN ENTER')
    w.tick('F1')
    for key in ('SH DOWN UP UP UP SH UP '+'DOWN '*15+'SH DOWN BS 3 UP DOWN SH LEFT').split():
        repaint(w,key)
    assert w.tick('F6 F5')==original
    close(w)

    w=PythonKeys(path,{'/dir/a.py':b'print(1)'},'F2 ENTER ENTER')
    raw=w.frames[-1]
    run(w,'F1 SH RIGHT LEFT BS 9 F5',b'9')
    assert w.tick('F1 F6 F5')==raw
    w.tick('F6',exit=True)
    close(w)

    w=Prompt(path,b'print(input("n?"))\n')
    w.tick('DOWN ENTER F1 SH RIGHT F2 F5')
    assert w.interact(['3 2 ENTER'])==b'n?32\n32'
    w.tick('F5')
    assert b'stopped' in w.interact(['ON'])
    w.tick('F5')
    for key in ('HOME', 'APPS', 'SH ON'):
        assert w.interact(['4 2 ' + key], confirm_exit='F6 ENTER') == b'n?42\n42'
        assert not w.events and not w.exited
        if key != 'SH ON': w.tick('F5')
    runkeys='F1 SH BS F5 F4 ENTER 5 F5'
    run(w,runkeys,b'5')
    w.tick('F1 APPS F5',exit=True)
    assert w.events==['launchCalc']
    close(w)

    for key, event in [('HOME', []), ('APPS', ['launchCalc']), ('SH ON', ['performShutdown'])]:
        w=Prompt(path,b'print(input())')
        w.tick('DOWN ENTER F1 SH RIGHT F2 F5')
        assert b'stopped' in w.interact([key], confirm_exit='F5')
        assert w.exited and w.events == event
        close(w)

    w=Prompt(path,b'print(input())')
    w.tick('DOWN ENTER F1 SH RIGHT F2 F5')
    assert b'stopped' in w.interact(['AUTO'])
    assert w.events==['performShutdown']
    close(w)

    w=PythonKeys(path,{'/a.py':b'while True: pass\n'})
    w.tick('DOWN ENTER F1 SH RIGHT F2 F5')
    assert b'stopped' in w.execute('ON')
    w.tick('F5')
    assert b'stopped' in w.execute('HOME F5',exit_after=True)
    close(w)

    finite=b'x=0\nfor i in range(100000): x+=1\nprint(x)\n'
    for answer in ('F6', 'F5'):
        w=PythonKeys(path,{'/a.py':finite})
        w.tick('DOWN ENTER F1 SH RIGHT F2 F5')
        assert w.execute('HOME',exit_after=False) == b'100000'
        # Worker finishes naturally behind the question; neither the
        # decision nor the draft is lost when the result is collected.
        if answer=='F6':
            w.tick('F6 F1 HOME F5',exit=True)
        else:
            w.tick('F5',exit=True)
        close(w)
    w=PythonKeys(path,{'/a.py':finite})
    w.tick('DOWN ENTER F1 SH RIGHT F2 F5')
    assert w.execute('HOME F6') == b'100000'  # Keep during an executing VM
    w.tick('F1 HOME F5',exit=True)
    close(w)

    w=PythonKeys(path,{'/a.py':b'show_data([1,2,3])\n'})
    w.tick('DOWN ENTER F1 SH RIGHT F2 F5')
    assert not w.execute()
    stats=w.tick('F4')
    assert w.tick('HOME F6')==stats
    w.tick('F6 F1 F6 F5')
    close(w)

    w=PythonKeys(path,{})
    sizes=[]
    def refuse(u,pc,size,data):
        n=u.reg_read(UC_ARM_REG_R0)
        if 1024<n<=1200 or n==24576:
            sizes.append(n)
            u.reg_write(UC_ARM_REG_R0,0)
            u.reg_write(UC_ARM_REG_PC,u.reg_read(UC_ARM_REG_LR))
    def fail(keys):
        a=w.c.sym['malloc']&~1
        h=w.u.hook_add(UC_HOOK_CODE,refuse,begin=a,end=a)
        w.u.ctl_flush_tb()
        w.tick(keys)
        w.u.hook_del(h)
        w.u.ctl_flush_tb()
        assert not w.started and w.u.mem_read(w.c.sym['g_cas_stack_busy'],1)==b'\0'
    fail('SYMB')
    assert len(sizes)==1,sizes
    w.tick('SYMB F4 ENTER 1')
    fail('F5')
    assert sizes[1:]==[24576],sizes
    run(w,'F5',b'1')
    w.tick('F6 F6 F5')
    close(w)
    print('draft bytes',sizes[0],'max stack touched UI / worker',*map(max,zip(*stacks)))
    return frames


if __name__=='__main__':
    a=argparse.ArgumentParser()
    a.add_argument('--baseline')
    a.add_argument('elf')
    opt=a.parse_args()
    if opt.baseline:
        before,old=control(opt.baseline)
        after,new=control(opt.elf)
        assert old==new
        print('original preview / run / back',before,'->',after)
    full,oracle=fast(opt.elf,True)
    part,pixels=fast(opt.elf,False)
    assert pixels==oracle and part[2]<len(pixels)*256*12 and full[2]==len(pixels)*256*127
    assert part[0]*3<full[0],(part,full)
    print(len(pixels),'edit keys full -> normal: blocks',full[0],'->',part[0],'LCD',full[2],'->',part[2])
    frames=pixels+check(opt.elf)
    print('PASS RAM draft, immutable source, locate, VM/data, no-write, discard, OOM,',
          len(frames),'frames',hashlib.sha256(b''.join(frames)).hexdigest()[:16])
