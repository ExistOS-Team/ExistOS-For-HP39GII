"""Actual old Calc catalog/vector alternatives, not comparable to plotted task.

Model-only recall is a credible expert shortcut when typo location known.
Full vector route also computes residual explicitly; it doesn't draw or
locate them automatically. This straightforward manual route is not claimed
to be an optimal CAS keystroke sequence.
"""
import argparse,json,hashlib
from pathlib import Path
from studio_workflow_audit import hook_run,hist
from wrap_feedback import volume
from fatfs import PRIMARY,snapshot
from focus_r3 import letters
FIT='MATH '+letters('line')+' F5 1 COMMA 2 COMMA 3 COMMA 4 VIEWS 3 COMMA 5 COMMA 9 COMMA 9 ENTER . . '
R1='SH 5 3 COMMA 5 COMMA 9 COMMA 9 SH 6 MINUS 2 DOT 2 TIMES SH 5 1 COMMA 2 COMMA 3 COMMA 4 SH 6 MINUS SH 5 1 COMMA 1 COMMA 1 COMMA 1 SH 6 ENTER . . '
R2='SH 5 3 COMMA 5 COMMA 7 COMMA 9 SH 6 MINUS 2 TIMES SH 5 1 COMMA 2 COMMA 3 COMMA 4 SH 6 MINUS SH 5 1 COMMA 1 COMMA 1 COMMA 1 SH 6 ENTER . .'
FIXTURE=b'L9\t[42,43]\nM1\t[[1,2],[3,4]]\n'
def check(e,out):
    results={}
    for lang in (0,1):
        for name,route,expected in [
            ('known_typo_model_only',FIT+'UP F1 LEFT LEFT LEFT LEFT BS 7 ENTER . .',['11/5,1','2,1']),
            ('explicit_vector_residual',FIT+R1+'UP UP F1 LEFT LEFT LEFT LEFT BS 7 ENTER . . '+R2,['11/5,1','[-.2,-.4,1.4,-.8]','2,1','[0,0,0,0]'])]:
            d=volume(lang,bool(lang));data=snapshot(17,FIXTURE);d.files[PRIMARY]=data
            f=hook_run(e,lang,False,route.split(),d,True);h=hist(d)
            assert [x[2] for x in h]==expected,h
            assert d.committed is None and d.files[PRIMARY]==data
            z=dict(route=route,physical_keys=sum(x!='.' for x in route.split()),instructions=sum(x['instructions'] for x in f),
                   lcd_pixels=sum(x['pixels'] for x in f),history=h)
            results[str(lang)+'_'+name]=z
            print('PASS',lang,name,z['physical_keys'],z['instructions'],h,flush=True)
    out.write_text(json.dumps({'elf_sha256':hashlib.sha256(e.read_bytes()).hexdigest(),'results':results},ensure_ascii=False,indent=2))
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('json',type=Path);a=p.parse_args();check(a.elf,a.json)
