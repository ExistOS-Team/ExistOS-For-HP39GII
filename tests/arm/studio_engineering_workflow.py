#!/usr/bin/env python3
"""Real key FIFO: Calc lists -> N/D -> specified values -> Calc.
No direct state mutation, CAS, saved user volume or hardware timing."""
import argparse, math, hashlib
from pathlib import Path
from keypad import KEYS,run
from wrap_feedback import volume
from edition import png
from system_analysis_flow import history,numeric,has_close
KEYS.update(COMMA=48)
BASE='SH F5 6 1 '
def vector(*numbers):
    return 'SH 5 '+' COMMA '.join(' '.join(str(n)) for n in numbers)+' SH 6 ENTER . . '
def typed(s):
    return ' '.join('DOT' if c=='.' else 'NEG' if c=='-' else c for c in s)
def query(s):
    return 'SH F4 '+typed(s)+' '
def step1(t):return -math.expm1(-t)
def step2(t):return 1-(1+t)*math.exp(-t)
def db(z):return 20*math.log10(abs(z))
def families():
    return [
        ('last-D-to-step',vector(1,2,1)+BASE+'DOWN SH F4 F5 5 '+query('0.731')+'F5',step2(.731)),
        ('clipboard-N-to-gain',vector(2,1)+'UP SH LP F6 '+BASE+'SH RP F3 '+query('0.73')+'F5',db((2j*.73+1)/(1+1j*.73))),
        ('undo-D',vector(1,2,1)+BASE+'DOWN SH F4 SH BS F5 5 '+query('0.731')+'F5',step1(.731)),
        ('reject-long-list',vector(1,2,3,4,5)+BASE+'DOWN SH F4 F5 5 '+query('0.731')+'F5',step1(.731)),
        ('reject-zero-denominator',vector(0)+BASE+'DOWN SH F4 F5 5 '+query('0.731')+'F5',step1(.731)),
        ('export-row',vector(1,2,1)+BASE+'DOWN SH F4 SH LP APPS SH RP',(1,2,1)),
        ('exact-gain',BASE+'F3 '+query('1.234567')+'F5',db(1/(1+1.234567j))),
        ('exact-phase',BASE+'F5 2 '+query('1.234567')+'F5',-math.degrees(math.atan(1.234567))),
        ('exact-nyquist',BASE+'F5 3 '+query('1.234567')+'F5',((1/(1+1.234567j)).real,(1/(1+1.234567j)).imag)),
        ('exact-root',BASE+'F5 4 '+query('3.14159')+'F5',(-4.14159,0)),
        ('exact-step',BASE+'F5 5 '+query('0.731')+'F5',step1(.731)),
        ('query-last-scalar','2 ENTER . . '+BASE+'F3 SH F4 SH F4 F5',db(1/(1+2j))),
        ('measurement-to-exact-query','SH F5 2 2 ENTER 4 ENTER F5 F5 ENTER . . '+BASE+'F3 SH F4 SH F4 F5',db(1/(1+3j))),
        ('query-clipboard-scalar','2 ENTER . . UP SH LP F6 '+BASE+'F3 SH F4 SH RP F5',db(1/(1+2j))),
        ('preset-undo',BASE+'2 F6 3 MATH F3 SH BS F3 '+query('1')+'F5',db(2/(1+1j))),
        ('complex-root-select',vector(1,0,1)+BASE+'DOWN SH F4 F5 4 '+query('1.75')+'MATH F5',(0,math.sqrt(2.75))),
    ]
def go(elf,lang,keys,*,interpret=False):
    d=volume(lang,bool(lang));rows=[]
    def obs(c,k,fb):
        if k is not None:rows.append((k,bytes(c.u.mem_read(fb,128*127))))
    run(elf,d,keys+' HOME',settings=True,observe=obs)
    assert [x[0] for x in rows]==keys.split()
    return d,rows
def checks(elf,lang,out):
    frames=[]
    for name,keys,want in families():
        d,rows=go(elf,lang,keys+' ENTER . .')
        h=history(d);assert h and h[-1][0]=='E',(name,lang,h)
        expr=h[-1][1];got=numeric(expr)
        assert has_close(got,want),(name,lang,got,want,expr)
        print("PASS",name,lang,expr,h[-1][2],flush=True)
        if name in ('last-D-to-step','clipboard-N-to-gain','exact-nyquist','exact-root','exact-step','complex-root-select'):
            frames.append(rows[-5][1])
    # Exact query cannot paste a bad value over pre-existing Calc input.
    d,rows=go(elf,lang,'7 '+BASE+'F3 '+query('0.00001')+'F5 F6 F6 F6 F6 F6 ENTER . .')
    h=history(d);assert h[-1][:3]==['E','7','7'],(lang,h)
    print('PASS exact out-of-window rejection retained Calc draft',lang,flush=True)
    # Cancelling the query returns to the exact same plotted marker/frame.
    seq=BASE+'F3 RIGHT SH F4 '+typed('1.234567')+' F6'
    _,rows=go(elf,lang,seq)
    i=next(i for i,z in enumerate(rows) if z[0]=='RIGHT')
    assert rows[i][1]==rows[-1][1],(lang,'query cancellation changed plot')
    print('PASS query cancel restored graph/marker frame',lang,hashlib.sha256(rows[-1][1]).hexdigest(),flush=True)
    if out:png(out.with_name(out.name+f'-{lang}.png'),frames,2,2)
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('--out',type=Path);a=p.parse_args()
    for lang in (0,1):checks(a.elf,lang,a.out)
    print('PASS Studio engineering real ARM workflows and exact cancellation')
