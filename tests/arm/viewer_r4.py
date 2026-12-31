"""Files > Enter: compare real preview, jumps, file reads, index bytes, and modeled cost."""
from bisect import bisect_right
import argparse, hashlib, struct
from pathlib import Path
from unicorn import UC_HOOK_CODE
from desktop_panel import Desktop, Volume, action_hint_neutral
from apps_r2 import starts
from vrom_workflow import Counter

class Cost(Counter):
    def __init__(self,c):
        self.i=0
        super().__init__(c)
        c.u.hook_add(UC_HOOK_CODE,self.ins,begin=0x100000,end=0x4fffff)
        c.u.ctl_flush_tb()
    def ins(self,*_):self.i+=1
    def marker(self):return (self.i,self.reads)

def measure(elf,data,actions=False,body_only=False):
    disk=Volume({b'/':[(b'note.txt',len(data),False)]},{b'/note.txt':data})
    d=Desktop(elf,disk,Cost);d.tick('F2')
    digest=hashlib.sha256()
    first,repeat,nav=[],[],[]
    streaming='_ZL11viewer_long' in d.sym and len(data)>4096
    offsets=starts(data if streaming else data[:4096]); lines=len(offsets)-1
    modern='_ZL12viewer_marks' in d.sym
    mem=0 if streaming or not lines else 4*((min(4096,len(data))+127)//128) if modern else 2*(lines+1)
    for turn in range(2):
        for key in ['ENTER','DOWN','PLUS','9','UP','0','F6']:
            frame=d.tick(key)
            if not body_only or key!='F6':
                digest.update(frame[14*128:112*128] if body_only else
                              action_hint_neutral(frame,d) if actions and key=="F6" else frame)
            cost=d.cost[-1][2]
            if key=='ENTER':
                (repeat if turn else first).extend(cost)
                assert d.num('viewer_line_count')==(0 if streaming else lines) and not d.text('viewer_error')
                assert not streaming or (d.num('viewer_long') and d.num('viewer_len')==0)
                if lines and not streaming:
                    addr=d.num('viewer_line_ofs')
                    if modern:
                        want=b''.join(struct.pack('<HH',i,offsets[i]) for i in
                            [bisect_right(offsets,x)-1 for x in range(0,offsets[-1],128)])
                    else:want=struct.pack('<%dH'%len(offsets),*offsets)
                    assert len(want)==mem and d.u.mem_read(addr,mem)==want
            elif key!='F6':
                nav.append(cost)
                if streaming and key=='9':
                    assert d.num('viewer_top')==offsets[max(0,lines-12)],'real document tail'
                if streaming and key=='0':
                    assert d.num('viewer_top')==0
    assert not disk.writes
    return digest.digest(),tuple(disk.calls),mem,first,repeat,list(map(sum,zip(*nav))),d.stack

def cases():
    yield 'empty',b''
    yield 'one',b'q'
    yield 'single-line',b'x'*4096
    yield 'normal-CRLF',(b'Temperature log: 22 C.\r\n'*205)
    yield 'dense',b'\n'*4096
    yield 'mixed',(b'Q'*40+b'\r\n\n\t\0\r'+b'\xff'*41+b'\r')*49
    yield 'truncated-CR',b'x'*4095+b'\r\na'
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('elf',type=Path);p.add_argument('--baseline',type=Path)
    p.add_argument("--actions",action="store_true")
    p.add_argument("--body-only",action="store_true",help="allow intentional chrome changes without masking any reader body pixels")
    args=p.parse_args()
    for label,data in cases():
        b=measure(args.elf,data,args.actions,args.body_only)
        if args.baseline:
            a=measure(args.baseline,data,args.actions,args.body_only)
            if len(data)<=4096 or b[2]!=0:
                assert a[:2]==b[:2],label
            print(label,'short index B / open / reopen / nav SUM (instr,reads) / task stack',a[2:],'->',b[2:],flush=True)
        else: print(label,b[2:],flush=True)
