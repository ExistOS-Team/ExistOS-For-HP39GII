"""Compare decimal vectors with Python's integer text and both full storage cycles."""
from calc import Calc,READ,SAVE,GRID_TOO_LONG,GRID_SLOT_LIMIT
from numeric import begin,take
from fatfs import snapshot,PRIMARY,FatFs
import random,gc,hashlib
from pathlib import Path

def body(values,matrix):
    def seq(a):return '['+','.join(a)+']'
    return seq([seq(row) if matrix else row[0] for row in values])

def cases():
    nums=[0,-1,1,2**31-1,-(2**31-1),2**31,-(2**31),-(2**31+1)]
    for v in [10**9,2**30,2**32,2**53,2**56,2**63,2**64,2**79,10**24-1]:
        for n in (v-1,v,v+1):
            for m in (n,-n):
                if len(str(m))<=25:nums.append(m)
    nums+=[10**24,10**25-1]
    for k in range(10,26):
        for n in (10**(k-1),10**k-1):
            nums.append(n)
            if k<25:nums.append(-n)
    rng=random.Random(90581)
    for i in range(145):
        n=rng.randrange(10**rng.randrange(8,26))
        nums.append(-n if i%3==0 and n<10**24 else n)
    for j in range(0,len(nums),12):
        v=list(map(str,nums[j:j+12]))
        yield 'L7',[[u] for u in v]
        if len(v)%3==0:yield 'M4',[v[i:i+3]for i in range(0,len(v),3)]
def job(c,expr):
    begin(c,expr)
    c.worker()
    return take(c)
def run(path):
    h=hashlib.sha256()
    count=0
    errors=[]
    for name,values in cases():
        count+=sum(map(len,values))
        expected=body(values,name[0]=='M')
        bytes_=(name+'\t'+expected+'\n').encode()
        try:
            c=Calc(path,volume=FatFs())
            c.grid(SAVE,name,values)
            got=c.grid(READ,name)
            assert got==values,(got,values)
            assert c.volume.committed==bytes_,(c.volume.committed,bytes_)
            # Writing an identical catalog is a no-op.
            c.grid(SAVE,name,got)
            assert c.volume.writes==1
            snap=c.shutdown()
            c=Calc(path,snapshot(8,snap))
            assert c.grid(READ,name)==values
            for index in [0,len(values)-1]:
                expected=int(values[index][0])
                elem=name+'['+str(index)+']'+('[0]' if name[0]=='M' else '')
                for suffix,result in [('',expected),('+1',expected+1),('^2',expected**2)]:
                    out=job(c,elem+suffix)
                    assert out[0]==0 and out[1]==str(result),(elem+suffix,out,result)
                    h.update(repr(out).encode())
            assert c.grid(READ,name)==values
            assert c.shutdown() is None
            h.update(bytes_)
            del c
        except (AssertionError,ValueError) as e:
            errors.append((values[0][0],str(e)[:300]))
            if len(errors)<=4:print('FAILED example',name,errors[-1],flush=True)
        gc.collect()
    print('END',path,count,'cells',len(errors),'failed',h.hexdigest(),flush=True)
    return count,errors,h.hexdigest()

from calc import CLEAR, INDEX, GRID_RESTORE_FAILED, GRID_CANCELLED
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R1

OLD=b'L4\t[7,8]\nM3\t[[9]]\n'
CELLS=[['9999999999'],['-2147483648'],['1000000000000000000000000']]
LONG='['+','.join(x[0] for x in CELLS)+']'
STORED=b'L4\t'+LONG.encode()+b'\nM3\t[[9]]\n'
BOOT=b'z\t42\n'+STORED+b'arg0\t'+LONG.encode()+b'\n'

def answer(c,expr):
    begin(c,expr)
    c.worker()
    out=take(c)
    assert out[0]==0,(expr,out)
    return out[1]
class Deny:
    def __init__(self,c,count,where):
        self.calls=0
        self.hit=[]
        self.count=count
        self.where=where
        self.wait=None
        token=next(k for k in c.sym if 'readWideGrid' in k and not k.startswith('___'))
        # A4 can lease 64 limbs before trying malloc, without linking calloc.
        # For this failure case only, model a busy lease as well as the
        # original 256-byte allocation failure. Keep all payload checks.
        self.leases='hp39_digit_lease' in c.sym and 'calloc' not in c.sym
        names=[token,'_ZnwjRKSt9nothrow_t','mp_init_size','malloc','abort',
               'hp39_digit_lease' if self.leases else 'calloc']
        self.start=token
        for name in names:
            pc=c.sym[name]&~1
            c.u.hook_add(UC_HOOK_CODE,self.visit,name,begin=pc,end=pc)
        c.u.ctl_flush_tb()
    def visit(self,u,pc,n,name):
        if name=='abort':
            u.emu_stop()
            return
        if self.hit:return
        if name==self.start:
            self.calls+=1
            return
        if self.calls!=self.count:return
        if name=='_ZnwjRKSt9nothrow_t':
            assert u.reg_read(UC_ARM_REG_R0)==20
            self.wait='outer'
        elif name=='mp_init_size':
            self.wait='digits'
        elif name=='hp39_digit_lease' and self.wait=='digits':
            assert u.reg_read(UC_ARM_REG_R0)==0 and u.reg_read(UC_ARM_REG_R1)==64
            if self.where=='digits':
                u.reg_write(UC_ARM_REG_R0,0)
                u.reg_write(UC_ARM_REG_PC,u.reg_read(UC_ARM_REG_LR))
            else:self.wait=None
        elif name in ('malloc','calloc') and self.wait:
            n=u.reg_read(UC_ARM_REG_R0)
            if name=='calloc':n*=u.reg_read(UC_ARM_REG_R1)
            assert n=={'outer':20,'digits':256}[self.wait],(self.wait,n)
            if self.where==self.wait:
                self.hit.append((self.calls,self.where,n))
                u.reg_write(UC_ARM_REG_R0,0)
                u.reg_write(UC_ARM_REG_PC,u.reg_read(UC_ARM_REG_LR))
            self.wait=None
def boot(path,count,where):
    class Instance(Calc):
        def worker(self,entry=None):
            if entry is not None:self.deny=Deny(self,count,where)
            return super().worker(entry)
    files={PRIMARY:snapshot(4,BOOT)}
    c=Instance(path,volume=FatFs(files))
    assert c.deny.hit and c.deny.calls==count
    c.grid(INDEX,'L4',error=GRID_RESTORE_FAILED)
    c.grid(READ,'L4',error=GRID_RESTORE_FAILED)
    c.grid(CLEAR,'L4',error=GRID_RESTORE_FAILED)
    c.grid(SAVE,'M3',[['1']],error=GRID_RESTORE_FAILED)
    assert answer(c,'z')=='z'
    assert answer(c,'q:=3')=='3'
    assert c.shutdown() is None and c.volume.writes==0 and c.volume.files==files
    d=Calc(path,volume=FatFs(files))
    assert answer(d,'z')=='42' and answer(d,'arg0[1]')=='-2147483648'
    assert d.grid(READ,'L4')==CELLS and d.shutdown() is None
def save(path,count,where,error):
    files={PRIMARY:snapshot(5,OLD)}
    c=Calc(path,volume=FatFs(files))
    assert answer(c,'43/47')=='43/47'
    denial=Deny(c,count,where)
    c.grid(SAVE,'L4',CELLS,error=error)
    assert denial.hit and denial.calls==count
    assert c.grid(READ,'L4')==[['7'],['8']]
    assert answer(c,'ans')=='43/47'
    assert c.volume.writes==0 and c.volume.files==files
    c.grid(SAVE,'L4',CELLS)
    assert c.grid(READ,'L4')==CELLS
    assert c.shutdown()==STORED
def cancellation(path):
    files={PRIMARY:snapshot(5,OLD)}
    c=Calc(path,volume=FatFs(files))
    c.grid(SAVE,'L4',CELLS,cancel=True,error=GRID_CANCELLED)
    assert c.volume.writes==0 and c.volume.files==files
    assert c.grid(READ,'L4')==[['7'],['8']]
    assert c.shutdown() is None
def tests(path,error):
    for site in ('outer','digits'):
        for count in (1,2,3,4,5,6):
            boot(path,count,site)
            if count<=3:save(path,count,site,error)
            gc.collect()
    cancellation(path)
    print('PASS grid: 12 restore failures, 6 save failures, successful retry, ON',path)

LOW_MEMORY=11
TOAST=b'Low memory - not saved'

def boundary(path):
    def make(widths,matrix):
        a=['9'*w for w in widths]
        return [a[j:j+5] for j in range(0,len(a),5)] if matrix else [[n] for n in a]
    c=Calc(path,volume=FatFs())
    fields={}
    for name,w in [('M1',[16]*20+[15]*5),('L2',[17]*22+[16]*2)]:
        m=name[0]=='M'
        exact=make(w,m)
        extra=make(w[:-1]+[w[-1]+1],m)
        assert len(body(exact,m))==431 and len(body(extra,m))==432
        c.grid(SAVE,name,exact)
        assert c.grid(READ,name)==exact
        original=(dict(c.volume.files),c.volume.writes)
        c.grid(SAVE,name,extra,error=GRID_SLOT_LIMIT)
        assert (c.volume.files,c.volume.writes)==original
        assert c.grid(READ,name)==exact
        fields[name]=exact
    mixed=[
        ('L3',['-0','012','2^8','0xF'],['0','10','256','15']),
        ('L4',['99999999999','sqrt(2)','0.5','1/3'],['99999999999','sqrt(2)','0.5','1/3']),
        ('L5',['2^90'],[hex(2**90)]),('L6',['0b110','1.0E5','9/3'],['6','100000.0','3']),
        ('L7',['2^83'],[str(2**83)]),
        ('L8',['12345678901234567890123','99999999999','-4/2'],['12345678901234567890123','99999999999','-2'])]
    for name,line,expected in mixed:
        c.grid(SAVE,name,[[n] for n in line])
        fields[name]=[[n] for n in expected]
        assert c.grid(READ,name)==fields[name],name
    saved=dict(c.volume.files)
    for invalid in ['2^95','-2^90']:
        c.grid(SAVE,'L5',[[invalid]],error=GRID_TOO_LONG)
        assert c.volume.files==saved and c.grid(READ,'L5')==fields['L5']
    x=c.shutdown()
    d=Calc(path,volume=FatFs(saved))
    for name,values in fields.items():assert d.grid(READ,name)==values,name
    assert answer(d,'L5[0]')==str(2**90)
    assert d.shutdown() is None
    # Plain vectors were previously reparsed unconditionally. Ensure
    # normal names keep the count, the 96-character limit and alias semantics.
    first=[str(2**31),str(-(2**31)),'9999999999999999999999999']
    ordinary={'arg0':'['+','.join(first)+']','arg1':'[['+','.join(first[:2])+'],[7,8]]',
              'arg2':'[[1,2],[3]]','arg3':'[1/2,1,2.25]','arg4':'[012,0xF]'}
    orig=''.join(k+'\t'+v+'\n' for k,v in ordinary.items()).encode()
    c=Calc(path,snapshot(8,orig))
    checks={'arg0[0]':first[0],'arg0[1]':first[1],'arg0[2]':first[2],
            'arg1[0][0]':first[0],'arg1[1][0]':'7','arg2[1][0]':'3','arg3[0]':'1/2','arg4[0]':'10'}
    for e,z in checks.items():assert answer(c,e)==z,e
    # Force all prior bindings through saveVarsToDisk and another restore.
    c.grid(SAVE,'M9',[['8']])
    raw=c.shutdown()
    d=Calc(path,snapshot(9,raw))
    for e,z in checks.items():assert answer(d,e)==z,e
    assert d.shutdown() is None
    print('PASS 431/432 storage boundary, signed cells, hex, formulas, late mixed cell, ordinary bindings')
    return x,raw

def buffer(path,error):
    files={PRIMARY:snapshot(5,OLD)}
    c=Calc(path,volume=FatFs(files))
    state={'armed':False,'fired':False}
    def arm(u,pc,n,_):
        state['armed']=True
    def stop(u,pc,n,_):
        if not state['armed'] or state['fired']:return
        # M3 and L4 are the only bindings. One leading terminator byte.
        assert u.reg_read(UC_ARM_REG_R0)==2*(432+4)+1
        state['fired']=True
        u.reg_write(UC_ARM_REG_R0,0)
        u.reg_write(UC_ARM_REG_PC,u.reg_read(UC_ARM_REG_LR))
    for sym,cb in [('_ZN10CalcEngine14saveVarsToDiskEb',arm),('malloc',stop)]:
        pc=c.sym[sym]&~1
        c.u.hook_add(UC_HOOK_CODE,cb,begin=pc,end=pc)
    c.u.ctl_flush_tb()
    c.grid(SAVE,'L4',CELLS,error=error)
    assert state['fired'] and c.grid(READ,'L4')==[['7'],['8']]
    assert c.volume.writes==0 and c.volume.files==files
    c.grid(SAVE,'L4',CELLS)
    assert c.grid(READ,'L4')==CELLS
    assert c.shutdown()==STORED
    print('PASS allocation failure after binding rolls back disk and stored value; retry saves cleanly')

def keys(path,message):
    from keypad import run as replay
    v=FatFs()
    armed=[]
    texts=[]
    frames=[]
    def observe(c,key,fb):
        if not armed:
            armed.append(Deny(c,1,'digits'))
            sym=next(k for k in c.sym if 'setToast' in k and not k.startswith('___'))
            def toast(u,pc,n,_):
                texts.append(bytes(u.mem_read(u.reg_read(UC_ARM_REG_R1),38)).split(b'\0')[0])
            pc=c.sym[sym]&~1
            c.u.hook_add(UC_HOOK_CODE,toast,begin=pc,end=pc)
            c.u.ctl_flush_tb()
        if key=='.':frames.append((v.writes,v.committed))
    text='123456789012'
    expected=('L1\t['+text+']\n').encode()
    replay(path,v,'SH 7 1 . '+' '.join(text)+' F5 . F5 . APPS HOME',observe=observe)
    assert armed[0].hit and texts==[message,b'L1 saved'],texts
    assert frames==[(0,None),(0,None),(1,expected)],frames
    assert v.committed==expected
    print('PASS List keypad: memory message, unmodified draft, one retry with no retyping')

if __name__=='__main__':
    import argparse
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    p.add_argument('--baseline',type=Path)
    args=p.parse_args()
    result=boundary(args.elf)
    if args.baseline:assert boundary(args.baseline)==result
    count,errors,digest=run(args.elf)
    assert count==540 and not errors and digest=='c638134f6e52239bb089ecfdee8058ba9a5ec51b3aa4bd6dbbdd9d0a6c7332c8'
    tests(args.elf,LOW_MEMORY)
    buffer(args.elf,LOW_MEMORY)
    keys(args.elf,TOAST)
