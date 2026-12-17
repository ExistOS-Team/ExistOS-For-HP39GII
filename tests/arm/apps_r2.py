"""Normal keypad test of text viewer wrap, scrolling, and Python catalog cap."""
import argparse
import random
from unicorn import UC_HOOK_CODE
from desktop_panel import Desktop, Volume, action_hint_neutral
from python_app import PythonKeys
from python_flow import scripts

def starts(data):
    p=0
    result=[]
    while p<len(data):
        result.append(p)
        width=0
        while p<len(data):
            b=data[p]
            if b in (10,13):
                p+=1
                if b==13 and data[p:p+1]==b'\n':
                    p+=1
                break
            if width==40: break
            p+=1
            width+=1
    return result+[len(data)]

def viewer(elf,data,actions=False):
    volume=Volume({b'/':[(b'a.txt',len(data),False)]},{b'/a.txt':data})
    w=Desktop(elf,volume)
    w.tick('F2')
    ins=[0]
    def count(*_): ins[0]+=1
    handle=w.u.hook_add(UC_HOOK_CODE,count)
    frames=[w.tick('ENTER')]
    open_cost=ins[0]
    w.u.hook_del(handle)
    data=data[:4096]
    expected=starts(data)
    p=w.num('viewer_line_ofs')
    assert w.num('viewer_line_count')==len(expected)-1
    if '_ZL12viewer_marks' in w.sym:
        from bisect import bisect_right
        import struct
        refs=[bisect_right(expected,at)-1 for at in range(0,len(data),128)]
        want=b''.join(struct.pack('<HH',i,expected[i]) for i in refs)
        assert w.u.mem_read(p,len(want))==want
    else:
        assert bytes(w.u.mem_read(p,2*len(expected)))==b''.join(q.to_bytes(2,'little') for q in expected)
    for key in 'DOWN DOWN UP 9 UP 0 F6'.split():
        frame=w.verify(key)
        frames.append(action_hint_neutral(frame,w) if actions and key=="F6" else frame)
    assert not volume.writes and not volume.handles
    return frames,open_cost

def library(elf,num,extra):
    files={'/%02d.py'%i:b'print(1)\n' for i in range(num)}
    if extra: files[extra]=b'1\n'
    w=PythonKeys(elf,files)
    frame=w.tick('F3')
    w.finish()
    return frame[99*128:112*128]

def source(elf,data):
    w=PythonKeys(elf,{'/case.py':data})
    w.tick('DOWN')
    ins=[0]
    def count(*_): ins[0]+=1
    handle=w.u.hook_add(UC_HOOK_CODE,count)
    frames=[w.tick('ENTER')]
    opened=ins[0]
    for key in 'F3 UP UP DOWN F2 DOWN UP'.split():
        frames.append(w.tick(key))
    w.u.hook_del(handle)
    w.finish()
    return frames,(opened,ins[0]-opened)


def main(b,c,actions=False):
    rng=random.Random(81)
    mixed=b''.join(bytes(rng.choice(b'!ab\r\nN\xff') for _ in range(i))+b'\r\n' for i in range(99))
    for label,data in [('plain',b'A'*4096),('40-column', (b'x'*40+b'\r\n')*100),
                       ('mixed',mixed),('delimiter-dense',b'\r\n\r\n\r'*819)]:
        a,x=viewer(b,data,actions)
        d,y=viewer(c,data,actions)
        assert a==d,label
        print(label,x,y,flush=True)
    for i,data in enumerate(scripts()):
        a,x=source(b,data)
        d,y=source(c,data)
        assert a==d,i
        print('source',i,x,y,flush=True)
    for label in ['/'+'x'*61+'.py','/\u00df.py']:
        expected=library(c,23,label)
        assert library(c,24,label)==expected
        assert library(b,24,label)!=expected
        assert library(c,24,'/extra.py')!=expected
    print('PASS long/non-ASCII skip at exact Python catalog capacity')

if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('base')
    p.add_argument('new')
    p.add_argument("--actions",action="store_true")
    a=p.parse_args()
    main(a.base,a.new,a.actions)
