"""Same Calc draft / same length conversion; no unit inference and no live hardware."""
import argparse,json,math,hashlib
from pathlib import Path
from fractions import Fraction
from studio_workflow_audit import hook_run,volume,hist,png
def go(elf,lang,old,out):
    saved={};pics=[]
    def one(name,route,answer,terms=()):
        d=volume(lang,bool(lang));s=route.split()
        frames=hook_run(elf,lang,False,s,d,True)
        if answer is not None:
            h=hist(d);assert h and math.isclose(float(Fraction(h[-1][2])),answer,rel_tol=1e-11),(name,h)
        for at,w in terms:
            t=' '.join(z[2] for z in frames[at]['text'])
            assert w in t,(name,w,t)
            pics.append(frames[at]['frame'])
        saved[name]={'route':route,'keys':sum(i!='.' for i in s),'instructions':sum(i['instructions'] for i in frames),'pixels':sum(i['pixels'] for i in frames),'history':hist(d)}
    lead='2 0 ENTER . . 7 PLUS '
    one('last_m_to_ft',lead+('SH F5 1 SH F4' if old else 'SH VARS F3')+' F5 ENTER . .',7+20/0.3048)
    if not old:
        one('no_numeric', '7 SH VARS F3 F6 ENTER . .',7)
        one('return_symbols','7 SH VARS F4 F6 F6 ENTER . .',7,((4,('Special Characters','符号')[lang]),))
        one('constant_in_draft','7 PLUS SH VARS F4 MATH F5 ENTER . .',7+299792458*3.6)
        one('fraction_result','1 SLASH 3 ENTER . . SH VARS F3 F5 ENTER . .',1/3/0.3048)
    print(elf,lang,saved,flush=True)
    out.with_suffix('.json').write_text(json.dumps(dict(sha=hashlib.sha256(elf.read_bytes()).hexdigest(),tasks=saved),indent=2)+'\n')
    if pics:png(out.with_suffix('.png'),pics,1,2)
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('out',type=Path);p.add_argument('--old',action='store_true');p.add_argument('--lang',type=int,required=True);a=p.parse_args();go(a.elf,a.lang,a.old,a.out)
