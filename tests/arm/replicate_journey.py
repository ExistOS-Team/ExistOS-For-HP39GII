"""Actual ARM key and LCD path; observe raw paired data and per-level uncertainty."""
import argparse,json,math,hashlib
from pathlib import Path
import lab_xy_journey as xy
from edition import png
from studio_workflow_audit import hist
from fractions import Fraction
def token(v): return ' '.join('DOT' if i=='.' else 'NEG' if i=='-' else i for i in str(v))
def seq(groups,old):
 r='SH F5 F1 '
 for x,ys in groups:
  if old:
   r+=''.join(token(x)+' ENTER '+token(y)+' ENTER ' for y in ys)
  else:
   r+=token(x)+' SH F1 '+''.join(token(y)+' ENTER ' for y in ys)+'F6 '
 return r
def main(a):
 groups=[(12.5,[10,11,12,13,14]),(37.5,[31,33,35,37])]
 entry=seq(groups,a.old); results={}; shots=[[],[]]
 for lang in (0,1):
  def run(n,keys,want,terms=(),count=False):
   out,f=xy.run(a.elf,lang,n,keys,want,terms,False,count)
   results[f'{lang}_{n}']=dict(keys=out['physical_keys'],instructions=out['instructions'],lcd_pixels=out['lcd_pixels'],history=out['history'],route=out['route'],frame=[z['frame_sha'] for z in out['per_key']])
   for term in terms[:2]:
    shots[lang].append(next(z['frame'] for z in f if term in ' '.join(t[2] for t in z['text'])))
  yy=sum([ys for _,ys in groups],[])
  run('raw_X',entry+'F3 APPS SH RP ENTER . .',[x for x,ys in groups for _ in ys],count=True)
  run('raw_Y',entry+'F4 APPS SH RP ENTER . .',yy)
  if not a.old:
   run('level_37_mean',entry+'UP SH F2 F5 ENTER . .',34,('Y | X=37.5','n = 4'))
   run('level_12_sd',entry+'UP UP UP UP UP SH F2 DOWN F5 ENTER . .',math.sqrt(2.5),('Y | X=12.5','n = 5'))
   run('global_Y_mean',entry+'UP RIGHT F1 F5 ENTER . .',sum(yy)/len(yy))
   run('share_Y_B',entry+'UP SH F2 F3 2 F5 F6 RIGHT F1 DOWN DOWN DOWN F5 ENTER . .',2)
   run('uncorrected_B',entry+'UP SH F2 F3 2 F6 F6 RIGHT F1 DOWN DOWN DOWN F5 APPS',None)
   run('original_X_B',entry+'UP SH F2 F3 2 F5 F6 F1 DOWN DOWN DOWN F5 APPS',None)
   run('no_phantom', 'SH F5 F1 2 SH F1 4 ENTER ENTER SH F5 F6 F3 APPS SH RP ENTER . .'.replace(' SH F5 F6 F3',' F6 F3'),[2])
   run('reject_missing', '7 SH F5 F1 1 ENTER 4 ENTER 2 ENTER SH F2 APPS ENTER . .',7)
   run('select_existing_X','SH F5 F1 1 ENTER 3 ENTER 2 ENTER 4 ENTER UP UP SH F1 7 ENTER F6 F3 APPS SH RP ENTER . .',[1,2,1])
   run('full_no_overwrite','SH F5 F1 0 SH F1 '+' '.join('1 ENTER' for _ in range(24))+' 9 F4 APPS SH RP ENTER . .',[1]*24)
   sparse=seq([(1,[3]),(1.00001,[6]),(1,[5])],False)
   run('exact_level_not_near',sparse+'UP SH F2 F5 ENTER . .',4,('Y | X=1','n = 2'))
  if shots[lang]:png(a.out.with_name(a.out.stem+f'-{lang}.png'),shots[lang],2,3)
 a.out.write_text(json.dumps(dict(elf=hashlib.sha256(a.elf.read_bytes()).hexdigest(),results=results),ensure_ascii=False,indent=2)+'\n')
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('out',type=Path);p.add_argument('--old',action='store_true');main(p.parse_args())
