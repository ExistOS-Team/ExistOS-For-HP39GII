#!/usr/bin/env python3
"""Compare linked ARM926 filter instructions, not UI time or physical speed."""
from argparse import ArgumentParser
import json
from pathlib import Path
from calc import Calc, ENGINE, TEXT
from fatfs import FatFs
from unicorn import UC_HOOK_CODE

QUERIES = {
    'empty': [''],
    'single': list('abcsqiz'),
    'command': ['int','sqrt','solve','normalcdf','list2mat'],
    'mixed': ['ch','lc','jf','qh','jq','gc','ls'],
    'dense': ['xs','fb','jz','zs','gl','ws'],
    'miss': ['zzzz'],
}

def profile(elf):
    c=Calc(elf,volume=FatFs(),ui=True)
    steps=0
    def observe(*args):
        nonlocal steps
        steps+=1
    c.u.hook_add(UC_HOOK_CODE,observe)
    result=[]
    for group,queries in QUERIES.items():
        for cat in (0,1,7):
            for q in queries:
                c.u.mem_write(TEXT,q.encode()+b'\0')
                steps=0
                count=c.call(c.sym['_Z17calcCatalogFilterhPKcP18CalcCatalogMatchesi'],cat,TEXT,ENGINE,1024)
                result.append(dict(group=group,cat=cat,query=q,steps=steps,count=count))
    return result


def main():
    arg=ArgumentParser(description=__doc__)
    arg.add_argument('old',type=Path)
    arg.add_argument('new',type=Path)
    arg.add_argument('--out',type=Path,required=True)
    args=arg.parse_args()
    a,b=profile(args.old),profile(args.new)
    summary={}
    details=[]
    for p,q in zip(a,b):
        assert (p['group'],p['cat'],p['query'])==(q['group'],q['cat'],q['query'])
        details.append(dict(group=p['group'],cat=p['cat'],query=p['query'],
                            old=p['steps'],new=q['steps'],old_count=p['count'],new_count=q['count']))
    for group in QUERIES:
        details_group=[row for row in details if row['group']==group]
        old=sum(row['old'] for row in details_group)
        new=sum(row['new'] for row in details_group)
        summary[group]=dict(calls=len(details_group),old=old,new=new,pct=round(100*(new/old-1),3))
        print(group,summary[group])
    args.out.write_text(json.dumps(dict(old=str(args.old),new=str(args.new),summary=summary,details=details),indent=2)+'\n')

if __name__=='__main__':
    main()
