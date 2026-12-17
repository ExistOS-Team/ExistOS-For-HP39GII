"""Packed Calc history: real keys, identical legacy bytes, migration and restart."""
import argparse
from pathlib import Path
from unicorn import UC_HOOK_CODE
from fatfs import FatFs,snapshot
from history_io import commit
from keypad import run
from vrom_workflow import Counter
HP,HA='/calc_history.txt','/calc_history.bak'
XP,XA='/history5.txt','/history5.bak'

def row(i):return f'E\t{i}\t{i}\n'.encode()
def rows(a,b):return b''.join(row(i) for i in range(a,b))
def play(elf,files,keys):
    v=FatFs(files);run(elf,v,keys+' HOME');return v

class Meter(Counter):
    def __init__(self,c):
        self.insns=0
        super().__init__(c)
        c.u.hook_add(UC_HOOK_CODE,self.code)
        c.u.ctl_flush_tb()
    def code(self,*_):self.insns+=1
    def marker(self):return (self.insns,self.reads)

def workloads(elf,data,expanded=False):
    saved={(XP if expanded else HP):snapshot(4,data)}
    v=FatFs(saved)
    records=[];meter=None;alloc=[]
    def watch(c,key,fb):
        nonlocal meter
        if key is None:
            from unicorn.arm_const import UC_ARM_REG_R0
            meter=Meter(c)
            addr=c.sym['malloc']&~1
            c.u.hook_add(UC_HOOK_CODE,lambda u,*_: alloc.append(u.reg_read(UC_ARM_REG_R0)),begin=addr,end=addr)
        else:
            cur=(v.reads,v.read_bytes)
            records.append((key,meter.marker(),cur))
    run(elf,v,'UP SH UP DOWN UP F6 UP F6 HOME',observe=watch)
    assert v.files==saved and not v.writes
    return max(alloc),records

def main(elf,old):
    initial={HP:snapshot(34,rows(11,31)),HA:snapshot(33,rows(10,30))}
    legacy21=rows(11,31)+row(7)
    # 21st real result upgrades; entirely separate files, no legacy rewrite.
    v=play(elf,initial,'7 ENTER . .');assert v.writes==1
    first={**initial,XP:snapshot(1,legacy21)}
    assert v.files==first
    # A seeded 63-card archive with identical visible formatting and a
    # real append plus restart at each step, preserving slot generations.
    b={**initial,XP:snapshot(32,rows(101,164))}
    v=play(elf,b,'7 ENTER . .')
    both={**b,XA:snapshot(33,rows(101,164)+row(7))}
    assert v.files==both
    v=play(elf,both,'8 ENTER . .')
    active=rows(102,164)+row(7)+row(8)
    assert v.files[XP]==snapshot(34,active) and v.files[XA]==both[XA]
    # Search, move, edit-copy and remove (never mutate other persisted slots).
    deleted=play(elf,v.files,'UP SH UP DOWN F5 F6')
    assert deleted.files[XA]==snapshot(35,row(102)+rows(104,164)+row(7)+row(8))
    copied=play(elf,deleted.files,'1 0 4 SH F3 F1 ENTER . .')
    assert copied.files[XP]==snapshot(36,row(102)+rows(104,164)+row(7)+row(8)+row(104)),copied.files[XP]
    # If no valid R5 slot exists, a torn first write preserves all old bytes
    # and shows legacy read-only. A later torn write can use last valid R5.
    for cut in (0,24,25,55):
        t=commit(elf,initial,cap=cut)
        assert t.files=={**initial,XP:snapshot(1,legacy21)[:cut]}
        restored=play(elf,t.files,'5 ENTER . .')
        assert restored.files==t.files and not restored.writes
        t=commit(elf,both,cap=cut)
        assert t.files[XA]==both[XA] and t.files[XP]==snapshot(34,rows(102,164)+row(7)+row(7))[:cut]
        recovered=play(elf,t.files,'8 ENTER . .')
        assert recovered.files[XP]==snapshot(34,active)
    # Mixed maximum records still keep twenty, and alternate/error payloads
    # are not rewritten; pressure/drop is chronological with complete cards.
    giant=b'E\t'+b'1'*191+b'\t'+b'9'*255+b'\n'
    almost={XP:snapshot(7,giant*20)}
    v=play(elf,almost,'7 ENTER . .')
    assert v.files[XA]==snapshot(8,giant*19+row(7))
    modes={XP:snapshot(23,b'A\t1/3\t0.333333333333\t1/3\n!\t0/0\tundefined\n'+rows(1,50))}
    v=play(elf,modes,'7 ENTER . .')
    assert v.files[XA]==snapshot(24,modes[XP][25:]+row(7))
    # Rolling back twice writes only the legacy snapshots. Re-upgrading
    # opens the unchanged canonical archive rather than guessing a merge.
    cleared=play(elf,copied.files,'F5 8 ENTER')
    assert cleared.files[XA]==snapshot(37,b'') and cleared.files[HP]==initial[HP]
    fresh=play(elf,cleared.files,'6 ENTER . .')
    assert fresh.files[XP]==snapshot(38,row(6)) and fresh.files[HA]==initial[HA]
    if old:
        r=play(old,copied.files,'9 ENTER . .')
        r=play(old,r.files,'6 ENTER . .')
        assert r.files[XP]==copied.files[XP] and r.files[XA]==copied.files[XA]
        upgraded=play(elf,r.files,'8 ENTER . .')
        expected=(rows(104,164)+row(7)+row(8)+row(104)+row(8))
        assert upgraded.files[XA]==snapshot(37,expected)
        print('R4 20 short',workloads(old,rows(100,120)),flush=True)
        print('R4 20 maximum-length',workloads(old,giant*20),flush=True)
    print('R5 20 short',workloads(elf,rows(100,120)),flush=True)
    print('R5 20 maximum-length',workloads(elf,giant*20),flush=True)
    print('R5 64 short',workloads(elf,rows(100,164),True),flush=True)
    print('PASS history R5 first 21st migration, 64 cap, search+copy, tears, mixed and rollback',flush=True)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('elf',type=Path);p.add_argument('--baseline',type=Path)
    a=p.parse_args();main(a.elf,a.baseline)
