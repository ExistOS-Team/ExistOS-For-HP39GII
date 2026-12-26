#!/usr/bin/env python3
"""Regenerate/verify only the pinned v1.28.0 HP39 FIRST predicate.

Pass one parse.c.obj per compiler (10 and 14, both HP39_FAST_PARSE=ON,
HP39_SCRIPT_CORE=OFF).  The release path uses checked-in, not host-generated,
code. Derivation refuses nullable leading children or grammar cycles.
"""
from pathlib import Path
import argparse
from elftools.elf.elffile import ELFFile
from collections import Counter
from functools import lru_cache
import struct
def decode(p):
    with p.open('rb') as f:
        e=ELFFile(f)
        a,d,o,h=[e.get_section_by_name('.rodata.'+k).data() for k in ('rule_act_table','rule_arg_combined_table','rule_arg_offset_table','hp39_first_token')]
    d=list(struct.unpack('<%dH'%(len(d)//2),d))
    pos=0;L=[]
    for i,x in enumerate(a):
        n=1+(x&1)if x&48==48 else x&15
        if x==0:assert n==o[i]==0
        else: assert o[i]==pos%256
        L.append(d[pos:pos+n]);pos+=n
    assert pos==len(d)
    assert len(a)==len(h)==len(o) and all(v>>12 in (1,2,3) for v in d)
    refs={v&4095 for v in d if v>>12>=2}
    assert all(L[i] and (L[i][0]>>12)!=3 for i in refs)
    @lru_cache(None)
    def first(i):
        opts=L[i]if a[i]&48==16 else L[i][:1]
        r=frozenset()
        for z in opts:
            j=z&4095
            if z>>12==1:r=r|{j}
            else:assert z>>12==2;r=r|first(j)
        assert r and min(r)>0 and max(r)<128
        return r
    rows=[first(i)if i in refs else frozenset()for i in range(len(a))]
    for i,t in enumerate(h):
        if 0<t<128 and i in refs:assert rows[i]=={t}
    masks=list(dict.fromkeys(r for r in rows if len(r)>1))
    classes=list(dict.fromkeys(sum((t in r)<<i for i,r in enumerate(masks))for t in range(128)))
    print('TABLE',p,len(a),len(d),len(refs),len(set(rows)),len(masks),len(classes),Counter(len(r)for r in rows))

    return rows,masks

def code(left,right):
    rows,masks=decode(left)
    assert (rows,masks)==decode(right)
    assert len(rows)==163
    lookup=[sum((token in r)<<i for i,r in enumerate(masks))for token in range(128)]
    classes=list(dict.fromkeys(lookup))
    assert len(classes)<=32
    ids=[classes.index(x)for x in lookup]
    allow=[sum(((x>>i)&1)<<j for j,x in enumerate(classes))for i in range(len(masks))]
    rule=[0 if not r else next(iter(r)) if len(r)==1 else masks.index(r)+128 for r in rows]
    assert max(rule)<256
    for i,k in enumerate(rule):
        for t in range(128):
            if k:assert (t in rows[i])==(k==t if k<128 else bool((allow[k-128]>>ids[t])&1))
    arr=lambda l,n: ',\n'.join('    '+', '.join(l[i:i+n])for i in range(0,len(l),n))
    # A 16-byte membership bitmap per FIRST set. One ordinary byte lookup
    # replaces a switch over whole predicate bodies. No runtime initialization.
    bank=[sum((j*8+b in m)<<b for b in range(8)) for m in masks for j in range(16)]
    for i,m in enumerate(masks):
        for t in range(128):
            assert bool(bank[i*16+t//8] & (1<<(t%8))) == (t in m)
    funcs=['static const uint8_t hp39_first_bits[] = {',arr(list(map(str,bank)),16),'};',
           'static __attribute__((noinline)) bool hp39_first_member(unsigned id, unsigned k) {',
           '    if (id-128u >= %du) return true;'%len(masks),
           '    return k<128u && (hp39_first_bits[(id-128u)*16u+(k>>3)] & (1u<<(k&7u)));','}']
    def expr(r):
        groups=[]
        q=sorted(r)
        while q:
            low=q[0];sub=[z for z in q if z<low+32];q=q[len(sub):]
            if len(sub)==1:groups.append('(k == %d)'%low)
            elif len(sub)==sub[-1]-low+1:groups.append('((k - %du) <= %du)'%(low,len(sub)-1))
            else:groups.append('((k - %du) < 32u && ((0x%08xu >> (k - %du)) & 1u))'%(low,sum(1<<(z-low)for z in sub),low))
        return ' || '.join(groups)
    old=['static __attribute__((noinline)) bool hp39_first_member(unsigned id, unsigned k) {','    switch (id) {']+['        case %d: return %s;'%(128+i,expr(r)) for i,r in enumerate(masks)]+['        default: return true;','    }','}']
    funcs=['#if defined(__GNUC__) && __GNUC__ >= 14']+funcs+['#else']+old+['#endif']
    return '\n'.join(funcs)+'\n'+'static const uint8_t hp39_first_token[] = {\n'+arr(list(map(str,rule)),16)+'\n};\n'+\
      '_Static_assert(MP_ARRAY_SIZE(rule_act_table) == MP_ARRAY_SIZE(hp39_first_token), "regenerate HP39 first sets");\n'

if __name__=='__main__':
    if not __debug__:
        raise SystemExit("Please enable Python assertions")
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('gcc10',type=Path)
    parser.add_argument('gcc14',type=Path)
    parser.add_argument('--output',type=Path,help='new, non-existent output file; default compares with the pinned source')
    args=parser.parse_args()
    table=code(args.gcc10,args.gcc14)
    if args.output:
        with args.output.open('x') as f:f.write(table)
    else:
        src=Path(__file__).resolve().parents[1]/'System/third_party/micropython/hp39_first.inc'
        assert src.read_text()==table,'FIRST set mismatch; regenerate and review'
        print('PASS',src)

