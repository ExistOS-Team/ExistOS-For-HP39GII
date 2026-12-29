#!/usr/bin/python3
"""Audit source-string coverage, append only missing pinned-Noto glyphs,
and retain editable PNG sources + manifest for a minimal UI release delta.

Run without --append for a read-only coverage check. For an audited release,
--baseline points at its preceding UIFontData.inc; --snapshot is the
editable folder under this tree. --from-snapshot regenerates the same new
glyphs without opening the licensed TTC. Existing glyph rows remain intact.
"""
from pathlib import Path
import argparse
import importlib.util
import json
import re

here=Path(__file__).resolve().parent
spec=importlib.util.spec_from_file_location("font_generate",here/"generate.py")
g=importlib.util.module_from_spec(spec);spec.loader.exec_module(g)
DEFAULT=here.parents[1]/"System/graphics/UIFontData.inc"
ROW=re.compile(r'^\s*\{((?:\s*0x[0-9a-fA-F]{2}\s*,){17}\s*0x[0-9a-fA-F]{2}\s*)\},\s*//\s*U\+([0-9A-F]+)\s+(\w+)\s*$',re.M)
SPLIT='static constexpr uint8_t ui_font_rows[][18] = {\n'

def parse(path):
    text=path.read_text(encoding='ascii')
    head,body=text.split(SPLIT)
    start=head.index("    0x")
    end=head.index("\n};",start)
    keys=[int(x,16) for x in re.findall(r'0x([a-fA-F0-9]+)',head[start:end])]
    rows={}
    for m in ROW.finditer(body):
        cp=int(m[2],16)
        assert cp not in rows
        rows[cp]=(m[0],bytes(int(v,16) for v in re.findall(r'0x([a-fA-F0-9]+)',m[1])),m[3])
    assert keys==sorted(rows) and len(keys)==len(set(keys))
    assert all(len(row[1])==18 for row in rows.values())
    return head,start,end,rows

def verify_snapshot(folder,baseline,missing):
    manifest=json.loads((folder/'glyphs.json').read_text())
    assert manifest['baseline_sha256']==g.sha(baseline) and manifest['source_sha256']==g.NOTO_SHA
    glyphs={int(row['cp'],16):row for row in manifest['glyphs']}
    assert set(glyphs)==set(missing),(set(missing)-set(glyphs),set(glyphs)-set(missing))
    output={}
    for cp,row in glyphs.items():
        png=folder/row['path']
        assert g.sha(png)==row['sha256']
        with g.Image.open(png) as im:out=g.pack(im)
        assert any(out) and out.hex()==row['bitmap_hex']
        output[cp]=out
    return output

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--system',type=Path,default=g.SOURCE/'System')
    p.add_argument('--font',type=Path,default=DEFAULT)
    p.add_argument('--baseline',type=Path)
    p.add_argument('--snapshot',type=Path)
    p.add_argument('--append',action='store_true')
    p.add_argument('--from-snapshot',action='store_true')
    a=p.parse_args()
    if a.append and not a.from_snapshot:
        p.error("Outline auto-append disabled. Audit omissions without --append, then use "
                "han12-native/native12.py stage, review and apply (see han12-native/README.zh.md). "
                "Historical --from-snapshot remains available for release reproduction.")
    _,_,_,current=parse(a.font)
    uses=g.utf_literals(a.system)
    missing=sorted(set(uses)-set(current))
    print(f'font {len(current)} glyphs; source literals {len(uses)}; missing {len(missing)}')
    for cp in missing:
        print(f'U+{cp:04X} {chr(cp)}:', ', '.join(sorted(uses[cp])))
    if a.baseline:
        head,start,end,old=parse(a.baseline)
        assert all(cp in current and old[cp][1]==current[cp][1] for cp in old), 'prior glyphs changed'
        needed=sorted(set(uses)-set(old))
        extra=set(current)-set(old)
        assert extra<=set(needed),'existing additions are not used by current System literals'
        print(f'unchanged baseline bitmaps {len(old)}, release delta {len(needed)} glyphs ({20*len(needed)} payload bytes)')
    else:
        if a.append or a.from_snapshot:
            p.error('write/restore requires an explicit audited --baseline')
        return int(bool(missing))
    if not a.append and not a.from_snapshot:
        if a.snapshot and a.snapshot.exists():
            data=verify_snapshot(a.snapshot,a.baseline,needed)
            assert all(cp in current and current[cp][1]==bitmap for cp,bitmap in data.items())
        return int(bool(missing))
    if not a.snapshot:
        p.error('write/restore requires --snapshot for editable provenance')
    if not needed:
        assert not missing
        return 0
    assert max(needed)<=0xffff,'do not widen the established uint16 codepoint table'
    if a.from_snapshot:
        bits=verify_snapshot(a.snapshot,a.baseline,needed)
    else:
        assert g.sha(g.NOTO)==g.NOTO_SHA,'installed Noto TTC differs from pinned audited source'
        font=g.ImageFont.truetype(g.NOTO,48,index=2)
        unknown=bytes(font.getmask(chr(0x10ffff)))
        a.snapshot.mkdir(parents=True,exist_ok=True)
        glyphs=[]
        bits={}
        for cp in needed:
            assert bytes(font.getmask(chr(cp)))!=unknown,f'Noto does not cover U+{cp:04X}'
            png=a.snapshot/f'U+{cp:04X}.png'
            image=g.raster_noto(cp,font)
            bitmap=g.pack(image)
            assert any(bitmap),f'Blank raster U+{cp:04X}'
            image.save(png)
            bits[cp]=bitmap
            glyphs.append(dict(cp=f'0x{cp:04x}',path=png.name,sha256=g.sha(png),
                               source='Noto Sans CJK SC Regular 2.004, TTC face 2',
                               bitmap_hex=bitmap.hex(),uses=sorted(uses[cp])))
        obj=dict(baseline_sha256=g.sha(a.baseline),source_sha256=g.NOTO_SHA,
                 source='Existing system Noto TTC (OFL-1.1); generate.py raster_noto + pack',
                 license='../OFL-Noto-Sans-CJK.txt',glyphs=glyphs)
        (a.snapshot/'glyphs.json').write_text(json.dumps(obj,ensure_ascii=False,indent=2)+'\n')
    rows={cp:row[0] for cp,row in old.items()}
    for cp,payload in bits.items():
        rows[cp]='    {'+', '.join(f'0x{b:02X}' for b in payload)+f'}}, // U+{cp:04X} Noto'
    head=head[:start]+'    '+', '.join(hex(cp) for cp in sorted(rows))+head[end:]
    a.font.write_text(head+SPLIT+'\n'.join(rows[cp] for cp in sorted(rows))+'\n};\n',encoding='ascii')
    _,_,_,final=parse(a.font)
    assert all(final[cp][1]==old[cp][1] for cp in old) and not (set(uses)-set(final))
    verify_snapshot(a.snapshot,a.baseline,needed)
    print(f'PASS {len(old)} old bitmaps identical, added {len(bits)} glyphs')
    return 0

if __name__=='__main__':
    raise SystemExit(main())
