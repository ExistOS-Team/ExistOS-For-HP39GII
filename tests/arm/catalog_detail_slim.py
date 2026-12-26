#!/usr/bin/env python3
"""Lossless packed detail strings + real ARM MATH/Completion performance.

Caller-provided buffer canaries, alternate callers (no shared state), invalid
indices, all current names and details; frozen 415-row prefix vs predecessor. Replay
physical UI keys and compare body pixels (the intentional footer refresh/
translation changes in the same firmware candidate are validated separately).
Counts executed ARM instructions and logical LCD commits, not hardware time.
"""
from argparse import ArgumentParser
from pathlib import Path
import hashlib,json,re
from calc import Calc, TEXT, SP
from fatfs import FatFs
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_SP
from studio_workflow_audit import hook_run,KEYS
from wrap_feedback import volume

KEYS.update(LOG=36,TAN=34,LN=35,ALPHA=56,COMMA=48)
SOURCE=Path(__file__).resolve().parents[2]/'System/applications/user/calc'

def expected(name):
    lines=(SOURCE/f'CalcCatalogZh{name}.h').read_text()
    rows=re.findall(r'^\s*"\\x1f"\s+(".*"),\s*//\s*\S+\s*$',lines,re.M)
    return [b'\x1f'+json.loads(v).encode('utf-8')+b'\0' for v in rows]
def symbol(c,query):
    return next(v for k,v in c.sym.items() if k.startswith(query))
def read(c,ptr):
    raw=bytes(c.u.mem_read(ptr,64))
    return raw.split(b'\0')[0]+b'\0'

def audit(base,new):
    details,names=expected('Detail'),expected('Names')
    from catalog_expansion_review import LEGACY_EXPECTED_ROWS, EXPECTED_ROWS
    assert len(details)==len(names)==EXPECTED_ROWS
    a,b=(Calc(x,volume=FatFs(),ui=True) for x in (base,new))
    f=symbol(a,'_Z19calcCatalogDetailZh')
    get=a.sym['_Z14calcCatalogGeti']
    assert a.call(get,LEGACY_EXPECTED_ROWS-1) and not a.call(get,LEGACY_EXPECTED_ROWS), 'expect frozen pre-R6 catalog'
    # Legacy archived revisions used either a returned ROM pointer or an explicit caller buffer.
    has_buf=any(n.startswith('_Z19calcCatalogDetailZh') and 'RA64_c' in n for n in a.sym)
    g=symbol(b,'_Z19calcCatalogDetailZh')
    fa=symbol(a,'_Z13calcCatalogZh')
    from catalog_abi import zh_name
    work=0; samples=[]; sp=[]; depths=[]
    def count(uc,*_):
        nonlocal work
        work+=1
        sp.append(uc.reg_read(UC_ARM_REG_SP))
    b.u.hook_add(UC_HOOK_CODE,count)
    for i,detail in enumerate(details):
        ptr=TEXT+4 if i%2==0 else TEXT+76
        alt=TEXT+76 if i%2==0 else TEXT+4
        b.u.mem_write(ptr-4,b'\xa5'*72)
        old=bytes(b.u.mem_read(alt-4,72))
        work=0;sp.clear()
        ret=b.call(g,i,ptr)
        assert ret==ptr and read(b,ret)==detail
        samples.append(work);depths.append(SP-128-min(sp))
        assert bytes(b.u.mem_read(ptr-4,4))==b'\xa5'*4
        assert bytes(b.u.mem_read(ptr+len(detail),68-len(detail)))==b'\xa5'*(68-len(detail)),i
        assert bytes(b.u.mem_read(alt-4,72))==old,i
        assert zh_name(b,i).encode()+b"\0"==names[i],i
        if i<LEGACY_EXPECTED_ROWS:
            oldptr=a.call(f,i,ptr) if has_buf else a.call(f,i)
            assert read(a,oldptr)==detail and read(a,a.call(fa,i))==names[i],i
    for i in (-1,EXPECTED_ROWS,1024):
        b.u.mem_write(TEXT,b'\xa5'*72)
        assert b.call(g,i&0xffffffff,TEXT+4)==TEXT+4
        assert bytes(b.u.mem_read(TEXT,72))==b'\xa5'*4+b'\0'+b'\xa5'*67
    print('PASS',len(details),'names/details match source; entire predecessor prefix identical;',
          'max output',max(map(len,details)),'bytes; no cross-buffer changes')
    return {'rows':len(details),'max_bytes':max(map(len,details)),'decode_instruction_min':min(samples),
            'decode_instruction_max':max(samples),'decode_instruction_mean':sum(samples)/len(samples),
            'decoder_max_stack_below_call_sp':max(depths)}

ROUTES={
    'math_browse':'MATH DOWN DOWN DOWN DOWN DOWN UP UP RIGHT DOWN F6',
    'completion_empty':'SH F6 DOWN DOWN DOWN DOWN DOWN UP RIGHT LEFT F6',
    'completion_prefix':'ALPHA TIMES LOG SH F6 DOWN UP F6',
}
def profile(base,new):
    out={}
    for lang in (0,1):
        for name,route in ROUTES.items():
            seq=route.split()
            x,y=[hook_run(elf,lang,False,seq,volume(lang,False)) for elf in (base,new)]
            # Other changes may intentionally move the footer labels / rail.
            rows=[]
            for a,b in zip(x,y):
                ha,hb=[hashlib.sha256(t['frame'][:112*128]).hexdigest() for t in (a,b)]
                assert ha==hb,(lang,name,a['key'])
                rows.append({'key':a['key'],'base':a['instructions'],'new':b['instructions'],
                             'base_pixels':a['pixels'],'new_pixels':b['pixels'],'body_sha256':ha})
            k=f'{lang}/{name}'
            old=sum(t['instructions'] for t in x)
            cur=sum(t['instructions'] for t in y)
            out[k]={'old':old,'new':cur,'delta_pct':100*(cur/old-1),'frames':rows}
            print(k,old,cur,f'{100*(cur/old-1):+.3f}%','body exact',flush=True)
    return out

if __name__=='__main__':
    p=ArgumentParser(description=__doc__)
    p.add_argument('base',type=Path)
    p.add_argument('new',type=Path)
    p.add_argument('--out',type=Path,required=True)
    p.add_argument('--details-only',action='store_true',help='Audit all current rows and previous prefix; R6 picker frames use their separate 450-row replay gate.')
    a=p.parse_args()
    r={'base_elf_sha256':hashlib.sha256(a.base.read_bytes()).hexdigest(),
       'new_elf_sha256':hashlib.sha256(a.new.read_bytes()).hexdigest(),
       'details':audit(a.base,a.new),'ui':None if a.details_only else profile(a.base,a.new)}
    assert r['new_elf_sha256']==hashlib.sha256(a.new.read_bytes()).hexdigest(),'candidate changed during replay'
    a.out.write_text(json.dumps(r,indent=2)+'\n')
