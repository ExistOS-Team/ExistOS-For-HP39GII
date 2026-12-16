"""ARM Files list limits, short reads, navigation and returned selection.

Run with a candidate, optionally the pre-feature image. The separate desktop
panel test compares unchanged paths; these checks cover intended differences.
No real storage or external application is touched.
"""
import argparse
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1
from desktop_panel import Volume, string, listing
from desktop_focus import Evidence

def choose(d):
    return d.rows()[d.num('fm_sel')]

def limited(elf):
    disk=Volume()
    w=Evidence(elf,disk)
    d=w.d
    for n,rows in ((256,listing(256)),(16,[(str(i).encode().zfill(3)+b'Y'*248+b'.txt',i,False)for i in range(16)])):
        exact=None
        for extra in (False,True,False):
            disk.folders[b'/']=rows+([(b'AAA.txt',3,False)]if extra else [])
            w.step('F2')
            assert d.rows()==sorted(rows,key=lambda r:r[0].lower())
            assert d.num('fm_count')==n and bool(d.num('fm_extra'))==extra
            assert disk.calls[-1]==('end',b'/',n+1)
            panel=bytes(d.panel)
            if exact is None:
                exact=panel
            elif extra:
                assert exact!=panel
                changed=[i//128 for i,(u,v) in enumerate(zip(panel,exact))if u!=v]
                assert 14<=min(changed)<=max(changed)<29
            else:
                assert exact==panel
            for k,t in (('9',n-1),('9',n-1),('0',0),('0',0),('PLUS',5),('9',n-1)):
                w.step(k)
                assert d.num('fm_sel')==t and 0<=t-d.num('fm_scroll')<5
            name=choose(d)[0]
            disk.files[b'/'+name]=b'x\n'*40
            w.step('ENTER')
            assert d.num('viewer_line_count')==40
            w.step('9')
            assert d.num('viewer_top')==29
            w.step('0')
            assert d.num('viewer_top')==0
            w.step('F6')
            assert bool(d.num('fm_extra'))==extra and choose(d)[0]==name
            w.step('0')
            assert bytes(d.panel)==panel
    disk.folders[b'/']=listing(257)
    disk.fail=256
    w.step('F2')
    assert d.text('fm_notice')==b'Unable to read folder'
    assert d.num('fm_count')==256 and d.num('fm_extra')==0
    disk.fail=None
    for rows in ([], [(b'a.txt',0,False)]):
        disk.folders[b'/']=rows
        w.seq('F2 9 0')
        assert d.num('fm_count')==len(rows) and d.num('fm_sel')==d.num('fm_scroll')==0
    w.step('HOME')
    print('PASS 256 entries and 4096 name bytes exactly/full+1, 0/9 list and viewer, final read error')
    return w.done()

def returns(elf,old=False):
    first=b'\x81\x82'+b'b'*196
    name=first+b'Y'
    siblings=[(b'%03d' % i,0,True) for i in range(11)]+[(first+b'X',0,True),(name,0,True)]
    path=b'/'+name+b'/'
    disk=Volume({b'/':siblings, path: [(b'a',0,True)],path+b'a/':[]})
    w=Evidence(elf,disk)
    d=w.d
    w.seq('F2 PLUS PLUS DOWN DOWN')
    assert choose(d)[0]==name
    w.seq('ENTER RIGHT VIEWS')
    assert d.text('fm_path_buf')==path and choose(d)[0]==b'a'
    disk.folders[b'/']=[(b'0000',0,True)]+siblings[::-1]
    w.step('LEFT')
    assert d.text('fm_path_buf')==b'/'
    assert d.num('fm_sel')==(0 if old else 13)
    if not old:
        assert choose(d)[0]==name and d.num('fm_scroll')==9
        w.step('RIGHT')
        disk.folders[b'/']=[(b'abc',0,True)]
        w.step('VIEWS')
        assert d.rows()==disk.folders[b'/'] and d.num('fm_sel')==d.num('fm_scroll')==0
        disk.folders={b'/':[]}
        parent=b'/'
        for i in range(8):
            label=bytes([97+i])*(255 if i<7 else 253)
            disk.folders[parent]=[(b'2',0,True),(label,0,True)]
            parent+=label+b'/'
        assert len(parent)==2047
        disk.folders[parent]=[(b'a',0,False)]
        w.step('F2')
        for i in range(8): w.seq('9 ENTER')
        assert disk.calls[-1]==('end',parent,2)
        size=len(disk.calls)
        w.step('ENTER')
        assert d.text('fm_notice')==b'Path is too long' and len(disk.calls)==size
        for i in range(8):
            w.step('VIEWS')
            assert d.num('fm_sel')==1 and not d.text('fm_notice')
        assert d.text('fm_path_buf')==b'/'
        assert not disk.writes
        print('PASS selected exact 199-byte directory, insertion/deletion, 2047-byte nested path, eight returns')
    w.step('HOME')
    return w.done()

def python_return(elf,old=False):
    name=b'ZZ'+b'a'*199+b'.py'
    rows=listing(8)+[(name,5,False)]
    disk=Volume({b'/':rows})
    w=Evidence(elf,disk)
    d=w.d
    calls=[]
    def app(u,pc,size,data):
        path=string(u,u.reg_read(UC_ARM_REG_R1),2048)
        assert path==b'/'+name
        assert d.num('fm_entries')==d.num('fm_name_arena')==0
        disk.folders[b'/']=([(b'A.py',1,False)]+rows if not calls else rows[:4])
        calls.append(path)
        u.reg_write(UC_ARM_REG_R0,0)  # PY_BACK
    a=d.sym['_Z12RunPythonAppP10UI_DisplayPKc']
    d.u.mem_write(a&~1,bytes.fromhex('7047' if a&1 else '1eff2fe1'))
    d.u.hook_add(UC_HOOK_CODE,app,begin=a&~1,end=a&~1)
    d.u.ctl_flush_tb()
    w.seq('F2 PLUS PLUS')
    assert choose(d)[0]==name and d.num('fm_sel')==8
    w.step('ENTER')
    assert calls==[b'/'+name] and d.num('fm_sel')==(8 if old else 9)
    assert d.text('fm_path_buf')==b'/'
    if not old:
        assert choose(d)[0]==name
        w.step('RIGHT')
        assert len(calls)==2 and d.num('fm_sel')==3 and d.num('fm_scroll')==0
        print('PASS release before Python, reselect by raw name after insertion, clamp after removal')
    w.step('HOME')
    return w.done()

def io(elf,old=False):
    key=b'/sample.txt'
    disk=Volume({b'/':[(key[1:],5000,False)]},{key:b'Y'*5000})
    w=Evidence(elf,disk)
    d=w.d
    w.step('F2')
    for n in (0,13,4095):
        disk.short=n
        w.step('ENTER')
        assert d.num('viewer_active')==1
        assert d.text('viewer_error')==(b'' if old else b'Unable to preview file')
        assert d.num('viewer_len')==(n if old else 0)
        if not old:assert not (d.num('viewer_buf') or d.num('viewer_line_ofs'))
        w.step('VIEWS')
    disk.short=None
    disk.read_error=key
    w.step('ENTER')
    assert d.text('viewer_error')==b'Unable to preview file'
    w.step('VIEWS')
    disk.read_error=None
    w.step('ENTER')
    assert d.num('viewer_len')==4096 and not d.text('viewer_error')
    if not old:
        w.step('9')
        assert d.num('viewer_top')==d.num('viewer_line_count')-10
    w.step('F6')
    disk.files[key]=b''
    w.step('ENTER')
    assert not d.text('viewer_error') and not d.num('viewer_len')
    w.seq('F6 HOME')
    assert not disk.writes
    print('PASS', 'legacy silent short-read control' if old else 'three short reads, read error, retry and empty file')
    return w.done()

if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('elf')
    ap.add_argument('--baseline')
    args=ap.parse_args()
    for f in (returns,python_return,io):
        if args.baseline:f(args.baseline,True)
        f(args.elf)
    limited(args.elf)
