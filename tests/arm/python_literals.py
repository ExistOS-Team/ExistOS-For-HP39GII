"""Ensure MicroPython's ROM vocabulary and keyword order survive section layout changes."""
import argparse
import hashlib
from pathlib import Path

from elftools.elf.elffile import ELFFile
from calc import Calc


def vocabulary(path):
    c=Calc(path)
    c.call(c.sym['qstr_init'])
    with path.open('rb') as f:
        symbols=ELFFile(f).get_section_by_name('.symtab')
        n=symbols.get_symbol_by_name('tok_kw')[0]['st_size']//4
    words=[]
    pages=set()
    for suffix in ('_static',''):
        pool=c.sym['mp_qstr_const_pool'+suffix]
        assert c.read32(pool+4)==(len(words) | (0 if suffix else 1<<31))
        length=c.read32(pool+12)
        lengths=c.read32(pool+16)
        start=len(words)
        for j in range(length):
            index=len(words)
            addr=c.read32(pool+20+4*j)
            size=c.u.mem_read(lengths+j,1)[0]
            text=bytes(c.u.mem_read(addr,size+1))
            assert text[-1]==0
            assert c.call(c.sym['qstr_len'],index)==size
            assert c.call(c.sym['qstr_str'],index)==addr
            if index:
                assert c.call(c.sym['qstr_find_strn'],addr,size)==index
            pages.update(range(addr>>10,((addr+size)>>10)+1))
            words.append(text[:-1])
        if not suffix:
            assert sorted(words[start:])==words[start:]
    keywords=[]
    kpages=set()
    for i in range(n):
        addr=c.read32(c.sym['tok_kw']+4*i)
        text=bytes(c.u.mem_read(addr,24)).split(b'\0',1)[0]
        assert 0<len(text)<24
        kpages.update(range(addr>>10,((addr+len(text))>>10)+1))
        keywords.append(text)
    assert sorted(set(keywords))==keywords
    assert words[:2]==[b'',b''] and len(set(words))==len(words)-1
    for label,members,touched in [('qstr',words,pages),('keyword',keywords,kpages)]:
        print(label,'count',len(members),'1 KiB pages',len(touched),
              hashlib.sha256(b'\0'.join(members)).hexdigest())
    return (words,keywords),(len(pages),len(kpages))


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('elf',type=Path)
    parser.add_argument('--baseline',type=Path)
    parser.add_argument('--compact',action='store_true')
    args=parser.parse_args()
    items,coverage=vocabulary(args.elf)
    if args.baseline:
        reference,old=vocabulary(args.baseline)
        assert items==reference
        print('PASS all QSTR bytes, IDs and keyword order')
    if args.compact:
        assert coverage[0]<=4 and coverage[1]<=2,coverage
        print('PASS compact token pages')
