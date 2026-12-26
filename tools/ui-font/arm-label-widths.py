#!/usr/bin/env python3
"""Prove linked UI glyphs and that a critical label fits its actual slot.
TSV columns: id, lang, text, usable_px, face_px. lang=zh supplies UI_TR's
UTF-8 sentinel. Slot width is the true available width after margins.
Compare bounded and centered draws to the full linked raw label, in
addition to exact UIFontMeasure and non-null glyphs. No firmware writes.
"""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import struct
from calc import Calc, FatFs, ENGINE

OBJ,FB,TEXT=ENGINE+128,0x4100000,0x4200000
RAW='_ZN10UI_Display13draw_text_rawEiihhsPKc'
CLIP='_ZN10UI_Display17draw_text_clippedEiiihhsPKc'
CENTER='_ZN10UI_Display18draw_text_centeredEiiihhsPKc'
FRAME=128*127

def verify(elf,manifest,additions=None):
    c=Calc(elf,volume=FatFs(),ui=True)
    u=c.u
    u.mem_map(FB,0x4000)
    u.mem_map(TEXT,4096)
    glyph=next(v for k,v in c.sym.items() if k.startswith('_Z15UIFontCoreGlyph'))
    measure=next(v for k,v in c.sym.items() if k.startswith('_Z13UIFontMeasure'))
    def addr(cp):return c.call(glyph,cp)
    if additions:
        for g in additions['glyphs']:
            cp=int(g['cp'],16)
            p=addr(cp)
            assert p and bytes(u.mem_read(p,18)).hex()==g['bitmap_hex'],(g,hex(p))
        print('linked bitmap payload equal:',len(additions['glyphs']),flush=True)
    records=[]
    clear=b'\xff'*FRAME
    for r in manifest:
        text=r['text']
        width,face=int(r['usable_px']),int(r['face_px'])
        assert 0<width<=248 and face in (8,12,16) and text and len(text.encode())<512,r
        for cp in set(map(ord,text)):
            if cp>=128:
                assert addr(cp),(r,f'missing U+{cp:04X}')
        raw=('\x1f' if r['lang']=='zh' else '')+text
        u.mem_write(TEXT,raw.encode()+b'\0')
        start=TEXT+(r['lang']=='zh')
        expected=sum(12 if ord(v)>=128 else 8 if face==16 else 6 for v in text)
        measured=c.call(measure,start,face,0x7ffffff0)
        assert measured==expected and measured<=width,(r,measured,expected)
        assert r['lang']!='zh' or face>=12,r
        def draw(name,x,bounded):
            u.mem_write(FB,clear)
            u.mem_write(OBJ,struct.pack('<I?3x12iI',FB,False,256,127,128,
                          1,256,127,-1,-1,0,0,255,126,0))
            if bounded:
                c.call(c.sym[name],OBJ,x,30,width,stack=struct.pack('<IIII',face,0,0xffffffff,TEXT))
            else:
                c.call(c.sym[name],OBJ,x,30,face,stack=struct.pack('<III',0,0xffffffff,TEXT))
            return bytes(u.mem_read(FB,FRAME))
        actual=draw(CLIP,8,True)
        assert actual==draw(RAW,8,False) and actual!=clear,(r,'clipped')
        centered=draw(CENTER,8,True)
        assert centered==draw(RAW,8+(width-measured)//2,False),(r,'centered')
        records.append((r['id'],r['lang'],measured,width,width-measured,text))
    print(elf,hashlib.sha256(elf.read_bytes()).hexdigest(),
          f'PASS {len(records)} width+linked raw/clipped/centered pixel pairs',flush=True)
    for id,lang,got,avail,left,text in records:
        print(id,lang,got,avail,left,text,sep='\t',flush=True)
    return records

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path,nargs='+')
    p.add_argument('--manifest',type=Path,required=True)
    p.add_argument('--new-glyphs',type=Path)
    a=p.parse_args()
    with a.manifest.open(encoding='utf-8') as f:
        rows=list(csv.DictReader(f,delimiter='\t'))
    additions=json.loads(a.new_glyphs.read_text()) if a.new_glyphs else None
    for elf in a.elf:verify(elf,rows,additions)
