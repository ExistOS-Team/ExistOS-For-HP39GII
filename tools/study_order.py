"""78 controlled ARM histories for a System-only, text-only profile.

From a GNU 10.3.1/14.2.1 System directory, build VROM OFF, VM ON,
audited sqrt OFF, fast script core ON. Use the shipping 60 calculations
and six UI traces without modification plus twelve independent interactive
workflows. The candidate order is derived ONLY from this file and those
existing training inputs. No timing files or held-out cases are consulted.

    PYTHONPATH=tests/arm:build/arm-sim python3 -B tools/study_order.py \
        build/ordinary/System --output NEWDIR

The directory contains four text-selector alternatives. They are for A/B
relinks; using one without whole-image verification is not recommended.
"""
from pathlib import Path
import argparse,gc,hashlib,io,contextlib
from collections import Counter
import vrom_balanced as base
import vrom_workflow as flow

# Frozen training journeys. Each includes launch before the first event.
EXTRA={
    'units': '5:2 DOT 7 3 F2 F3 DOWN RIGHT F6 .',
    'bits': '6:1 6 1 F2 F2 F3 F5 .',
    'quad': '7:1 ENTER NEG 2 ENTER NEG 8 F5 RIGHT LEFT F5 .',
    'linear': '7:F1 F5 RIGHT LEFT F6 .',
    'curve': '1:SYMB SYMB F5 LEFT DOWN F2 SH LEFT RIGHT F6 .',
    'chance': '8:F2 F2 NEG 2 ENTER 2 DOT 1 F5 F3 F6 .',
    'polar': '9:F3 F5 F2 F2 F6 .',
    'help': '1:SH F6 2 F1 DOWN F2 F6 .',
    'marks': '1:X X2 PLUS 3 PLOT . . 7 UP F1 RIGHT F6 .',
    'hatch': '1:COS X RP PLOT . . 8 RIGHT F1 LEFT F3 F6 .',
    'files': '@files',
    'script': '@script'
}

def journey(elf,path):
    if path=='@files':
        from desktop_panel import Desktop,Volume
        folders={b'/':[(('example%02d'%i+('.py'if i%2 else '.txt')).encode(),4+i,False)
                        for i in range(27,-1,-1)]}
        d=Desktop(elf,Volume(folders))
        meter=flow.Counter(d.c)
        tail=hashlib.sha256()
        for key in 'HOME RIGHT DOWN F2 PLOT DOWN DOWN UP ENTER MATH F3 ON HOME'.split():
            tail.update(d.tick(key))
        return dict(result=tail.hexdigest(),total=meter.marker(),stack=d.stack)
    if path=='@script':
        w=flow.PythonKeys(elf,{'/a.py':b'# powers\n'*12+b'print(13**2)\n'})
        meter=flow.Counter(w.c)
        tail=hashlib.sha256()
        for key in 'DOWN ENTER F1 SH DOWN UP DOWN F5'.split():
            tail.update(w.tick(key))
        assert w.execute().strip()==b'169'
        w.finish()
        return dict(result=tail.hexdigest(),total=meter.marker())
    desk,keys=path.split(':')
    volume=flow.FatFs();fp=hashlib.sha256();seq=[]
    meter=None
    def observe(c,key,fb):
        nonlocal meter
        if key is None:meter=flow.Counter(c)
        else:
            seq.append(key)
            fp.update(bytes(c.u.mem_read(fb,128*127)))
    out=io.StringIO()
    with contextlib.redirect_stdout(out):
        flow.run(elf,volume,keys+' HOME',observe=observe,desk=desk)
    assert meter is not None and seq==keys.split(),(path,seq)
    assert not volume.writes and not volume.files,(path,volume.files)
    return dict(result=fp.hexdigest(),total=meter.marker(),stack=out.getvalue().strip())

class Edges(base.Trace):
    # Consecutive, distinct function visits. Log-scale count per history.
    def __init__(self,c):
        self.prev=0
        self.joints=Counter()
        super().__init__(c)
    def block(self,u,a,n,data):
        super().block(u,a,n,data)
        i=self.at[(a-base.BASE)>>1]
        j=self.prev
        if i!=j:
            self.prev=i
            if i and j:
                self.joints[(i,j) if i<j else (j,i)]+=1

def collect(elf,eligible,callback=None):
    jobs=[(d,item,0) for d,items in enumerate(base.TRAIN.values()) for item in items]
    assert len(jobs)==60
    jobs.extend((j,item,1)for j,item in enumerate(base.TRAIN_UI.values(),len(base.TRAIN)))
    assert len(jobs)==66
    jobs.extend((j,item,2)for j,item in enumerate(EXTRA.values(),len(base.TRAIN)+len(base.TRAIN_UI)))
    assert len(jobs)==78
    masks,domains,weight,bonus=Counter(),Counter(),Counter(),Counter()
    edges=Counter();compact=0
    old=flow.Counter
    flow.Counter=Edges
    try:
        for bit,(family,item,kind)in enumerate(jobs):
            if kind==0:
                code=flow.calc_case(elf,item.lstrip('~'),item.startswith('~'))['result']
                if item==base.TRAIN['inv'][1]:
                    assert code==(4,'["Not invertible Error: Bad Argument Value"]','')
                else:assert code[0]==0,(bit,code)
            elif kind==1:base.ui_run(elf,item)
            else:journey(elf,item)
            t=base.Trace.last
            assert t and t.hits
            footprint=sum(2*x.bit_count()for x in t.cover.values())
            if not kind and footprint<=17*1024:
                compact |= 1<<bit
            for i,num in t.hits.items():
                if i in eligible:
                    masks[i]|=1<<bit
                    domains[i]|=1<<family
                    if kind==2:bonus[i]+=num.bit_length()
                    else:weight[i]+=(4 if kind else 1)*num.bit_length()
            for pair,n in t.joints.items():
                if pair[0]in eligible and pair[1]in eligible:
                    edges[pair]+=n.bit_length()
            if callback:callback(bit,kind,len(t.hits),footprint,t.blocks)
            del t
            base.Trace.last=None
            gc.collect()
    finally:
        flow.Counter=old
        base.Trace.last=None
    assert compact
    return masks,domains,weight,compact,bonus,edges

def generate(system,callback=None):
    system=Path(system)
    cache=(system.parent/'CMakeCache.txt').read_text()
    for flag in ('HP39_FAST_VM','HP39_SCRIPT_CORE','HP39_PROFILE_VM'):
        assert flag+':BOOL=ON\n'in cache
    entries,move,index=base.sections(system/'sys.map')
    gcc=base.compiler(system,entries)
    base.Trace.entries,base.Trace.at=entries,index
    try:
        masks,domains,weight,compact,bonus,edges=collect(system/'sys.elf',move,callback)
    finally:
        base.Trace.entries=base.Trace.at=None
    before=(1<<66)-1
    families=(1<<21)-1
    def rank(i,wide=False):
        mask=masks[i];domain=domains[i]
        small=mask&compact
        lead=(-small.bit_count(),small)if gcc==14 else (not small,)
        core=mask&before;main=domain&families
        count=core.bit_count()+3*(core>>60).bit_count()
        breadth=main.bit_count()
        score=weight[i]
        if wide:
            # All worksheet launches share the same bootstrap. Count them
            # as four extra domains at most, not twelve repetitions of CAS.
            count+=(mask>>66).bit_count()
            breadth+=min(4,(domain>>21).bit_count())
            score+=bonus[i]
        else:
            mask=core;domain=main
        start,size,_,_=entries[i]
        density=score*1024//max(size,16)
        return lead+(-((breadth+3)//4),domain,-count,mask,-density,start)
    standard=sorted((i for i in masks if masks[i]&before),key=rank)
    spread=sorted(masks,key=lambda i:rank(i,True))
    reserve=set(standard)
    tail=standard+[i for i in spread if i not in reserve]

    # Adjacency chains can only merge within the same four-family breadth
    # bin. Keep short-calculation participants in the wide rank order.
    # Skip oversized functions; avoid padding or forced page boundaries.
    # The limit is a clustering heuristic, not a section alignment claim.
    prior={i:j for j,i in enumerate(spread)}
    tags={i:rank(i,True)[:-5]for i in spread}
    group={i:i for i in spread}
    members={i:[i]for i in spread}
    sizes={i:(entries[i][1]+3)&~3 for i in spread}
    options=[]
    for (i,j),hits in edges.items():
        if i not in prior or j not in prior or tags[i]!=tags[j]:continue
        if (masks[i]|masks[j])&compact:continue
        same=(masks[i]&masks[j]).bit_count()
        used=(masks[i]|masks[j]).bit_count()
        if same and hits>=3:
            # Similar overlap plus repeated dynamic calls per byte.
            score=(hits+same)*same*4096//(used*max(16,sizes[i]+sizes[j]))
            options.append((-score,-same,-hits,i,j))
    for _,_,_,i,j in sorted(options):
        x,y=group[i],group[j]
        if x==y or sizes[x]+sizes[y]>896:continue
        a,b=members[x],members[y]
        if i not in (a[0],a[-1])or j not in (b[0],b[-1]):continue
        c=(a if a[-1]==i else a[::-1])+(b if b[0]==j else b[::-1])
        if prior[c[-1]]<prior[c[0]]:c.reverse()
        members[x]=c;sizes[x]+=sizes[y]
        for k in b:group[k]=x
        del members[y],sizes[y]
    chained=[];seen=set()
    for i in spread:
        k=group[i]
        if k not in seen:chained.extend(members[k]);seen.add(k)
    assert set(chained)==set(spread)==set(tail)==set(masks)
    assert len(chained)==len(spread)==len(tail)>len(standard)>500
    result={}
    for label,order in [('base',standard),('tail',tail),('wide',spread),('chain',chained)]:
        names=[entries[i][2]for i in order]
        assert len(set(names))==len(order)
        result[label]=''.join('        *('+s+')\n'for s in names).encode('ascii')
    return gcc,result

def main():
    assert __debug__
    p=argparse.ArgumentParser()
    p.add_argument('system',type=Path)
    x=p.add_mutually_exclusive_group(required=True)
    x.add_argument('--output',type=Path)
    x.add_argument('--check',type=Path)
    p.add_argument('--route',choices=['base','tail','wide','chain'])
    a=p.parse_args()
    assert not a.check or a.route
    v,orders=generate(a.system,lambda *x:print('JOB',*x,flush=True))
    for k,s in orders.items():
        if a.route and k!=a.route:continue
        if a.check:assert a.check.read_bytes()==s
        else:
            a.output.mkdir(exist_ok=True,parents=True)
            with (a.output/f'vrom-{k}-gcc{v}.ld').open('xb')as f:f.write(s)
        print('ROUTE',v,k,len(s.splitlines()),hashlib.sha256(s).hexdigest(),flush=True)
if __name__=='__main__':main()
