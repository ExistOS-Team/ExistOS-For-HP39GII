#!/usr/bin/env python3
"""Validate and profile the linked, packed MATH autocomplete range ABI."""
import argparse
from pathlib import Path

from unicorn import UC_HOOK_CODE

from calc import Calc, TEXT
from fatfs import FatFs


def verify(elf):
    c=Calc(elf, volume=FatFs(), ui=True)
    sym=c.sym
    prefix=sym['_Z27calcCatalogCompletionPrefixPKcj']
    completion_id=sym['_Z23calcCatalogCompletionIdj']
    get=sym['_Z14calcCatalogGeti']
    inventory=[]
    # Some firmware configurations garbage-collect calcCatalogTotalCount(),
    # but the public catalog getter remains linked for the UI.
    for i in range(1024):
        entry=c.call(get,i)
        if not entry:
            break
        name=c.read32(entry)
        raw=bytes(c.u.mem_read(name,64)).split(b'\0',1)[0]
        inventory.append((raw.lower(),i))
    total=len(inventory)
    assert 255<total<1024
    inventory.sort()
    got=[c.call(completion_id,i) for i in range(total)]
    assert got==[i for _,i in inventory]
    assert c.call(completion_id,total)==0xffffffff

    queries={b'',b'ZZZZZ',b'@@',b'a\x00b',b'log',b'point',b'listmat',b'list2',b'normal_',b'count_',b'rowSW',b'sq',b'a'*48}
    for name,_ in inventory:
        queries.update(name[:i] for i in range(1,len(name)+1))
    for q in sorted(queries):
        c.u.mem_write(TEXT,q+b'\xa5\xff')
        packed=c.call(prefix,TEXT,len(q))
        begin,count=packed&0xffff,packed>>16
        want=[i for name,i in inventory if q and name.startswith(q.lower())]
        assert got[begin:begin+count]==want and count==len(want),(q,begin,count,want)
    assert not (c.call(prefix,0,3)>>16)

    model_steps=0
    def tick(*_):
        nonlocal model_steps
        model_steps+=1
    c.u.hook_add(UC_HOOK_CODE,tick)
    c.u.ctl_flush_tb()  # previously validated calls may be in Unicorn cache
    for q in (b'',b'a',b's',b'sq',b'SQRT',b'normal_',b'count_',b'list2',b'transpose',b'zzzzz',b'a'*48):
        c.u.mem_write(TEXT,q+b'\xa5\xff')
        model_steps=0
        value=c.call(prefix,TEXT,len(q))
        assert model_steps>0,(q,model_steps)
        print(q.decode() or '(empty)',model_steps,'ARM instructions',value>>16,'hits')
    print(f'PASS {elf}: {len(queries)} literal prefixes, {total} rows, all sorted 16-bit ordinals match oracle')


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    verify(p.parse_args().elf)
