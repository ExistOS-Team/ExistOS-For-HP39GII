"""Trace a curve and transfer only an explicitly copied value into Calc."""
import argparse,hashlib,math
from pathlib import Path
from keypad import run,KEYS
from fatfs import FatFs,snapshot

ROUTES={
  "circle": "SYMB SYMB F5 F2 F5",
  "edge": "SYMB SYMB F5 F2 UP UP UP UP F5",
  "length": "SYMB SYMB F5 F4 F5",
  "area": "SYMB SYMB F5 F4 F4 F5",
  "bound": "SYMB SYMB F5 F3 RIGHT DOWN ENTER LEFT SH RIGHT ENTER F5 F2 F5",
  "pan": "SYMB SYMB F5 UP SH LEFT MINUS PLUS F5 F2 SH RIGHT F5",
  "tangent": "SYMB SYMB F5 F2 DOWN DOWN F4 F5",
  "ellipse": "SYMB SYMB F2 F5 F4 F4 F5",
  "lissa": "SYMB SYMB F2 F2 F5 F2 SH UP UP F5",
  "astroid": "SYMB SYMB SH F2 F5 F4 F4 F5",
  "mesh": "SYMB SYMB F5 SH F5 SH F5 SH F5 F2 UP UP F5",
  "polar": "SYMB SYMB F1 F5 F4 F5",
  "flower": "SYMB SYMB F1 F2 F5 F2 DOWN DOWN DOWN DOWN F5",
  "spiral": "SYMB SYMB F1 F2 F2 F5 F4 F5",
  "limacon": "SYMB SYMB F1 SH F2 F5 F2 F5",
  "neg": "SYMB SYMB F1 NEG 2 F5 F2 UP UP UP UP F5",
  "straight": "SYMB SYMB X ENTER 2 ENTER NEG 3 ENTER 5 ENTER F4 F5",
  "degrees": "SYMB SYMB F1 2 F5 F2 UP UP F5",
  "partial": "SYMB SYMB F3 F5 X ENTER X X2 ENTER 1 ENTER 0 F5 DOWN 2 F5 F2 F5",
  "synth": "SYMB SYMB SIN X RP ENTER COS X RP F5 F4 F4 F5",
  "help": "SYMB SYMB F4 F5 F1 7 F2 F6 F5 F2 F5",
  "replace": "SYMB SYMB F1 7 F2 F5 F5 F2 F5",
  "draft": "2 TIMES X SYMB SYMB SH F3 F5 F2 F5",
  "abortplot": "SYMB SYMB STOP F5 F2 UP UP UP UP F5",
  "abortstats": "SYMB SYMB F5 STOPMEASURE F2 UP UP F5",
  "twice": "SYMB SYMB COS 2 TIMES X RP ENTER SIN 2 TIMES X RP F5 F4 F4 F5",
  "sign": "SYMB SYMB F1 NEG 3 F5 F4 F4 F5",
  "coef": "SYMB SYMB F1 3 F5 F4 F5",
  "limit": "SYMB SYMB F1 1 UP 9 9 9 9 9 9 F5 1 F5 F2 UP UP UP UP F5",
  "hold": "SYMB SYMB F1 2 F5 SH F5 UP SH RIGHT F2 PLUS F5 F2 UP UP F5",
  "vertical": "SYMB SYMB F5 F2 UP UP UP UP F4 F5",
  "bad": "SYMB SYMB F3 F5",
  "badbound": "SYMB SYMB UP UP 9 F5",
  "badexpr": "SYMB SYMB X PLUS ENTER X F5",
  "interrupted": "SYMB SYMB STOP",
  "long": "SYMB SYMB COS 2 0 TIMES X RP ENTER SIN 1 9 TIMES X RP F5 SH F5 F2 RIGHT F5",
  "plotring": "SYMB SYMB F5 PLOT PLOT SYMB SYMB F1 F5 F4 F5"
}
pi=math.pi
expect={
    'circle':(-1,0),'edge':(1,0),'length':2*pi,'area':pi,'bound':(-1,0),
    'pan':(-math.cos(pi/16),-math.sin(pi/16)),'tangent':(0,-1),
    'ellipse':6*pi,'lissa':(-1,0),'astroid':3*pi/8,'mesh':(0,1),
    'polar':8,'flower':(1,0),'spiral':pi*math.sqrt(1+4*pi*pi)+.5*math.asinh(2*pi),
    'limacon':(-1,0),'neg':(-2,0),'straight':8,'degrees':(0,2),'partial':(1.5,2.25),
    'synth':-pi,'help':(-7,0),'replace':(-1,0),'draft':(2*pi,0),
    'abortplot':(1,0),'abortstats':(0,1),'twice':2*pi,'sign':9*pi,'coef':6*pi,
    'limit':(1,0),'hold':(0,2),'vertical':(1,0),
    'bad':None,'badbound':None,'badexpr':None,'interrupted':None,
    'long':(math.cos(20*pi*129/128),math.sin(19*pi*129/128)),
    'plotring':8
}
def check(elf,capture=None,allow=None):
    assert ROUTES.keys()==expect.keys()
    observed={}
    for name,keys in ROUTES.items():
        if allow and name not in allow:continue
        settings=name=='degrees'
        initial={'/existos_config.json':b'{"language":0,"calc_deg":true,"calc_approx":false,"calc_digits":12}'} if settings else {}
        vol=FatFs(initial.copy());frames=[]
        def watch(c,k,fb):
            if k is not None:
                raw=bytes(c.u.mem_read(fb,128*127))
                if capture:capture(name,len(frames),k,raw)
                frames.append(hashlib.sha256(raw).hexdigest())
        def press(k):
            tick=(1+len(frames))*35
            if k in ('STOP','STOPMEASURE'):
                return KEYS['F4' if k=='STOPMEASURE' else 'F5']|0x10000,tick,KEYS['ON']
            return ((KEYS[k]|0x10000) if k!='.' else None),tick,None
        sequence=keys+(' APPS ON SH RP ENTER . . HOME' if name=='draft' else ' APPS SH RP ENTER . . HOME')
        print('BEGIN',name,flush=True)
        run(elf,vol,sequence,desk=False,settings=settings,observe=watch,
            physical=press if 'STOP' in keys else None)
        target=expect[name];b=vol.files.get('/calc_history.txt',b'')
        if target is None:
            assert vol.files==initial and not vol.writes,(name,vol.files)
        else:
            assert b.count(b'E\t')==1 and b.endswith(b'\n') and vol.writes==1,(name,b)
            row=b.split(b'E\t')[1].split(b'\n')[0].decode().split('\t')
            assert len(row)==2,(name,b)
            text,actual=row
            expected=snapshot(1,f'E\t{text}\t{actual}\n'.encode())
            assert vol.files==dict(initial,**{'/calc_history.txt':expected})
            if isinstance(target,tuple):
                for part,tolerance in [(text,2.e-12),(actual,2.e-7)]:
                    assert part[0]=='[' and part[-1]==']' and part.count(',')==1,(name,b)
                    x,y=map(float,part[1:-1].split(','))
                    assert abs(x-target[0])<tolerance and abs(y-target[1])<tolerance,(name,b,target)
            else:
                assert abs(float(text)-target)<abs(target)*2.e-6,(name,b,target)
                assert abs(float(actual)-float(text))<abs(target)*1.e-10,(name,b)
        print('PASS',name,len(frames),b[25:],flush=True)
        observed[name]=dict(history=b.hex(),screens=frames)
    return observed
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('elf',type=Path);p.add_argument('tags',nargs='*')
    q=p.parse_args();check(q.elf,allow=q.tags)

