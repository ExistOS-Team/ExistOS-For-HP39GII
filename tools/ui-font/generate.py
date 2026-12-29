#!/usr/bin/python3
"""Generate compact OFL 1.1 font data from pinned editable Ark Pixel PNG files."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
from PIL import Image, ImageDraw, ImageFont

PIN = 'e96b09037c98bd8e33f4a7622074d53b8682512d'
NOTO_SHA = 'b76b0433203017ca80401b2ee0dd69350349871c4b19d504c34dbdd80541690a'
NOTO = Path('/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc')
OFL = '3ab41567e68e3988ba1ef16dd2644eca95ca5648ea12e7d46e6287fc0bbe5aee'
# Tokenization prevents comment-only Chinese from consuming the font budget.
LEX = re.compile(r'//[^\n]*|/\*[\s\S]*?\*/|R"(?P<d>[^ ()\\\t\r\n]{0,16})\([\s\S]*?\)(?P=d)"|"(?:[^"\\]|\\[\s\S])*"|\'(?:[^\'\\]|\\[\s\S])*\'')
SOURCE = Path(__file__).resolve().parents[2]
REGEX = re.compile(r'^([0-9A-F]{4,6})(?: ([a-z_,]+))?$')


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def utf_literals(system):
    uses = {}
    for file in sorted(system.rglob('*')):
        if file.suffix not in ('.c', '.cpp', '.h', '.hh', '.hpp'): continue
        text = file.read_text(encoding='utf-8', errors='surrogateescape')
        for m in LEX.finditer(text):
            token = m.group()
            if token.startswith(('"', 'R"')) and not re.search(r'[\ud800-\udfff]', token):
                for escape in re.finditer(r'(?<!\\)\\(?:u([0-9a-fA-F]{4})|U([0-9a-fA-F]{8}))', token):
                    v = int(escape.group(1) or escape.group(2), 16)
                    if v >= 128 and v <= 0x10ffff and not 0xd800 <= v <= 0xdfff:
                        uses.setdefault(v, set()).add(str(file.relative_to(system)))
                for ch in token:
                    if ord(ch)>=128:
                        uses.setdefault(ord(ch), set()).add(str(file.relative_to(system)))
    return uses


def raster_noto(cp, font):
    box = font.getbbox(chr(cp))
    w, h = box[2]-box[0], box[3]-box[1]
    # 4x supersampling. Preserve stroke proportions and inset on 12px cell.
    stamp = Image.new('L', (w,h))
    ImageDraw.Draw(stamp).text((-box[0],-box[1]),chr(cp),font=font,fill=255)
    stamp.thumbnail((44,44), Image.Resampling.BOX)
    canvas=Image.new('L',(48,48))
    canvas.paste(stamp,((48-stamp.width)//2,(48-stamp.height)//2))
    alpha=canvas.resize((12,12),Image.Resampling.BOX).point(lambda x: 255 if x>=76 else 0)
    result=Image.new('RGBA',(12,12))
    result.putalpha(alpha)
    return result


def pack(im):
    assert im.size == (12,12), im
    plane = im.convert('RGBA').getchannel('A')
    alpha = list(plane.get_flattened_data() if hasattr(plane, 'get_flattened_data') else plane.getdata())
    assert set(alpha)<= {0,255}
    return bytes(sum((alpha[n+j]!=0) << (7-j) for j in range(8)) for n in range(0,144,8))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--system', type=Path, default=SOURCE/'System', help='System source tree to scan')
    p.add_argument('--ark', type=Path, required=True,
                   help='unmodified pinned Ark Pixel checkout or prepared --editable snapshot')
    p.add_argument('--output', type=Path, default=SOURCE/'System/graphics/UIFontData.inc')
    p.add_argument('--editable', type=Path, help='copy only selected editable PNGs, OFL and hashes')
    p.add_argument('--strings', help='extra characters for local research; not used for the production core')
    p.add_argument('--retain-snapshot', action='store_true',
                   help='keep previous audited core characters for text-viewer compatibility')
    p.add_argument('--noto', type=Path, default=NOTO, help='pinned TTC used only for native font gaps')
    args = p.parse_args()
    snapshot = None
    assert sha(args.ark/'LICENSE-OFL') == OFL
    if (args.ark/'.git').exists():
        for argv in (['rev-parse','HEAD'], ['status','--porcelain','--untracked-files=no']):
            result = subprocess.check_output(['git','-C',args.ark,*argv], text=True).strip()
            assert result == (PIN if argv[0]=='rev-parse' else ''), result
    else:
        manifest = json.loads((args.ark/'glyphs.json').read_text())
        snapshot = {int(row['cp'],16):row for row in manifest['glyphs']}
        assert manifest['commit'] == PIN
        for row in manifest['glyphs']:
            assert sha(args.ark/row['path']) == row['sha256'], row
    prefix = args.ark/'assets/glyphs/12/cmap'
    uses = utf_literals(args.system)
    if args.retain_snapshot:
        if snapshot is None:
            p.error('--retain-snapshot needs an editable snapshot with hashes')
        for cp in snapshot:
            uses.setdefault(cp, {'retained from the audited font'})
    if args.strings:
        for ch in args.strings:
            if ord(ch)>=128: uses.setdefault(ord(ch), {'local research'})
    paths = {}
    for fn in sorted(prefix.rglob('*.png')):
        m = REGEX.fullmatch(fn.stem)
        if not m or fn.relative_to(prefix).parts[0] not in ('common', 'monospaced'): continue
        cp = int(m[1],16)
        if cp not in uses: continue
        if m[2] and 'zh_hans' not in m[2].split(','): continue
        priority = (bool(m[2]), fn.relative_to(prefix).parts[0] == 'common')
        if cp in paths:
            assert priority != paths[cp][0], (paths[cp], fn)
            if priority < paths[cp][0]: continue
        paths[cp] = (priority,fn)
    missing = sorted(uses.keys()-paths.keys())
    noto_font = noto_cover = None
    if snapshot is None and missing:
        assert sha(args.noto) == NOTO_SHA, 'Noto fallback TTC differs from audited input'
        noto_font = ImageFont.truetype(args.noto,48,index=2)
        noto_cover = noto_font.getmask(chr(0x10ffff)).tobytes() if hasattr(noto_font.getmask('啊'),'tobytes') else bytes(noto_font.getmask(chr(0x10ffff)))
    for cp in missing:
        if snapshot is not None:
            if cp not in snapshot or snapshot[cp]['source'] != 'Noto':
                p.error(f'Snapshot missing U+{cp:04X} {chr(cp)}')
            paths[cp] = (None, args.ark/snapshot[cp]['path'])
        elif bytes(noto_font.getmask(chr(cp))) == noto_cover:
            p.error(f'Neither audited font covers U+{cp:04X} {chr(cp)}')
        else:
            paths[cp] = (None, None)
    table = sorted(paths)
    typ = 'uint16_t' if all(cp<=0xffff for cp in table) else 'uint32_t'
    data = ['// Generated by tools/ui-font/generate.py; do not modify.',
            '// Copyright (c) 2021 TakWolf; fallback copyright 2014-2021 Adobe.',
            '// Font software: SIL OFL-1.1; see tools/ui-font/OFL-Noto-Sans-CJK.txt.',
            '// Derived bitmap font: ExistOS Datum 12. See tools/ui-font/OFL.txt.',
            'static constexpr '+typ+' ui_font_codepoints[] = {',
            '    '+', '.join(hex(cp) for cp in table), '};',
            'static constexpr uint8_t ui_font_rows[][18] = {']
    entries=[]
    for cp in table:
        flag,fn=paths[cp]
        source = 'Noto' if flag is None else 'Ark'
        if fn:
            with Image.open(fn) as image:
                dotmap = image.convert('RGBA')
            rel=fn.relative_to(args.ark)
        else:
            dotmap=raster_noto(cp,noto_font)
            rel=Path(f'noto-raster/U+{cp:04X}.png')
        if dotmap.size == (6,12):
            full = Image.new("RGBA",(12,12)); full.paste(dotmap,(3,0)); dotmap=full
        data.append('    {'+', '.join(f'0x{b:02X}' for b in pack(dotmap))+f'}}, // U+{cp:04X} {source}')
        if args.editable:
            dst=args.editable/rel
            dst.parent.mkdir(parents=True,exist_ok=True)
            if fn: shutil.copy2(fn,dst)
            else: dotmap.save(dst)
            entries.append(dict(cp=hex(cp),path=rel.as_posix(),sha256=sha(dst),source=source,uses=sorted(uses[cp])))
    args.output.write_text('\n'.join(data+['};','']), encoding='ascii')
    if args.editable:
        args.editable.mkdir(parents=True,exist_ok=True)
        shutil.copy2(args.ark/'LICENSE-OFL',args.editable/'LICENSE-OFL')
        shutil.copy2(SOURCE/'tools/ui-font/OFL-Noto-Sans-CJK.txt',args.editable/'OFL-Noto-Sans-CJK.txt')
        (args.editable/'glyphs.json').write_text(json.dumps(dict(commit=PIN,glyphs=entries),indent=2)+'\n')
    print(f'ExistOS Datum 12: {len(table)} glyphs, {len(table)*(18+(2 if typ=="uint16_t" else 4))} bytes core data')

if __name__=='__main__':
    main()
