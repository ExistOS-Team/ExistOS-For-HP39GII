#!/usr/bin/env python3
"""R5 reference-only numerical oracles through the R10 physical UI.
Ten-item category/source pickers, five full-width target values, unchanged
arithmetic oracles. No new approximation or real FAT dependency."""
import argparse,hashlib,json,math
from pathlib import Path
from PIL import Image
from studio_workflow_audit import hook_run,hist
from system_analysis_flow import numeric
from wrap_feedback import volume
p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('out',type=Path);a=p.parse_args()
a.out.mkdir(parents=True,exist_ok=False)
cases=[
 ('light-kmh','VIEWS F3 2 F5 ENTER . .',1079252848.8,('km/h','mph')),
 ('temperature','F1 2 1 0 0 F3 3 F5 ENTER . .',373.15,('C','F','K')),
 # Force is index 10: first on the second 2x5 page. Selecting a target
 # leaves focus on its editable reverse row; UP returns to the source.
 ('small-force','F1 F2 1 F2 5 F3 2 UP 1 F5 ENTER . .',1e-8,('dyn','kN')),
 # Power is index 9: key 0 on the first 2x5 page. dBW stays source
 # digit 8. Explicit UP focuses source before typing a power level.
 ('extreme-db-up','F1 0 F2 8 F3 3 UP 3 1 0 0 F5 ENTER . .',1e304,()),
 ('extreme-db-down-refuse','F1 0 F2 8 F3 4 UP NEG 3 0 9 0 F3 1 F6 F5 ENTER . .',1e-306,()),
 ('ieee-infinity','VIEWS VIEWS F4 7 F4 F6 8 0 0 0 0 0 F1 F5 1 F5 ENTER . .',1.0,('7F800000',)),
]
def words(f):return {v[2] for z in f for v in z['text']}
def check_value(h,want):
 assert h and h[-1][0] in ('E','A'),h
 got=numeric(h[-1][2])
 assert math.isclose(got,want,rel_tol=2e-9,abs_tol=0.),(got,want,h)
 return got
def save(f,path):
 raw=f['frame'];Image.frombytes('L',(256,127),bytes(v for x in raw for v in ((x>>4)*17,(x&15)*17))).save(path)
report=[]
for lang in (0,1):
 out=a.out/('zh' if lang else 'en');out.mkdir()
 for name,keys,expected,required in cases:
  d=volume(lang,False);f=hook_run(a.elf,lang,'9',keys.split(),d,False);h=hist(d);w=words(f)
  actual=check_value(h,expected)
  assert all(any(t==z or t in z for z in w) for t in required),(lang,name,required,w)
  if name=='ieee-infinity':
   assert len(h)==1 and any('inf' in z.lower() or '无穷' in z or '非有限' in z for z in w),(lang,h,w)
  if name=='extreme-db-down-refuse':
   assert len(h)==1 and any('Out of numeric range' in text or '数值超出范围' in text for text in w),(lang,name,w,h)
  # Verify actual input/result rows, not just a unit name encountered
  # in a menu. 1 dyn = 1e-5 N = 1e-8 kN, independently of any UI picker.
  proof=None
  if name=='small-force':
   typed=f[keys.split().index('UP')+1];labels=typed['text']
   assert typed['key']=='1' and {'dyn','kN','1'}<=words([typed]),(lang,labels)
   source=[(x,y,t) for x,y,t in labels if x>=179 and t=='dyn']
   target=[(x,y,t) for x,y,t in labels if x>=179 and t=='kN']
   assert source and target and min(y for _,y,_ in source)<min(y for _,y,_ in target),(lang,labels)
   vals=[]
   for x,y,t in labels:
    try:vals.append(float(t))
    except ValueError:pass
   assert any(math.isclose(v,1e-8,rel_tol=2e-9,abs_tol=0.) for v in vals),(lang,labels)
   save(typed,out/'small-force-source-and-result.png')
   proof=dict(source='dyn',target='kN',input=1,derived_si_newtons=1e-5,expected_kn=1e-8,screen_sha256=hashlib.sha256(typed['frame']).hexdigest(),labels=labels)
  for i,z in enumerate(f):save(z,out/f'{name}-{i:02}.png')
  report.append(dict(lang=lang,name=name,keys=keys,actual=actual,expected=expected,history=h,source_proof=proof))
  print('PASS',lang,name,actual,flush=True)
 d=volume(lang,False);keys='VIEWS F2 4 6 F3 F6 F3';f=hook_run(a.elf,lang,'9',keys.split(),d,False)
 assert f[4]['frame']==f[6]['frame'] and not hist(d)
 values=[]
 for t in words(f[4:5]):
  try:values.append(float(t))
  except ValueError:pass
 for want in (9192631770.,9192.63177):assert any(math.isclose(v,want,rel_tol=8e-11) for v in values),(lang,want,values,words(f[4:5]))
 assert {'MHz','rpm'}<=words(f[4:5]),words(f[4:5])
 save(f[4],out/'Cs-preview.png');report.append(dict(lang=lang,name='constant-filter-Cs',keys=keys,exact_return=True,values=values))
 d=volume(lang,False);keys='VIEWS F2 3 1 F3';f=hook_run(a.elf,lang,'9',keys.split(),d,False)
 assert any(('No matching unit' in z or '无可换算单位' in z)for z in words(f)),(lang,words(f))
 assert not hist(d);save(f[-1],out/'unsupported-family.png')
 report.append(dict(lang=lang,name='unsupported-constant-family',keys=keys,preserved=True))
(a.out/'report.json').write_text(json.dumps(dict(elf_sha256=hashlib.sha256(a.elf.read_bytes()).hexdigest(),results=report),ensure_ascii=False,indent=2))
print('PASS distinct legacy reference continuity',len(report),'physical cases')
