#!/usr/bin/env python3
"""Inventory C/C++ UI string and character atoms (source UI, not user documents).
Read-only by default. With --elf, verify the actual VROM rows/index and linked
vendor strings independently. No target execution, network, or hardware writes.
"""
from pathlib import Path
from bisect import bisect_right
from collections import defaultdict,Counter
import argparse,hashlib,json,re,struct,sys,subprocess
from native12 import read_tab
SOURCES={'.c','.cc','.cxx','.cpp','.h','.hh','.hpp','.hxx','.inc','.inl','.ipp','.def','.tcc','.s'}
TOKEN=re.compile(r'//[^\n]*|/\*[\s\S]*?\*/|(?:u8|u|U|L)?R"(?P<sep>[^ ()\\\t\r\n]{0,16})\((?P<raw>[\s\S]*?)\)(?P=sep)"|(?:u8|u|U|L)?"(?:\\[\s\S]|[^"\\])*"|(?:u8|u|U|L)?\'(?:\\[\s\S]|[^\'\\])*\'')
ESC=re.compile(r'\\(?:u([0-9A-Fa-f]{4})|U([0-9A-Fa-f]{8})|x([0-9A-Fa-f]+)|([0-7]{1,3})|([\s\S]))')
def hx(b):return hashlib.sha256(b).hexdigest()
def enc(t):
    return t.encode('utf-8','surrogateescape')
def unpack(m):
    if m['raw'] is not None:return enc(m['raw']),'str'
    t=m[0];q=t.index('"') if '"' in t and ('\'' not in t or t.index('"')<t.index('\'')) else t.index('\'')
    s=t[q+1:-1];out=bytearray();pos=0
    for e in ESC.finditer(s):
        out.extend(enc(s[pos:e.start()]));u,U,x,o,ch=e.groups()
        if u or U:
            z=int(u or U,16)
            if z>0x10ffff or 0xd800<=z<=0xdfff:raise ValueError('invalid universal character')
            out.extend(chr(z).encode())
        elif x or o:
            z=int(x,16) if x else int(o,8)
            if z>255 and t[:q] in ('L','u','U') and 0<=z<=0x10ffff:out.extend(chr(z).encode())
            elif z<=255:out.append(z)
            else:raise ValueError('ambiguous multibyte numeric escape')
        elif ch not in ('\n','\r'):out.extend(enc({'n':'\n','t':'\t','r':'\r','f':'\f','a':'\a','b':'\b','v':'\v'}.get(ch,ch)))
        pos=e.end()
    out.extend(enc(s[pos:]));return bytes(out),('str' if t[q]=='"' else 'char')
def literals(s):
    # Only adjacent string tokens separated by whitespace/comments concatenate.
    # Preserve original source line for every scalar; combine split UTF-8 bytes
    # across strings, excluding unrelated syntax/across-char adjacency.
    lineends=[i for i,c in enumerate(s) if c=='\n'];parts=[];last=0;firstline=1
    for m in TOKEN.finditer(s):
        sep=s[last:m.start()];wrap=re.sub(r'\\\r?\n','',sep)
        if parts and wrap.strip():
            yield firstline,b''.join(parts);parts=[]
        last=m.end()
        if m[0].startswith(('/',)):continue
        row=1+bisect_right(lineends,m.start());b,typ=unpack(m)
        if typ=='char':
            if parts:yield firstline,b''.join(parts);parts=[]
            yield row,b
        else:
            if not parts:firstline=row
            parts.append(b)
    if parts:yield firstline,b''.join(parts)
def runtime_tables(elf,rows):
    from elftools.elf.elffile import ELFFile
    with elf.open('rb') as f:
        e=ELFFile(f);s=e.get_section_by_name('.symtab')
        assert e['e_machine']=='EM_ARM' and e.little_endian and e.elfclass==32
        def blob(name):
            syms=s.get_symbol_by_name(name);assert syms and len(syms)==1,name
            sym=syms[0];sect=e.get_section(sym['st_shndx'])
            start=sym['st_value']-sect['sh_addr'];return sect.data()[start:start+sym['st_size']]
        bits=blob('_ZL12ui_font_rows')
        idx=blob('_ZN12_GLOBAL__N_1L6kPagesE');p=struct.unpack('<257H',idx[:514]);cps=sorted(rows)
        assert len(bits)==len(cps)*18 and len(idx) in (514+len(cps),515+len(cps)),(len(idx),len(cps))
        decoded=[page*256+l for page in range(256) for l in idx[514+p[page]:514+p[page+1]]]
        assert p[-1]==len(cps) and decoded==cps,'linked font lookup and source index differ'
        assert bits==b''.join(rows[c][0] for c in cps),'linked font bitmap and source differ'
        return dict(sha256=hx(elf.read_bytes()),index_entries=len(decoded),row_bytes=len(bits),row_sha256=hx(bits)), e.get_section_by_name('.rodata').data()
def selftest():
    # Syntax tests use literals generated at run time; never enter the firmware.
    s='"中"; /* "注" */ u8"\\xe7" /* join */ "\\xba\\xb2"; "\\u5b57"; R"tag(原"注)tag"; U\'\\U00020000\'; "\\345\\242\\236"; "\\\\u5b57"; // "假"\n "甲" + "乙"'
    e=[b.decode() for _,b in literals(s)]
    assert e==['中','纲','字','原"注','𠀀','增','\\u5b57','甲','乙'],e
    assert list(literals('"\\xe4" + "\\xb8\\xad"'))==[(1,b'\xe4'),(1,b'\xb8\xad')]
    assert list(literals('"// URL" "\\n" /* comment */ "d"'))==[(1,b'// URL\nd')]
def main():
    a=argparse.ArgumentParser(description=__doc__);a.add_argument('work',type=Path);a.add_argument('--font',type=Path);a.add_argument('--elf',type=Path,action='append',default=[]);a.add_argument('--json',action='store_true');a.add_argument('--missing-chars',action='store_true');a.add_argument('--selftest',action='store_true');opt=a.parse_args();selftest()
    w=opt.work.resolve();font=opt.font or w/'System/graphics/UIFontData.inc';rows=read_tab(font.read_text());use=defaultdict(set); orig={}; ignored={}; files=Counter();vendor={}; sections={}; link={}
    for elf in opt.elf:
        if str(elf) in sections:raise ValueError('duplicate ELF')
        link[str(elf)],sections[str(elf)]=runtime_tables(elf,rows)
    for root in ('System','OSLoader','Libs'):
        for p in sorted((w/root).rglob('*')):
            if not p.is_file() or p.suffix.lower() not in SOURCES:continue
            files[root]+=1;s=p.read_text('utf-8',errors='surrogateescape');rel=str(p.relative_to(w))
            # Avoid lexing the vendor dependency's hundreds of pure ASCII files unless
            # they actually contain Unicode or encoded Unicode candidate bytes.
            if s.isascii() and not re.search(r'\\(?:[uU]|x[c-fC-F][0-9a-fA-F]|[23][0-7]{2})',s):continue
            for line,b in literals(s):
                for piece in b.split(b'\0'):
                    raw=piece.lstrip(b'\x1f');t=raw.decode('utf8','surrogateescape')
                    cps={ord(c) for c in t if ord(c)>=128 and not 0xd800<=ord(c)<=0xdfff}
                    if not cps:continue
                    if root=='Libs':
                        # The unused multilingual upstream lexicon contains Japanese,
                        # Chinese and many other locales. Requiring every vendor string
                        # in the UI would waste the entire ROM budget. Exact linked text
                        # makes a new/reintroduced Chinese lexicon visible to this gate.
                        cjk=any(0x3400<=c<=0x9fff or 0x20000<=c<=0x323af for c in cps)
                        if cjk:
                            v=vendor.setdefault(rel,{'literals':0,'characters':set(),'linked':set()});v['literals']+=1;v['characters']|=cps
                            if len(raw)>=6 and any(raw+b'\0' in seg for seg in sections.values()):
                                v['linked'].add(t)
                                for cp in cps:use[cp].add(rel+':'+str(line)+' (identical text in linked image)');orig.setdefault(cp,t)
                        continue
                    # These parsers discard the UTF-8 signature; it is not screen text.
                    # Restrict source and operation: actual on-screen literals remain checked.
                    bom_read={'System/applications/user/python/PythonApp.cpp':'memcmp(owned,',
                              'System/applications/user/calc/CalcLabCsv.cpp':'memcmp(p,'}
                    if raw==b'\xef\xbb\xbf' and rel in bom_read and bom_read[rel] in s.splitlines()[line-1]:
                        ignored[rel+':'+str(line)]='UTF-8 input file signature';continue
                    # The narrow expression angle has its own phase-tested math renderer in
                    # CalcPretty + CalcApp. List it separately instead of diluting Han coverage.
                    if cps=={0x2221} and rel.startswith('System/applications/user/calc/') and p.suffix in ('.cpp','.inc','.h') and (
                            'kPolarAngle[]' in s.splitlines()[line-1] or 'polarSyntax=' in s.splitlines()[line-1] or 'emitStr(' in s.splitlines()[line-1]):
                        ignored[rel+':'+str(line)]='U+2221 textual Giac operator, Calc native math-ink face';continue
                    for cp in cps:use[cp].add(rel+':'+str(line));orig.setdefault(cp,t)
    # If the target later enables a vendor CJK locale, do not silently exempt it.
    for v in vendor.values():
        v['characters']=len(v['characters']);v['linked']=sorted(v['linked'])
    miss=sorted(set(use)-set(rows))
    packed=subprocess.run([sys.executable,'-B',str(w/'tools/ui-font/pack-catalog.py'),'--check'],capture_output=True,text=True)
    r11={}
    if (w/'System/applications/user/calc/CalcCatalogTextR11.inc').exists():
        for t in ('tools/ui-font/pack-catalog-r11.py','tools/catalog-pinyin/compact-r11.py'):
            run=subprocess.run([sys.executable,'-B',str(w/t),'--check'],capture_output=True,text=True)
            assert run.returncode==0,(t,run.stderr)
            r11[t]=run.stdout.strip()
    res=dict(r11_packed_catalogs=r11,table_sha256=hx(font.read_bytes()),core_count=len(rows),used_non_ascii=len(use),source_file_counts=files,missing={chr(c):sorted(use[c]) for c in miss},supplementary=[hex(c) for c in use if c>65535],missing_examples={chr(c):orig[c] for c in miss},non_rendered=ignored,vendor_lexicons=vendor,linked_tables=link,packed_catalog_reproduced=packed.returncode==0,scope='All native System and OSLoader C/C++/ASM literals incl. headers/inlines/packed catalog; vendored CJK locale tables checked separately, exact rodata strings when ELF supplied. User files and font packs are not UI strings.')
    if opt.missing_chars:print(''.join(map(chr,miss)));return
    print(json.dumps(res,ensure_ascii=False,indent=2) if opt.json else '%s glyphs; %s used; %s missing; %s firmware tables checked; catalog reproducible=%s'%(len(rows),len(use),len(miss),len(link),packed.returncode==0))
    if miss or packed.returncode or any(not any(b) for b,_ in rows.values()):raise SystemExit(1)
if __name__=='__main__':main()
