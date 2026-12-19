#!/usr/bin/python3
"""Generate fixed-page EG12 v1 read-only font extension from pinned or escrowed glyph PNGs."""
from pathlib import Path
import argparse, hashlib, importlib.util, json, shutil, struct, subprocess, zlib
p=argparse.ArgumentParser();p.add_argument('ark',type=Path);p.add_argument('text',type=Path);p.add_argument('out',type=Path);p.add_argument('--editable',type=Path);a=p.parse_args()
g=importlib.util.spec_from_file_location('uigen',Path(__file__).resolve().parents[1]/'ui-font/generate.py')
u=importlib.util.module_from_spec(g);g.loader.exec_module(u)
assert u.sha(a.ark/'LICENSE-OFL')==u.OFL
if (a.ark/'.git').is_dir():
 assert subprocess.check_output(['git','-C',a.ark,'rev-parse','HEAD'],text=True).strip()==u.PIN
 assert not subprocess.check_output(['git','-C',a.ark,'status','--porcelain','--untracked-files=no'],text=True).strip()
else:
 manifest=json.loads((a.ark/'glyphs.json').read_text());assert manifest['commit']==u.PIN
 for row in manifest['glyphs']: assert u.sha(a.ark/row['path'])==row['sha256']
wanted=sorted({ord(x)for x in a.text.read_text()if ord(x)>=128})
assert 0<len(wanted)<=32*92
prefix=a.ark/'assets/glyphs/12/cmap/common';chosen={}
for f in sorted(prefix.rglob('*.png')):
 m=u.REGEX.fullmatch(f.stem)
 if not m:continue
 c=int(m[1],16)
 if c not in wanted or (m[2] and 'zh_hans' not in m[2].split(',')):continue
 if c not in chosen or m[2]:chosen[c]=f
missing=set(wanted)-chosen.keys()
if missing:raise SystemExit('Missing native glyphs: '+''.join(map(chr,sorted(missing))))
total=(len(wanted)+91)//92
header=bytearray(2048);struct.pack_into('<4sIII',header,0,b'EG12',1,total,2048)
pages=[];entries=[]
for i in range(total):
 cs=wanted[i*92:i*92+92];sector=bytearray(2048)
 for j,c in enumerate(cs):
  f=chosen[c];struct.pack_into('<I18s',sector,22*j,c,u.pack(u.Image.open(f)))
  if a.editable:
   rel=f.relative_to(a.ark);out=a.editable/rel;out.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(f,out)
   entries.append(dict(cp=hex(c),path=rel.as_posix(),sha256=u.sha(f)))
 struct.pack_into('<4I',header,16+i*16,cs[0],cs[-1],zlib.crc32(sector),len(cs));pages.append(sector)
struct.pack_into('<I',header,2044,zlib.crc32(header[:2044]))
if a.editable:
 shutil.copy2(a.ark/'LICENSE-OFL',a.editable/'LICENSE-OFL');(a.editable/'glyphs.json').write_text(json.dumps(dict(commit=u.PIN,glyphs=entries),indent=2)+'\n')
a.out.write_bytes(header+b''.join(pages));print(len(wanted),'glyphs,',total,'pages',a.out.stat().st_size,'bytes',u.sha(a.out))
