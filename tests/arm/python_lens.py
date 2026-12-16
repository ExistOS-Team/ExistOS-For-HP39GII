"""Code lens on the ARM editor. Actions never touch the stored script.

python3 -B tests/arm/python_lens.py build/System/sys.elf
Use the real 4bpp graphics, VM, editor and keyboard loop. Hardware timing,
files, task switches and display transfers use the ordinary ARM fixtures.
"""
import argparse,hashlib
from pathlib import Path
from python_app import PythonKeys,KEYS
from python_flow import Meter
KEYS.update(ALPHA=56,LOG=36,VARS=24,ABC=26,XY=49,COMMA=48)

def check(path,capture=None):
    out={};peaks=[0,0]
    def cycle(name,files,flow):
        w=PythonKeys(path,files)
        frames={}
        def step(k,save=None,full=True):
            frame=w.tick(k)
            if full:
                w.u.mem_write(w.c.sym['UIForceRefresh'],b'\1')
                match=w.tick('.')
                assert frame==match,(name,k,len(frames),save)
            if save and capture:capture(name,save,frame)
            frames[f'{len(frames):04}:{k}']=hashlib.sha256(frame).hexdigest()
            return frame
        result=flow(w,step)
        assert w.disk.files==files and not w.disk.writes
        peaks[:]=map(max,peaks,w.finish())
        print('PASS',name,len(frames),result,flush=True)
        out[name]=dict(frames=frames,result=result)

    for i in range(5):
        def starter(w,step):
            step('SYMB')
            step('SH F4'+' DOWN'*i,'menu')
            assert not w.started
            initial=step('F5','draft')
            assert not w.started
            step('SH F4 F5','kept')
            assert initial==step('F6')
            w.tick('F5');result=w.execute()
            print('VM',i,result,flush=True)
            if i==3:
                assert list(map(int,result.split()))==[2,3,5,7,11,13,17,19,23,29,31,37,41,43,47]
            elif i==2:assert abs(float(result)-2**.5)<=.00001
            else:assert result==[b'210',b'F4 Data, F3 Fit',None,None,b'F4 Data: 24 points'][i]
            step('.','result')
            if i in (1,4):
                step('F4','data')
                if i==1:step('F3','fit')
                step('F6')
            assert step('F1')==initial
            step('F6','drop')
            step('F5')
            return result.hex()
        cycle('starter'+str(i+1),{},starter)

    def brackets(w,step):
        original=step('DOWN ENTER')
        step('F1 NUM','gutter')
        a=step('RIGHT '*5,'highlight')
        b=step('PLOT','mate')
        assert a!=b and step('PLOT')==a
        # Vertical drift from a comma, changing the active line, scrolling
        # with a pair still on screen, moving in/out of quotes and comments.
        for key in ('RIGHT '*26+'DOWN '*19+'UP '*19+'SH RIGHT LEFT PLOT '
                    'NUM NUM RIGHT RIGHT SH DOWN SH UP').split():
            step(key)
        step('SH NUM','goto')
        for key in '9 9 9 9 9 ENTER BS BS BS 3 ON'.split():step(key)
        step('SH NUM 1 2','select')
        step('ENTER','line12')
        for key in 'F3 LEFT F6 SH NUM UP LEFT DOWN RIGHT F1 F2 ENTER F6'.split():result=step(key)
        assert result==original
        return None
    src=(b'print([\r\n    "(ignored)", # ] )\r\n'+b'    (2+3),\r\n'*18+b'])\r\n')
    cycle('pairs',{'/a.py':src},brackets)

    def large(w,step):
        source=step('DOWN ENTER')
        step('F1 SH NUM 1 0 2 5','last')
        step('F5','line')
        step('SH NUM 1 0 2 6 ENTER','invalid')
        step('ON')
        for k in 'UP UP UP DOWN NUM NUM SH UP PLOT F6'.split():result=step(k)
        assert result==source and not w.started
        return None
    cycle('empty1025',{'/a.py':b'\n'*1024},large)

    def edge(w,step):
        source=step('DOWN ENTER')
        step('F1 NUM')
        for key in ('SH RIGHT PLOT PLOT SH LEFT PLOT SH RIGHT LEFT LEFT '
                    'NUM NUM SH LEFT '+'RIGHT '*62+'LEFT '*52+
                    'SH RIGHT BS 1 RP BS BS 1 2 BS').split():step(key)
        step('F6')
        assert step('F5')==source
        return None
    cycle('margin',{'/a.py':b'('+b'x'*1022+b')'},edge)

    def active(w,step):
        step('SYMB NUM F4 ENTER','caret')
        for key in ('LP 3 PLUS 4 RP TIMES LP 7 PLUS 1 RP LEFT PLOT PLOT SH LEFT '
                    'RIGHT RIGHT RIGHT RIGHT PLOT PLOT NUM NUM LEFT RIGHT SH RIGHT').split():
            step(key)
        w.tick('F5')
        result=w.execute();assert result==b'56',result
        step('F1 F6 F5')
        return result.hex()
    cycle('edit',{},active)

    def error(w,step):
        source=step('DOWN ENTER')
        step('F1 NUM')
        w.tick('F5')
        assert b'ZeroDivisionError' in w.execute()
        step('F1','fix')
        # VM locates the failing line. Fix the divisor in RAM, run again.
        step('SH RIGHT LEFT BS 2','corrected')
        w.tick('F5')
        result=w.execute();assert result==b'1.0',result
        step('F1 F6')
        assert source==step('F5')
        return result.hex()
    cycle('correct',{'/a.py':b'# comment\nprint(2/0)\n'},error)
    print('PEAK',*peaks,'groups',len(out),'checks',sum(len(p['frames']) for p in out.values()),flush=True)
    return out

def cost(path,full):
    w=PythonKeys(path,{})
    w.tick('SYMB NUM F4 ENTER')
    keys=('1 PLUS 2 TIMES 3 MINUS 2 PLUS 1 XY 2 '+'PLUS 1 '*15+
          'LEFT '*8+'RIGHT '*8+'BS '*14+'3').split()
    m=Meter(w);frames=[]
    for k in keys:
        if full:w.u.mem_write(w.c.sym['UIForceRefresh'],b'\1')
        frames.append(w.tick(k))
    meter=m.get()
    w.tick('F6 F5');w.finish()
    return meter,frames

def paired(path):
    full,before=cost(path,True);part,after=cost(path,False)
    assert before==after
    assert full[2]==len(after)*256*127 and part[2]<full[2] and part[0]<full[0],(part,full)
    print('PAIRED',len(after),full,part,flush=True)
    return dict(full=full,part=part,count=len(after),frames=hashlib.sha256(b''.join(after)).hexdigest())
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('elf',type=Path)
    q=p.parse_args();check(q.elf);paired(q.elf)
