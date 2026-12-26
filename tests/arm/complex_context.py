"""Actual ARM keys, CAS result and LCD: selected/latest numeric complex handoff.
Nothing injected into the source card or Calc state. Source expressions are
typed on the physical keypad and evaluated by the linked CAS.
"""
import argparse,hashlib,json,math
from pathlib import Path
from studio_workflow_audit import hook_run,hist
from wrap_feedback import volume
from fatfs import PRIMARY,snapshot
from edition import png
from focus_r3 import letters # keypad definitions

PREFIX='5 PLUS 1 2 TIMES SH 2 ENTER . . '
TOOL='SH VARS F3 '
FIX=b'L9\t[42,43]\nM1\t[[1,2],[3,4]]\n'
def check(e,out,baseline=False):
    results={}
    for zh in (0,1):
        t=lambda en,cn:cn if zh else en
        def run(name,seq,answers,marks=(),count=False,prefix='',restore=False):
            route=(prefix+seq).split()
            d=volume(zh,bool(zh));data=snapshot(19,FIX);d.files[PRIMARY]=data
            f=hook_run(e,zh,False,route,d,count)
            h=hist(d)
            assert len(h)==len(answers),(name,h,answers)
            for row,w in zip(h,answers):
                if w is None:continue
                assert row[0]=='E',(name,h)
                if isinstance(w,float):assert math.isclose(float(row[2]),w,rel_tol=1e-10,abs_tol=1e-10),(name,h,w)
                else:assert row[2]==w,(name,h,w)
            assert d.committed is None and d.files[PRIMARY]==data,(name,'variables changed')
            texts=['\n'.join(a[2] for a in z['text']) for z in f]
            alltext='\n'.join(texts)
            for m in marks:assert m in alltext,(name,m,alltext)
            if restore:
                i=route.index('VARS');j=route.index('F3',i)
                assert route[j+1:j+3]==['F6','F6']
                assert f[i]['frame']==f[j+1]['frame'],(name,'symbols selection not restored')
                assert f[i-2]['frame']==f[j+2]['frame'],(name,'history selection not restored')
            q=f[len(prefix.split()):]
            results[f'{zh}_{name}']={'route':' '.join(route),'task_keys':sum(k!='.' for k in seq.split()),
               'instructions':sum(x['instructions'] for x in q),'pixels':sum(x['pixels'] for x in q),'history':h,
               'frames':[dict(key=z['key'],instr=z['instructions'],pixels=z['pixels'],text=txt,sha=hashlib.sha256(z['frame']).hexdigest()) for z,txt in zip(f,texts)]}
            print('PASS',zh,name,results[f'{zh}_{name}']['task_keys'],results[f'{zh}_{name}']['instructions'],h,flush=True)
            return f
        pics=[]
        if baseline:
            f=run('manual_both','7 PLUS SH F5 8 5 ENTER 1 2 ENTER LEFT LEFT F5 ENTER . .',['5+12*i','20'],('13','1.1760052070951'),True,PREFIX)
            pics.append(next(z['frame'] for z in f if any('1.1760052070951' in a[2] for a in z['text'])))
            run('cas_mod_only','7 PLUS SH NEG SH ENTER ENTER . .',['5+12*i','20'],(),True,PREFIX)
        else:
            full=t('Full z keeps source; parts numeric','完整z保留原值')
            near=t('Numeric result','数值近似')
            select=t('Selected result','所选结果')
            refuse=t('Need numeric complex','需要数值复数')
            f=run('direct_both','7 PLUS '+TOOL+'LEFT LEFT F5 ENTER . .',['5+12*i','20'],(full,'13','1.1760052070951'),True,PREFIX)
            i=next(i for i,z in enumerate(f) if z['key']=='F3')
            pics.extend([f[i-1]['frame'],f[i]['frame'],f[i+2]['frame']])
            f=run('exact_common_denominator','1 SLASH 3 PLUS 2 SLASH 7 TIMES SH 2 ENTER . . 2 TIMES '+TOOL+'F5 ENTER . .',['(7+6*i)/21','(14+12*i)/21'],(full,))
            pics.append(next(z['frame'] for z in f if any(full in a[2] for a in z['text'])))
            run('pure_i','SH 2 ENTER . . 2 TIMES '+TOOL+'F5 ENTER . .',['i','2*i'],(full,))
            run('negative_i','NEG SH 2 ENTER . . 7 PLUS '+TOOL+'F5 ENTER . .',['-i','7-i'],(full,))
            run('imaginary_rational','7 TIMES SH 2 SLASH 3 ENTER . . 3 TIMES '+TOOL+'F5 ENTER . .',['7*i/3','7*i'],(full,))
            run('scientific','1 SH X 2 0 PLUS 1 SH X NEG 1 5 TIMES SH 2 ENTER . . '+TOOL+'F5 ENTER . .',['.1e21+.1e-14*i','.1e21+.1e-14*i'],(full,))
            f=run('selected_prior',PREFIX+'9 9 ENTER . . 2 TIMES UP UP '+TOOL+'F5 ENTER . .',['5+12*i','99','10+24*i'],(select,full))
            pics.append(next(z['frame'] for z in f if any(select in a[2] for a in z['text'])))
            run('selected_back_draft',PREFIX+'9 9 ENTER . . 7 PLUS UP UP '+TOOL+'F6 F6 F6 5 ENTER . .',['5+12*i','99','12'],(select,full),restore=True)
            run('selected_back_ans',PREFIX+'9 9 ENTER . . UP UP '+TOOL+'F6 F6 F6 SH ENTER ENTER . .',['5+12*i','99','99'],(select,full),restore=True)
            f=run('symbolic_decline','SH 3 PLUS SH 2 ENTER . . 7 '+TOOL+'F6 ENTER . .',['pi+i','7'],(refuse,))
            pics.append(next(z['frame'] for z in f if any(refuse in a[2] for a in z['text'])))
            run('out_of_envelope','1 SH X 6 0 TIMES SH 2 ENTER . . 7 '+TOOL+'F6 ENTER . .',['.1e61*i','7'],(refuse,))
            run('copy_grouped',PREFIX+'2 TIMES '+TOOL+'F4 APPS SH RP ENTER . .',['5+12*i','10+24*i'],(full,))
            run('polar_flip_preserves',PREFIX+'7 PLUS '+TOOL+'F1 F3 F3 F5 F5 ENTER . .',['5+12*i','12+12*i'],(full,))
            f=run('edited_approx',PREFIX+TOOL+'F1 6 F5 F5 ENTER . .',['5+12*i','6+12*i'],(near,))
            pics.append(next(z['frame'] for z in f if any(near in a[2] for a in z['text'])))
            run('pair_to_B',PREFIX+'SH F5 8 PLUS DOWN DOWN SH F4 F5 F5 ENTER . .',['5+12*i','8+16*i'],(t('Complex pair imported','已导入复数'),))
            run('pair_clipboard',PREFIX+'UP SH LP F6 SH F5 8 SH RP F5 F5 ENTER . .',['5+12*i','5+12*i'],(t('Complex pair imported','已导入复数'),))
            run('explicit_draft_clipboard','5 PLUS 1 2 TIMES SH 2 SH LP SH F5 8 SH RP F5 APPS ENTER . .',['5+12*i'],(t('Complex pair imported','已导入复数'),full))
            run('declined_clipboard_keeps_pair',PREFIX+'SH 3 PLUS SH 2 SH LP SH F5 8 SH F4 SH RP F5 APPS ENTER . .',['5+12*i','pi+i'],(t('Need numeric complex; kept fields','需数值复数，保留原值'),'13'))
            run('zero_no_arg','0 TIMES SH 2 SH LP SH F5 8 SH RP F5 LEFT F5 APPS ENTER . .',['0'],(t('Zero has no argument','零没有辐角'),))
            run('selected_scalar','1 ENTER . . 9 ENTER . . UP UP '+TOOL+'F5 ENTER . .',['1','9',1/.3048],(select,))
            run('degree_angle','F4 '+PREFIX+TOOL+'LEFT F5 ENTER . .',['5+12*i',math.degrees(math.atan2(12,5))],(full,))
            run('latest_error_no_fallback',PREFIX+'0 SLASH 0 ENTER . . SH BS 7 '+TOOL+'F6 ENTER . .',['5+12*i',None,'7'],(t('Need a numeric result','需要数值结果'),))
        if pics:
            png(out.with_name(out.stem+f'-{zh}.png'),pics,2,2)
            # Exact-size native LCD evidence, 4-bit nibble values expanded
            # into grayscale bytes (no scaling, resampling or antialias).
            from PIL import Image
            for j,raw in enumerate(pics):
                pixels=bytes(v for x in raw for v in ((x>>4)*17,(x&15)*17))
                Image.frombytes('L',(256,127),pixels).save(out.with_name(out.stem+f'-{zh}-native-{j}.png'))
    out.write_text(json.dumps(dict(elf_sha256=hashlib.sha256(e.read_bytes()).hexdigest(),baseline=baseline,results=results),ensure_ascii=False,indent=2))
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('out',type=Path);p.add_argument('--baseline',action='store_true');a=p.parse_args();check(a.elf,a.out,a.baseline)
