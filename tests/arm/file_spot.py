"""UI_Task / file listing: find from the cached snapshot, never execute
a script or delete an entry. All service calls use the standard FAT model."""
import argparse,hashlib
from pathlib import Path
from unicorn import UC_HOOK_CODE
from desktop_panel import Desktop,Volume,listing,KEYS

def check(elf,capture=None,legacy=False):
    KEYS.update(ALPHA=56,LOG=36,ABC=26,VARS=24,COMMA=48)
    results={}
    def route(name,entries,steps,selection,no_read=True):
        disk=Volume({b'/':entries})
        d=Desktop(elf,disk)
        records={}
        def tick(key,tag=None):
            frame=d.verify(key)
            if tag and capture:capture(name,tag,frame)
            records[str(len(records))+':'+key]=hashlib.sha256(frame).hexdigest()
            return frame
        initial=tick('F2','listing')
        calls=list(disk.calls)
        names=d.rows()
        assert len(names)==min(256,len(entries)),(name,len(names))
        for key,position,tag in steps:
            result=tick(key,tag)
            if position is not None:assert d.num('fm_sel')==position,(name,key,position,d.num('fm_sel'))
            if tag=='cancelled':assert result==initial
            assert not disk.writes and not disk.dirs and not disk.handles
        if selection is not None:
            assert d.num('curPage')==1
            assert d.num('fm_sel')==selection
            assert d.rows()==names
            assert not d.num('viewer_active')
        if no_read:assert disk.calls==calls,(name,disk.calls)
        else:
            # HOME legitimately opens Calc and checks its five history
            # paths. The Finder itself must not read or execute a result.
            assert name=='home' and disk.calls[:len(calls)]==calls
            assert disk.calls[len(calls):]==[('file',b'/'+leaf) for leaf in (
                b'history5.txt',b'history5.bak',b'calc_history.txt',b'calc_history.bak',b'calc_history.tmp')],disk.calls
        # HOME has already entered Calc on the explicit home route.
        # The desktop harness must not feed Calc a second HOME.
        if steps[-1][0].split()[-1]!='HOME':tick('HOME')
        assert not d.num('fm_entries') and not d.num('fm_path_buf') and not disk.writes
        assert 0<d.stack<4096
        print('PASS',name,len(records),'frames, selection',selection,'stack',d.stack,flush=True)
        results[name]=records

    route('numeric',listing(256),[
        ('MATH',0,'all'),('COS LOG LP SIN',0,'letters'),('NUM 2 5 5',0,'digits'),
        ('ENTER',255,'found'),('MATH',255,'last'),('LEFT UP RIGHT',255,None),
        ('F6',255,'restored'),('MATH F4 BS',255,'empty'),('ON',255,None)],255)
    route('nomatch',listing(256),[
        ('MATH',0,None),('3',0,'none'),('ENTER BS',0,'recovered'),
        ('ALPHA 9 9 9',0,'empty2'),('ENTER F5',0,'unavailable'),('F6',0,'cancelled')],0)
    route('cursors',listing(256),[
        ('MATH RIGHT RIGHT DOWN',0,'two-pages-plus-one'),('UP',0,'two-pages'),('F5',10,None),
        ('MATH F4 NUM 2',10,'count2'),('F1 BS RIGHT RIGHT RIGHT',10,None),('F5',15,None)],15)
    samples=[(b'a.py',100,False),(b'Model.PY',145,False),(b'99.PY.backup',250,False),
             (b'plots.py',1,True),(b'Sets',1,True),(b'x.py',56,False)]
    # Sorted: plots.py/, Sets/, 99.PY.backup, a.py, Model.PY, x.py.
    route('scripts',samples,[
        ('PLOT',0,'scripts'),('DOWN',0,'model'),('ENTER',4,'found'),
        ('MATH F3 DOWN',4,'folders'),('ENTER',1,None),('MATH F2 1',1,'x'),
        ('F5',5,None)],5)
    route('long',[(b'A'*205+b'_Orbit.PY',4,False),(b'\x81\x90B.py',2,False)],[
        ('PLOT',0,'escaped'),('NEG COMMA 9 MATH',0,'suffix'),('F5',0,None),
        ('MATH '+'VARS '*22,0,'capped'),('F6',0,'cancelled')],0)
    if legacy:
        # Sealed reference behavior: Finder was intentionally blind to
        # everything outside the 256 cached entries.
        route('truncated',listing(260,'reverse'),[
            ('MATH',0,'available'),('NUM 2 5 9',0,'hit'),('F5',255,'end')],255)
    else:
        # Superseded zero-directory-read assertion applies only to a complete
        # cache. A truncated directory must actually search all 260 entries.
        disk=Volume({b'/':listing(260,'reverse')});disk.allow_stream=True
        d=Desktop(elf,disk)
        d.verify('F2')
        def settle(keys):
            d.tick(keys)
            for _ in range(30):
                if not disk.dirs:break
                d.tick('.')
            assert not disk.dirs and not disk.handles
            return d.verify('.')
        settle('MATH');settle('NUM 2 5 9');settle('F5')
        assert d.rows()[d.num('fm_sel')][0]==b'File259.txt'
        settle('MATH');settle('NUM 0 0 0');settle('F5')
        assert d.rows()[d.num('fm_sel')][0]==b'File000.txt'
        assert ('stat',b'/File000.txt') in disk.calls and not disk.writes
        assert not disk.dirs and not disk.handles
        print('PASS truncated: existing cached and formerly hidden targets, full directory verified; stream closed',flush=True)
    route('cancel',samples,[('PLOT DOWN MATH BS',0,None),('ON',0,'cancelled')],0)
    route('home',samples,[('PLOT DOWN HOME',None,'home')],None,no_read=False)
    route('blank',[],[('PLOT MATH',0,None)],0)
    # Selecting an entry in the overlay must not execute/open it. A second
    # Enter is independent. Check viewer/search memory lifetime both ways.
    disk=Volume({b'/':[(b'A.txt',5,False),(b'Z.py',9,False)]},{b'/A.txt':b'hello'})
    d=Desktop(elf,disk)
    a=d.verify('F2')
    before=list(disk.calls)
    assert d.verify('MATH VARS ENTER')==a and before==disk.calls
    viewer=d.verify('ENTER')
    assert d.num('viewer_active') and not disk.writes
    assert d.verify('VIEWS')==viewer
    assert d.verify('F6')==a
    q=d.verify('PLOT')
    assert q!=a and not d.num('viewer_active')
    assert d.verify('F6')==a and d.verify('ENTER')==viewer
    d.verify('F6 HOME')
    assert not disk.writes and not d.num('fm_entries')
    results['viewer']=[hashlib.sha256(x).hexdigest()for x in (a,viewer,q)]
    return results

class Count:
    def __init__(self,c):
        self.n=0
        c.u.hook_add(UC_HOOK_CODE,self.ins,begin=0x100000,end=0x4fffff)
    def ins(self,*_): self.n+=1
    def marker(self):return self.n
    def since(self,n):return self.n-n

def bench(elf,entries,keys):
    disk=Volume({b'/':entries})
    d=Desktop(elf,disk,Count)
    d.verify('F2')
    before=tuple(disk.calls)
    d.verify('MATH')
    d.verify('F4')
    phases=[]
    for tag, seq in keys:
        beforei=len(d.cost)
        pixels=hashlib.sha256()
        for k in seq.split():
            pixels.update(d.verify(k))
        # Per-key interactions only; each verify also forced a reference redraw.
        m=d.cost[beforei::2]
        phases.append((tag,pixels.digest(),sum(c[1] for c in m),sum(c[2] for c in m)))
    assert tuple(disk.calls)==before and not disk.writes and not disk.handles and not disk.dirs
    return phases, before, d.stack

def compare_cost(base, candidate):
    KEYS['LN']=35
    case=[
        ('256',listing(256), [('head','DOWN '*12+'UP '*8),('to-tail','RIGHT '*60),
                            ('tail','DOWN DOWN UP DOWN LEFT UP DOWN LEFT RIGHT RIGHT'), ('select','ENTER')]),
        ('64',listing(64), [('head','DOWN '*10),('mid','RIGHT '*5+'DOWN '*8),
                            ('tail','RIGHT '*10+'UP '*8),('select','ENTER')]),
        ('short',listing(6), [('keys','DOWN DOWN UP RIGHT UP LEFT RIGHT LEFT'),('select','ENTER')]),
        ('sparse',[(b'%03d_%s.txt'%(i,b'match' if i%3 else b'else'),i,False) for i in range(256)],
         [('index','RP VARS 4 ABC LN'),('head','DOWN '*10),('mid','RIGHT '*20),
          ('tail','DOWN '*8+'UP '*9),('select','ENTER')]),
        ('very-sparse',[(b'%03d_%s.txt'%(i,b'match' if i%85==0 else b'else'),i,False)
                        for i in range(256)],
         [('index','RP VARS 4 ABC LN'),('keys','DOWN DOWN DOWN UP RIGHT UP LEFT RIGHT'),
          ('select','ENTER')]),
    ]
    for label,entries,keys in case:
        old,c0,stack0=bench(base,entries,keys)
        new,c1,stack1=bench(candidate,entries,keys)
        assert c0==c1
        assert [i[:3] for i in old]==[i[:3] for i in new],label
        for x,y in zip(old,new):
            print(label,x[0],x[-1],y[-1],f'{(y[-1]/x[-1]-1)*100:+.2f}%',
                  'pixels',x[2],flush=True)
        print(label,'stack',stack0,stack1,flush=True)


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    p.add_argument('--baseline',type=Path,help='Same-toolchain baseline; compare ARM instructions, pixels and file calls')
    q=p.parse_args()
    frames=check(q.elf)
    if q.baseline:
        reference=check(q.baseline,legacy=True)
        reference.pop('truncated')  # intentional new whole-directory behavior tested above
        assert frames==reference
        compare_cost(q.baseline,q.elf)
        print('PASS same-input ARM instructions, identical panels, transfer area and file calls')
