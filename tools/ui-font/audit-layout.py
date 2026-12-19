#!/usr/bin/env python3
"""Catch obvious mixed CJK 8px draw calls and stale translation arrays.

Dynamic labels cannot be inferred from calls in C++; test their containing
bands separately. Report file and line for simple direct violations.
"""
import argparse
from pathlib import Path
import re

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('files', type=Path, nargs='*')
args = parser.parse_args()
system = Path(__file__).resolve().parents[2] / 'System'
files = args.files or [p for p in system.rglob('*') if p.suffix in ('.c','.cpp','.h')]
token = re.compile(r'//[^\n]*|/\*[\s\S]*?\*/|"(?:[^"\\]|\\[\s\S])*"|\'(?:[^\'\\]|\\[\s\S])*\'')
errors = 0
for file in files:
    raw = file.read_text(encoding='utf-8', errors='replace')
    def mask(m):
        return ''.join('\n' if c == '\n' else ' ' for c in m[0])
    source = token.sub(lambda m: mask(m) if m[0].startswith('/') else m[0], raw)
    code = token.sub(mask, source)
    def error(pos, desc):
        global errors
        print(f'{file}:{raw.count(chr(10), 0, pos)+1}: {desc}')
        errors += 1
    for m in re.finditer(r'\bUI_TR\s*\(\s*UI_TR\s*\(',code):
        error(m.start(), 'nested UI_TR')
    for m in re.finditer(r'\bstatic\s+(?:const\s+)?char\s+\*[^;]+?=\s*\{[^;]+?\};',code,re.S):
        if re.search(r'\bUI_TR\s*\(',m[0]):
            error(m.start(), 'runtime translation stored in static array')
    for m in re.finditer(r'\bdraw_text_(raw|clipped|centered)\s*\(',code):
        depth=0
        start=m.end()
        params=[]
        for tok in re.finditer(r'[(),]',code[start:]):
            ch=tok[0]
            pos=start+tok.start()
            if ch==')' and depth==0:
                params.append(source[prev if params else start:pos].strip())
                break
            if ch==',' and depth==0:
                params.append(source[prev if params else start:pos].strip())
                prev=pos+1
            if ch=='(': depth+=1
            if ch==')': depth-=1
        size=2 if m[1]=='raw' else 3
        if len(params)>size and re.fullmatch(r'8[uU]?',params[size]) and re.search(r'\bUI_TR\s*\(|\bUI_UTF8_MARK\b|[\u3000-\u9fff]',params[-1]):
            error(m.start(), 'CJK label is explicitly painted in 8px line')
raise SystemExit(bool(errors))
