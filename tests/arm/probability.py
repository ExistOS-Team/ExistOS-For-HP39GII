"""Six laws via the ARM UI, compared to independent closed-form values."""
from pathlib import Path
import argparse,hashlib,math,statistics
from fatfs import FatFs
from keypad import KEYS,run
left='';right='F2 ';between='F2 '*2;inv='F2 '*3;pdf='LEFT '
law=[('8 '+'F1 '*n) for n in range(6)]
norm,t,chi,f,bi,po=law
one=t+'UP 1 ENTER '
two=f+'UP UP 2 ENTER 2 ENTER '
gauss=lambda x:math.erfc(-x/math.sqrt(2))*.5
atom=lambda k:math.exp(-3)*3**k/math.factorial(k)
M=statistics.NormalDist()
CASES=[
    ('normal',norm+'0 F5 F5',.5),
    ('large',norm+'8 F5 F2 F5',gauss(-8)),
    ('bell',norm+between+'NEG 1 ENTER 1 F5 F3 F3 F5',gauss(1)-gauss(-1)),
    ('n_quant',norm+inv+'F5 F5',M.inv_cdf(.95)),
    ('n_pdf',norm+pdf+'0 F5 F5',1/math.sqrt(2*math.pi)),
    ('sigma',norm+'UP 0 F5 2 ENTER 2 F5 F5',gauss(1)),
    ('scale',norm+'UP UP 1 0 ENTER 2 ENTER 1 2 F5 F5',gauss(1)),
    ('t_cdf',one+'F5 F5',.75),
    ('t_upper',one+right+'F5 F5',.25),
    ('t_quant',one+inv+'DOT 7 5 F5 F5',1),
    ('t_density',one+pdf+'F5 F5',.5/math.pi),
    ('t_range',one+between+'NEG 1 ENTER 1 F5 F5',.5),
    ('chi_left',chi+'2 F5 F5',1-2/math.e),
    ('chi_upper',chi+right+'2 F5 F5',2/math.e),
    ('chi_quant',chi+'UP 2 ENTER '+inv+'DOT 9 F5 F5',2*math.log(10)),
    ('chi_range',chi+between+'0 ENTER 2 F5 F5',1-2/math.e),
    ('chi_density',chi+pdf+'2 F5 F5',.5/math.e),
    ('infinite',chi+'UP 1 ENTER '+pdf+'0 F5 1 F5 F5',math.exp(-.5)/math.sqrt(2*math.pi)),
    ('f_left',two+'F5 F5',.5),
    ('f_right',two+right+'3 F5 F5',.25),
    ('f_range',two+between+'F5 F5',1/6),
    ('f_quant',two+inv+'F5 F5',19),
    ('f_density',two+pdf+'F5 F5',.25),
    ('bin',bi+'5 F5 F5',638/1024),
    ('bin_tail',bi+'5 F5 F2 F5',638/1024),
    ('bin_range',bi+between+'5 ENTER 6 F5 F5',462/1024),
    ('bin_quant',bi+inv+'F5 F5',8),
    ('bin_mass',bi+pdf+'5 F5 F5',252/1024),
    ('bad_k',bi+pdf+'3 DOT 5 F5 3 F5 F5',120/1024),
    ('bad_p',bi+'UP 2 F5 0 ENTER 0 F5 F5',1),
    ('poisson',po+'3 F5 F5',sum(atom(k) for k in range(4))),
    ('poisson_right',po+right+'3 F5 F5',1-sum(atom(k) for k in range(3))),
    ('poisson_range',po+between+'1 ENTER 4 F5 F5',sum(atom(k) for k in range(1,5))),
    ('poisson_mass',po+pdf+'3 F5 F5',atom(3)),
    ('poisson_quant',po+inv+'F5 F5',6),
    ('jump',bi+inv+'DOT 6 2 3 0 4 6 8 7 5 F5 F5',5),
    ('cancel',norm+inv+'STOP DOT 5 F5 F5',0),
    ('deep',po+'UP 1 0 0 0 ENTER 1 0 0 0 F5 F5',.508409367168506),
    ('help',norm+'F4 F5 SH F1 SH F2 3 F5 F5',atom(3)),
    ('clip',norm+'NEG 9 F5 F5',gauss(-9)),
    ('draft','2 PLUS SH F5 8 0 F5 F4 APPS SH RP',2.5)
]
def check(elf,capture=None,allow=None):
    out={}
    for name,keys,want in CASES:
        if allow and name not in allow:continue
        vol=FatFs();frames=[];ticks=1
        def observe(c,k,fb):
            if k is not None:
                raw=bytes(c.u.mem_read(fb,128*127))
                if capture:capture(name,len(frames),k,raw)
                frames.append(hashlib.sha256(raw).hexdigest())
        def press(k):
            nonlocal ticks
            ticks+=35
            if k=='STOP':return KEYS['F5']|0x10000,ticks,KEYS['ON']
            return ((KEYS[k]|0x10000) if k!='.' else None),ticks,None
        print('BEGIN',name,flush=True)
        run(elf,vol,keys+' ENTER . . HOME',desk=name!='draft',observe=observe,
            physical=press if name=='cancel' else None)
        b=vol.files.get('/calc_history.txt',b'')
        assert b.count(b'E\t')==1 and vol.writes==1,(name,b)
        row=b.split(b'E\t')[1].split(b'\n')[0].decode().split('\t')
        text,answer=row[:2]
        if name=='draft':assert text=='2+0.5'
        else:
            import re
            assert re.fullmatch(r'[0-9.eE+\-]+',text),(name,text)
            assert math.isclose(float(text),want,rel_tol=1e-9,abs_tol=1e-280),(name,text,want)
        assert math.isclose(float(answer),want,rel_tol=1e-9,abs_tol=1e-280),(name,answer,want)
        out[name]=dict(history=b.hex(),screens=frames)
        print('PASS',name,len(frames),text,answer,flush=True)
    return out
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('elf',type=Path);p.add_argument('tags',nargs='*')
    q=p.parse_args();check(q.elf,allow=q.tags)
