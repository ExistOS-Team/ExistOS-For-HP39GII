#!/usr/bin/env python3
"""Exercise calcCatalogFilter and row access against an independent linear oracle."""
from argparse import ArgumentParser
from collections import defaultdict
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

ALIASES={'ceiling':'ceil', 'transpose':'tran', 'eigenvalues':'eigenvals'}

DRIVER = r"""
#include "CalcCatalog.h"
#include <iostream>
#include <string>
int main() {
    int cat, cap;
    std::string query;
    while (std::cin>>cat>>cap>>query) {
        CalcCatalogMatches matches;
        const int n=calcCatalogFilter(cat,query=="!" ? "" : query.c_str(),&matches,cap);
        for (int i=0;i<n;++i) {
            const auto *e=calcCatalogGet(matches[i]);
            if (!e) return 1;
            std::cout<<e->name<<' ';
        }
        std::cout<<'\n';
    }
}
"""


def inventory(source):
    base = source / 'System/applications/user/calc'
    text = (base / 'CalcCatalog.cpp').read_text()
    rows = re.findall(r'^\s*\{\s*"([^"]+)"[^\n]+?\b(CAT_[A-Z]+),.*?,\s*(\d+),\s*(.*?)\s*\}', text.split('kCatalog[] = {',1)[1].split('\n};',1)[0], re.M)
    cats = {name:i for i,name in enumerate('CAT_ALL CAT_CALC CAT_ALG CAT_SOLVE CAT_MAT CAT_TRIG CAT_NUM CAT_STAT'.split())}
    meta = {name:(cats[cat],int(freq),flags) for name,cat,freq,flags in rows}
    assert len(rows)==len(meta)>300
    keys = defaultdict(set)
    for f in ('labels.tsv','aliases.tsv'):
        for line in (source / 'tools/catalog-pinyin' / f).read_text().splitlines():
            if not line or line.startswith('#'):
                continue
            name, _, reading = line.split('\t')
            assert name in meta
            keys[name].add(''.join(word[0] for word in reading.split()))
    assert set(meta)==set(keys)
    return base, meta, keys


def expected(meta, keys, cat, query):
    if query=='!':
        allowed = [name for name,(category,_,_) in meta.items() if not cat or category==cat]
        def browse_rank(name):
            _,freq,flags = meta[name]
            home = re.search(r'CAT_HOME_(\d)',flags)
            if 'CAT_FLAG_QUICK' in flags:
                return 256+freq
            return 2*int(home[1])-6 if home else freq
        return allowed if cat else sorted(allowed,key=browse_rank)
    q=query.lower()
    pinyin=bool(re.fullmatch('[a-z]{2,}',q))
    alpha=bool(re.fullmatch('[a-z]{3,}',q))
    ranks=[]
    for name,(category,freq,_) in meta.items():
        if cat and category!=cat:
            continue
        n=name.lower()
        spellings=keys[name]
        if n.startswith(q):
            group=0
        elif q in n:
            group=2
        elif alpha and re.sub('[0-9_]','',n).startswith(q):
            group=0
        elif pinyin and q in spellings:
            group=1
        elif pinyin and any(x.startswith(q) for x in spellings):
            group=3
        elif ALIASES.get(q)==name:
            group=4
        elif pinyin and any(q in x[1:] for x in spellings):
            group=5
        else:
            continue
        ranks.append((group,freq,name))
    return [n for _,_,n in sorted(ranks,key=lambda t:t[:2])]


def main():
    p=ArgumentParser(description=__doc__)
    p.add_argument('--source',type=Path,required=True)
    p.add_argument('--work',type=Path,required=True)
    p.add_argument('--baseline',type=Path)
    args=p.parse_args()
    args.work.mkdir(parents=True,exist_ok=True)
    catalog,meta,keys=inventory(args.source)
    queries={'!', 'zzz', 'zzzz', 'a_a', '2', '_', 'list2mat', 'listmat', 'normalcdf', 'sum', 'int', 'sqrt', 'ceiling', 'ceilingx', 'ceiling_', 'transpose', 'eigenvalues', 'qh', 'jg', 'jf', 'lc', 'fc', 'lj', 'cd', *'abcdefghijklmnopqrstuvwxyz'}
    for key in {q for name,reading in keys.items() for q in reading|{name.lower()}}:
        queries.update(key[i:j] for i in range(len(key)) for j in range(i+2,len(key)+1))
    queries.update(q.upper() for q in tuple(queries) if len(q)>1)
    cases=[(cat,448,q) for cat in range(8) for q in sorted(queries)]
    cases.extend((cat,cap,q) for cat in range(8) for cap in (0,1,5) for q in ('!','a','jf','lc','jg','zzzz'))
    stdin=''.join(f'{cat} {cap} {q}\n' for cat,cap,q in cases)
    with TemporaryDirectory(dir=args.work) as tmp:
        work=Path(tmp)
        driver=work/'driver.cpp'
        driver.write_text(DRIVER)
        def run(catalog,tag):
            exe=work/tag
            subprocess.run(['g++','-std=c++17','-O2','-I'+str(catalog),str(driver),str(catalog/'CalcCatalog.cpp'),'-o',str(exe)],check=True)
            output=subprocess.run([str(exe)],input=stdin,text=True,stdout=subprocess.PIPE,check=True).stdout.splitlines()
            assert len(output)==len(cases)
            return [s.split() for s in output]
        result=run(catalog,'candidate')
        for (cat,cap,q),actual in zip(cases,result):
            want=expected(meta,keys,cat,q)[:cap]
            assert actual==want,(cat,cap,q,actual,want)
        print(f'PASS {len(cases)} indexed searches against linear stages in every category; case, limit and empty included.')
        if args.baseline:
            base,oldmeta,oldkeys=inventory(args.baseline)
            old=run(base,'baseline')
            # Check all uncapped query/category pairs, including empty,
            # changed metadata, English aliases and newly added commands.
            # Only new hits are removed, never previously matching rows.
            unchanged=0
            for (cat,cap,q),a,b in zip(cases,old,result):
                if cap!=448:
                    continue
                b=[n for n in b if n in a]
                assert b==a,(cat,q,a,b)
                unchanged+=1
            print(f'PASS {unchanged} complete query and category projections keep original result order.')


if __name__=='__main__':
    main()
