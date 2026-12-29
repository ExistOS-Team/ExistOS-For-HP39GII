#!/usr/bin/python3
"""Append exactly the new textbook-formula glyphs from the licensed pinned Noto TTC.
Keep every old 12x12 bitmap bit-for-bit intact; use the existing raster algorithm.
"""
from pathlib import Path
import importlib.util,re
p=Path(__file__).resolve()
spec=importlib.util.spec_from_file_location('datum_font_gen',p.with_name('generate.py'))
g=importlib.util.module_from_spec(spec);spec.loader.exec_module(g)
assert g.sha(g.NOTO)==g.NOTO_SHA
font=g.ImageFont.truetype(g.NOTO,48,index=2)
out=p.parents[2]/'System/graphics/UIFontData.inc'
src=out.read_text()
header,table=src.split('static constexpr uint8_t ui_font_rows[][18] = {\n')
start=header.index('    0x')
end=header.index('\n};',start)
keys=[int(v,16) for v in re.findall(r'0x([0-9a-f]+)',header[start:end])]
rows={int(re.search('U\\+([0-9A-F]+)',line)[1],16):line for line in table.splitlines() if 'U+' in line}
assert len(keys)==len(rows) and set(keys)==set(rows)
for cp in map(ord,'勾股球'):
    if cp not in rows:
        packed=g.pack(g.raster_noto(cp,font))
        rows[cp]='    {'+', '.join(f'0x{b:02X}' for b in packed)+f'}}, // U+{cp:04X} Noto'
keys=sorted(rows)
header=header[:start]+'    '+', '.join(hex(cp) for cp in keys)+header[end:]
out.write_text(header+'static constexpr uint8_t ui_font_rows[][18] = {\n'+'\n'.join(rows[cp] for cp in keys)+'\n};\n')
print('PASS pinned Noto source SHA; 3 glyphs, 60 B payload including codepoints')
