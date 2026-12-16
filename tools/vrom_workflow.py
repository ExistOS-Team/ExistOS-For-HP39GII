"""Cold and repeat ARM paths. Page request estimates, not hardware timings.

Install hooks after CAS initialization for standalone jobs. Desktop groups
include launch (after mock platform setup), keys, worker & persistence. Start
an empty model for every arithmetic row and each independent desktop run.
"""
from pathlib import Path
import argparse
import contextlib
import hashlib
import io
import json
import math
import re
import statistics
from unicorn import UC_HOOK_BLOCK, UC_HOOK_MEM_READ

from vrom import Pager, JOBS, ALGEBRA, SUPPLEMENT, PRACTICE
from numeric import begin, take
from calc import Calc
from fatfs import FatFs
from keypad import run
from dec_sum import KEYS_LN
from fd import DEC
from python_app import PythonKeys
from surface import Surface

# Not selected by execution traces; leave this whole panel out of training.
UNSEEN = [
    ('(7/31+11/29)/(5/13)', False),
    ('sqrt(72)+3*sqrt(8)', False),
    ('(2^80+1)/(2^40+1)', False),
    ('(sin(pi/3)+cos(pi/6))^2', False),
    ('sum(k^4,k,1,30)', False),
    ('factor(x^3-x^2-4*x+4)', False),
    ('expand((3*x-y)^4)', False),
    ('diff(x^3*ln(x),x)', False),
    ('int(1/(x^2+4),x)', False),
    ('limit((1-cos(3*x))/x^2,x,0)', False),
    ('solve(2*x^2-5*x-3,x)', False),
    ('det([[1,0,2],[3,2,1],[0,2,3]])', False),
    ('inv([[3,5],[2,4]])', False),
    ('rref([[2,3,1],[4,0,-1]])', False),
    ('rref([[sqrt(2),sqrt(3),1],[3,4,5]])', True),
    ('sin(0.7)+cos(0.3)', True),
    ('ln(2.01)/ln(1.01)', True),
    ('sum(ln(x),x,1,5000)', True),
    ('sum(ln(x)/x,x,1,100)', True),
    ('sum(sqrt(x),x,1,256)', True)]
DIAGNOSTIC = [
    (JOBS[8], False), (JOBS[4], False), (JOBS[4], True),
    ('rref([[sqrt(3),sqrt(2),1],[1,2,3]])', True),
    ('gcd(2^1024-1,2^768-1)', False), ('sum(x,x,-8,-3)', False),
    ('binomial(600,300)', False), ('isprime(2147483647)', False),
    ('rref([[2,0,2],[0,sqrt(5),3],[sqrt(2),sqrt(3),1]])', True),
    ('x+x', False)]
assert set(x for x,_ in UNSEEN).isdisjoint(JOBS+ALGEBRA+SUPPLEMENT+PRACTICE)


class Counter(Pager):
    def __init__(self, calc):
        super().__init__()
        self.blocks = 0
        for mode, cb in [(UC_HOOK_BLOCK,self.block), (UC_HOOK_MEM_READ,self.read)]:
            calc.u.hook_add(mode, cb, begin=0x100000, end=0x4fffff)
        calc.u.ctl_flush_tb()

    def block(self, u, addr, size, data):
        self.blocks += 1
        self.span(u, addr, size, data)

    def marker(self):
        return self.reads, self.faults, self.blocks

    def since(self, t):
        return tuple(a-b for a, b in zip(self.marker(), t))


def calc_case(path, expr, dec):
    c = Calc(path)
    meter = Counter(c)
    def eval_once():
        start = meter.marker()
        begin(c, expr, dec, False)
        c.worker()
        result = take(c)
        return result, meter.since(start)
    r0, a = eval_once()
    r1, b = eval_once()
    assert r0 == r1, (expr,r0,r1)
    used = len(c.u.mem_read(c.stack,28672).lstrip(b'\xa5'))
    assert 0 < used < 28672-512
    return dict(result=r0,first=a,repeat=b,stack=used)


def desktop(path, keys):
    digest = hashlib.sha256()
    meter = None
    intervals = []
    def observe(c, key, fb):
        nonlocal meter
        if key is None:
            meter = Counter(c)
        else:
            digest.update(bytes(c.u.mem_read(fb,128*127)))
            intervals.append((key,meter.marker()))
    output = io.StringIO()
    volume = FatFs()
    with contextlib.redirect_stdout(output):
        run(path,volume,keys+' HOME',settings=True,observe=observe)
    for name, data in sorted(volume.files.items()):
        digest.update(name.encode()+data)
    found = re.search(r'UI/worker (\d+) (\d+)',output.getvalue())
    assert found and len(intervals)==len(keys.split())
    return dict(result=digest.hexdigest(),total=meter.marker(),keys=intervals,
                stacks=[int(x) for x in found.groups()])


def python_editor(path):
    w = PythonKeys(path,{'/a.py':b'1\n'*500+b'print(1)\n'})
    meter = Counter(w.c)
    digest = hashlib.sha256()
    def interaction(seq):
        start = meter.marker()
        for key in seq.split():
            digest.update(w.tick(key))
        return meter.since(start)
    enter = interaction('DOWN ENTER F1 SH DOWN')
    move = 'UP '*10+'DOWN '*10
    first = interaction(move)
    repeat = interaction(move)
    w.tick('F5')
    assert w.execute()==b'1'
    return dict(result=digest.hexdigest(), first=first, repeat=repeat, open=enter,
                total=meter.marker(), stacks=w.finish())


def surface(path):
    s = Surface(path, direct=True)
    meter = Counter(s.c)
    initial = s.settle()
    digest = hashlib.sha256(initial)
    opened = meter.marker()
    def rotate():
        start=meter.marker()
        for key in ('RIGHT', 'LEFT'):
            digest.update(s.tick(key))
        assert s.image() == initial
        return meter.since(start)
    first = rotate()
    repeat = rotate()
    return dict(result=digest.hexdigest(), first=first, repeat=repeat, open=opened,
                total=meter.marker(), stack=s.finish())


def collect(path):
    out = {}
    for name, jobs in [('unseen',UNSEEN),('diagnostic',DIAGNOSTIC)]:
        rows = {}
        for expr, mode in jobs:
            label = ('DEC ' if mode else 'EXACT ')+expr
            row = calc_case(path, expr, mode)
            assert name!='unseen' or row['result'][0]==0, (label,row)
            print(name, label, row['first'], row['repeat'], flush=True)
            rows[label]=row
        out[name]=rows
    calc_keys={
        'fractions': '1 SLASH 3 ENTER . . F3 F3 TIMES 3 ENTER . .',
        'history': ' '.join(str(i)+' PLUS 1 ENTER . .' for i in range(1,8))+' '+'UP '*5+'DOWN '*5,
        'sum': DEC + KEYS_LN + '. .',
        '2d': 'SYMB ENTER ENTER DOWN X X2 ENTER . . PLOT . . '+'RIGHT '*4+'LEFT '*4+'NUM DOWN UP',
    }
    ui={name:desktop(path,keys) for name,keys in calc_keys.items()}
    ui['3d']=surface(path)
    ui['python']=python_editor(path)
    out['ui']=ui
    return out


def summary(data):
    a,b=data
    for group,rows in a.items():
        assert set(rows)==set(b[group])
        for label,first in rows.items():
            second=b[group][label]
            assert first['result']==second['result'],(label,first['result'],second['result'])
        def fmt(x):
            return (sum(x),round(statistics.mean(x),2),statistics.median(x),sorted(x)[math.ceil(len(x)*.95)-1],max(x))
        for key in (('total',) if group=='ui' else ('first','repeat')):
            for k,unit in enumerate(('reads','faults','blocks')):
                pairs = [(row[key][k],b[group][name][key][k],name) for name,row in rows.items()]
                print(group,key,unit,'sum/mean/median/p95/max',fmt([x for x,y,n in pairs]),'->',fmt([y for x,y,n in pairs]))
                if k==0:
                    print('regressions',sorted((y-x,x,y,n) for x,y,n in pairs if y>x))
                    print('highest cost',max((y,x,n) for x,y,n in pairs))
        if group=='ui':
            for name,row in rows.items():
                other=b[group][name]
                print(name,row['total'],'->',other['total'],'stack',row.get('stacks',row.get('stack')),other.get('stacks',other.get('stack')))
        else:print(group,'max worker stacks',max(v['stack'] for v in rows.values()),max(v['stack'] for v in b[group].values()))
        print('PASS same outputs, mode and frame digests',group,len(rows))


if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('control',type=Path)
    ap.add_argument('candidate',type=Path)
    ap.add_argument('--save',type=Path)
    options=ap.parse_args()
    data=[collect(p) for p in (options.control,options.candidate)]
    if options.save:
        options.save.write_text(json.dumps(data,indent=2))
    summary(data)
