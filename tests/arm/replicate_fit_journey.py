"""ARM-level lack-of-fit report and return-to-observation verification."""
import argparse,json,math,hashlib
from pathlib import Path
from replicate_journey import seq
import lab_xy_journey as xy
from studio_workflow_audit import hook_run,volume,hist
from fatfs import PRIMARY,snapshot
from edition import png
from fractions import Fraction
def main(a):
 groups=[(0,[0,2]),(1,[5,7]),(2,[4,6])]; build=seq(groups,False); check=build+'SH F3 '
 u=math.sqrt(2);p=1-2/math.pi*(math.atan(u)+u/(1+u*u))
 results={}
 for lang in (0,1):
  shots=[]
  def run(name,route,expect,terms=(),count=False):
   z,f=xy.run(a.elf,lang,name,route,expect,terms,False,count)
   results[f'{lang}_{name}']=dict(route=route,keys=z['physical_keys'],instructions=z['instructions'],lcd_pixels=z['lcd_pixels'],history=z['history'],frames=[r['frame_sha'] for r in z['per_key']])
   for term in terms[:1]:
    shots.append(next(q['frame'] for q in f if term in ' '.join(t[2] for t in q['text'])))
  def en(e,z):return z if lang else e
  run('F_in_original_draft','7 PLUS '+check+'ENTER ENTER . .',13,('F (1,3)',),True)
  run('p_upper',check+'DOWN F4 APPS SH RP ENTER . .',p,('0.0917211133116',))
  run('repeat_SD',check+'UP UP ENTER ENTER . .',math.sqrt(2))
  run('sqrt_lack_MS',check+'UP ENTER ENTER . .',math.sqrt(12))
  run('help_roundtrip',check+'F1 F6 ENTER ENTER . .',6,(en('Independent Y; common variance','Y 重复测量独立且等方差'),))
  run('worst_to_source',check+'F5 7 SH F3 ENTER ENTER . .',16,('F (1,3)',))
  run('from_residual','7 PLUS '+build+'F5 F4 F4 NUM F6 F3 ENTER ENTER . .',9)
  run('zero_repeat_guard','7 '+seq([(0,[0,0]),(1,[2,2]),(2,[9,9])],False)+'SH F3 ENTER APPS ENTER . .',7,(en('Zero repeat scatter: F undefined','组内差为零，F 无定义'),))
  run('one_group','7 '+seq([(1,[0,2,4])],False)+'SH F3 ENTER APPS ENTER . .',7,(en('Need at least 3 distinct X levels','需要至少 3 组不同的 X'),))
  run('no_repeats','7 '+seq([(0,[1]),(1,[2]),(2,[9])],False)+'SH F3 ENTER APPS ENTER . .',7,(en('Need a repeated measurement at X','需要同一 X 的重复测量'),))
  run('straight_p1',seq([(0,[-1,1]),(1,[1,3]),(2,[3,5])],False)+'SH F3 DOWN ENTER ENTER . .',1)
  run('incomplete','7 SH F5 F1 2 ENTER SH F3 APPS ENTER . .',7,(en('Need complete, finite X and Y','请填完整有效的 X 和 Y'),))
  # Exact same unmodified native paired L data: read via the user's Calc Shift+7 and NUM/2.
  disk=volume(lang,bool(lang));saved=snapshot(35,b'L1\t[0,0,1,1,2,2]\nL2\t[0,2,5,7,4,6]\n');disk.files[PRIMARY]=saved
  route='7 PLUS SH 7 . NUM . 2 . NUM ENTER ENTER . .'.split()
  f=hook_run(a.elf,lang,False,route,disk,True);h=hist(disk)
  assert h and float(Fraction(h[-1][2]))==13 and disk.committed is None and disk.files[PRIMARY]==saved,h
  results[f'{lang}_native_L']=dict(route=' '.join(route),history=h,frames=[hashlib.sha256(q['frame']).hexdigest() for q in f])
  png(a.out.with_name(a.out.stem+f'-{lang}.png'),shots,2,3)
 a.out.write_text(json.dumps(dict(elf=hashlib.sha256(a.elf.read_bytes()).hexdigest(),results=results),ensure_ascii=False,indent=2)+'\n')
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('out',type=Path);main(p.parse_args())
