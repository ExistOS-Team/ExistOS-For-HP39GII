#!/usr/bin/env python3
"""Datum Han12 native size import and guarded per-codepoint edits. No network or outline fonts."""
from pathlib import Path
import argparse,hashlib,json,sys,re,zipfile
from PIL import Image
HERE=Path(__file__).resolve().parent
ZIP='bbf8efa39f165dee5e52ed1c2ccc21f7d7d32dd6e536190cba55065220b2c0a5'
BDF='fce624869a7ddc228b45173d8a9f9a3a7a7f3e86ad8008d23d5611218d608f08'
MEM='fusion-pixel-12px-monospaced-zh_hans.bdf'
INDEX=re.compile(r'(static constexpr uint16_t ui_font_codepoints\[\] = \{\s*)([^}]+?)(\s*\};)')
ROWS=re.compile(r'(?m)^([ \t]*\{)((?:\s*0x[0-9a-fA-F]{2}\s*,){17}\s*0x[0-9a-fA-F]{2})(\},\s*//\s*U\+([0-9A-F]+)\s+)(\w+)[ \t]*$')
def req(cond,msg):
 if not cond:raise ValueError(msg)
def sha(b):return hashlib.sha256(b).hexdigest()
def read_tab(text):
 m=INDEX.search(text);req(m is not None,'unsupported index header');keys=[int(x,16) for x in re.findall(r'0x([a-fA-F0-9]+)',m[2])]
 rows={int(c,16):(bytes(int(x,16) for x in re.findall(r'0x(..)',s)),t) for _,s,_,c,t in ROWS.findall(text)}
 req(keys==sorted(rows) and len(keys)==len(rows) and len(keys)==len(ROWS.findall(text)),'invalid index, duplicates or row count');return rows
def rgba(bits):
 im=Image.new('RGBA',(12,12));a=Image.new('L',(12,12));a.putdata([255*int(v) for v in f'{int.from_bytes(bits,"big"):0144b}']);im.putalpha(a);return im
def unpack(p):
 with Image.open(p) as im:
  req(im.size==(12,12) and im.mode=='RGBA','requires a native 12×12 transparent RGBA PNG: '+str(p))
  bits=list(im.getchannel('A').getdata());req(set(bits)<={0,255} and max(bits)>0,'blank or intermediate alpha: '+str(p))
  return int(''.join('1' if b else '0' for b in bits),2).to_bytes(18,'big')
def fonts(zipfile_path,wanted):
 b=zipfile_path.read_bytes();req(sha(b)==ZIP,'incorrect official Fusion archive hash')
 with zipfile.ZipFile(zipfile_path) as z:s=z.read(MEM)
 req(sha(s)==BDF,'incorrect zh_hans BDF');doc=s.decode('ascii')
 req('FONTBOUNDINGBOX 12 12 0 -2' in doc and 'FONT_ASCENT 10' in doc and 'FONT_DESCENT 2' in doc,'unknown baseline')
 out={}
 for ch in doc.split('STARTCHAR ')[1:]:
  cp=int(re.search(r'^ENCODING (\d+)$',ch,re.M)[1])
  if cp not in wanted:continue
  if not re.search(r'^DWIDTH 12 0$',ch,re.M):continue # do not stretch half-width entries
  ww,hh,dx,dy=map(int,re.search(r'^BBX (\d+) (\d+) (-?\d+) (-?\d+)$',ch,re.M).groups())
  lines=ch.split('BITMAP\n')[1].split('ENDCHAR')[0].splitlines();req(len(lines)==hh,'invalid BDF')
  bits=[0]*144
  for y,row in enumerate(lines):
   for x,bit in enumerate(f'{int(row,16):0{((ww+7)//8)*8}b}'[:ww]):
    if bit=='1':
     xx,yy=dx+x,10-dy-hh+y;req(0<=xx<12 and 0<=yy<12,'glyph outside cell');bits[yy*12+xx]=1
  out[cp]=int(''.join(map(str,bits)),2).to_bytes(18,'big')
 return out
def writeobj(path,obj):path.write_text(json.dumps(obj,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
def genrow(cp,b,tag):
 return '    {'+', '.join(f'0x{x:02X}' for x in b)+f'}}, // U+{cp:04X} {tag}'
def entry_file(folder,row):
 cp=int(row['cp'],16);want=f'U+{cp:04X}.png';req(row['path']==want,'invalid PNG filename');return folder/want
def apply(font,manifest,out,withr4=False):
 req(not out.exists(),'output already exists; use a fresh path');s=font.read_text(encoding='ascii');old=read_tab(s);current=dict(old);rows=json.loads(manifest.read_text())['glyphs'];seen=set()
 for r in rows:
  cp=int(r['cp'],16);req(0<cp<=0xffff and not 0xd800<=cp<=0xdfff and cp not in seen,'invalid or repeated codepoint');seen.add(cp)
  if r['group']=='r4-add' and not withr4:continue
  p=entry_file(manifest.parent,r);b=unpack(p);req(r.get('review') and r.get('status')=='reviewed' and sha(p.read_bytes())==r['png_sha256'] and b.hex()==r['bitmap_hex'],'unreviewed or altered PNG: '+str(p))
  expected=r.get('before');have=current.get(cp);tag=r['tag'];req(tag in ('Fusion12','Datum12R4','Datum12Own'),'invalid source tag')
  if have and have[0]==b:continue
  req((have is None and expected is None) or (have and expected==have[0].hex()),f'U+{cp:04X} has different baseline; manual reconciliation required')
  current[cp]=(b,tag)
 allc=sorted(current);midx=INDEX.search(s);pidx=', '.join(hex(x) for x in allc);s=s[:midx.start(2)]+pidx+s[midx.end(2):]; ms=list(ROWS.finditer(s));keep={int(m[4],16):m[0] for m in ms}
 newrows='\n'.join(keep[c] if c in old and old[c]==current[c] else genrow(c,*current[c]) for c in allc)
 s=s[:ms[0].start()]+newrows+s[ms[-1].end():]
 req(read_tab(s)==current,'generated table did not round-trip');out.write_text(s,encoding='ascii')
 return len(current),sum(c not in old for c in current),sum(c in old and old[c]!=v for c,v in current.items())
def stage(a):
 text=a.font.read_text();base=read_tab(text);want=set(ord(c) for c in a.chars);req(want and all(128<=c<=65535 and not 0xd800<=c<=0xdfff for c in want),'expected non-ASCII BMP scalar values')
 need=sorted(want-set(base));req(bool(need),'no new codepoints');bits=fonts(a.fusion_zip,set(need))
 a.out.mkdir(parents=True,exist_ok=False);items=[]
 for c in need:
  p=a.out/f'U+{c:04X}.png'
  if c in bits:rgba(bits[c]).save(p)
  items.append(dict(cp=f'{c:04X}',path=p.name,group='added',status='draft',before=None,tag='Fusion12',donor='Fusion native zh_hans 2026.11.10' if c in bits else None,donor_hex=bits[c].hex() if c in bits else None))
 writeobj(a.out/'glyphs.json',{'font_sha256':sha(a.font.read_bytes()),'glyphs':items});return [f'{c:04X}' for c in need if c not in bits]
def register(a):
 """Record a separately audited, licensed fallback. Never render supplied outlines."""
 obj=json.loads(a.manifest.read_text());r=next(x for x in obj['glyphs'] if int(x['cp'],16)==ord(a.char))
 req(r.get('donor') is None and r.get('status')=='draft','register is only for uncovered draft entries')
 req(a.label.strip() and a.reference.strip() and a.source_file.is_file() and a.license_file.is_file(),'source and license provenance required')
 b=unpack(a.png);license_bytes=a.license_file.read_bytes();req(len(license_bytes)>100,'empty license')
 lp=a.manifest.parent/('license-'+sha(license_bytes)+'.txt');lp.write_bytes(license_bytes)
 target=entry_file(a.manifest.parent,r);rgba(b).save(target)
 r.update(donor=a.label,donor_kind=a.kind,donor_hex=b.hex(),source_reference=a.reference,source_sha256=sha(a.source_file.read_bytes()),license_file=lp.name,license_sha256=sha(license_bytes))
 writeobj(a.manifest,obj)
def review(a):
 obj=json.loads(a.manifest.read_text());r=next(x for x in obj['glyphs'] if int(x['cp'],16)==ord(a.char));p=entry_file(a.manifest.parent,r);b=unpack(p)
 req(r.get('donor') is not None,'supply and document a separately licensed donor or original optical design before review')
 if r.get('donor_kind'):
  lp=a.manifest.parent/r['license_file'];req(lp.parent==a.manifest.parent and sha(lp.read_bytes())==r['license_sha256'],'fallback license missing or changed')
 req(len(a.note.strip())>=4,'record a useful review reason')
 r.update(status='reviewed',review=a.note,png_sha256=sha(p.read_bytes()),bitmap_hex=b.hex(),tag='Datum12Own' if r.get('donor_kind')=='original' else ('Fusion12' if not r.get('donor_kind') and r.get('donor_hex')==b.hex() else 'Datum12R4'));writeobj(a.manifest,obj)
def main():
 ap=argparse.ArgumentParser(description=__doc__);sub=ap.add_subparsers(dest='cmd',required=True)
 p=sub.add_parser('stage');p.add_argument('--font',required=True,type=Path);p.add_argument('--fusion-zip',required=True,type=Path);p.add_argument('--chars',required=True);p.add_argument('--out',type=Path,required=True)
 p=sub.add_parser('register');p.add_argument('--manifest',type=Path,required=True);p.add_argument('--char',required=True);p.add_argument('--kind',choices=['native','original'],required=True);p.add_argument('--png',type=Path,required=True);p.add_argument('--label',required=True);p.add_argument('--reference',required=True);p.add_argument('--source-file',type=Path,required=True);p.add_argument('--license-file',type=Path,required=True)
 p=sub.add_parser('review');p.add_argument('--manifest',required=True,type=Path);p.add_argument('--char',required=True);p.add_argument('--note',required=True)
 p=sub.add_parser('apply');p.add_argument('--font',required=True,type=Path);p.add_argument('--manifest',default=HERE/'glyphs/glyphs.json',type=Path);p.add_argument('--output',required=True,type=Path);p.add_argument('--with-r4',action='store_true')
 a=ap.parse_args()
 if a.cmd=='stage':
  missing=stage(a);print('draft only; absent wide native donors:',missing);return
 if a.cmd=='register':register(a);return
 if a.cmd=='review':review(a);return
 print('total, added, changed:',apply(a.font,a.manifest,a.output,a.with_r4))
if __name__=='__main__':main()
