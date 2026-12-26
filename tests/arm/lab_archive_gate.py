#!/usr/bin/env python3
"""XY Book persistence through physical keys and actual linked ARM/FatFs ABI.

Only the FAT block/file boundary and scheduler are simulated. No host-side
calls into the production serializer and no mutation of Calculator UI state.
"""
from pathlib import Path
import argparse, math, struct, json, hashlib
from unicorn.arm_const import UC_ARM_REG_R0
from keypad import run
from fatfs import FatFs, PRIMARY, snapshot
from wrap_feedback import config
from edition import png

P1,P2='/labxy1.dat','/labxy2.dat'
LFILES=(P1,P2)
BASEVAR=snapshot(8,b'L1\t[1,2,3]\nL2\t[7,8,9]\n')
MISSING=struct.pack('<Q',0x7ff8000000000000)

class BookDisk(FatFs):
    def call(self,u,addr,size,data):
        if self.functions[addr]=='f_open':
            file,ptr,mode=[u.reg_read(UC_ARM_REG_R0+i) for i in range(3)]
            name=bytes(u.mem_read(ptr,32)).split(b'\0')[0].decode()
            if name in LFILES:
                assert file not in self.handles and mode in (1,10)
                result=0
                if mode==10:
                    self.writes+=1
                    assert not self.handles
                    if self.fail_save:result=1
                    else:self.files[name]=b''
                elif name not in self.files:result=4
                if not result:
                    self.handles[file]=[name,0,mode]
                    u.mem_write(file+12,struct.pack('<I',len(self.files[name])))
                    u.mem_write(file+20,struct.pack('<I',0))
                u.reg_write(UC_ARM_REG_R0,result)
                return
        super().call(u,addr,size,data)

def payload(rows,b=(None,None)):
    def number(x):return MISSING if x is None else struct.pack('<d',x)
    return b'LXY\1'+bytes([len(rows)])+number(b[0])+number(b[1])+b''.join(number(x)+number(y) for x,y in rows)

def verified(d):
    out=[]
    for name in LFILES:
        raw=d.files.get(name,b'')
        if len(raw)>=25:
            try:
                g=int(raw[7:15],16)
            except ValueError:continue
            body=raw[25:]
            if raw==snapshot(g,body):out.append((g,body,name))
    return sorted(out)

def make(lang, files=None):
    return BookDisk({'/existos_config.json':config(lang,bool(lang)),PRIMARY:BASEVAR,**(files or {})})

def trace(elf,d,keys):
    from unicorn import UC_HOOK_CODE
    from unicorn.arm_const import UC_ARM_REG_SP
    frames=[];text=[]
    def obs(c,key,fb):
        if key is not None:
            frames.append((key,bytes(c.u.mem_read(fb,128*127)),list(text)));text.clear();return
        for name,off in (('_ZN10UI_Display13draw_text_rawEiihhsPKc',8),('_ZN10UI_Display18draw_text_centeredEiiihhsPKc',12),('_ZN10UI_Display17draw_text_clippedEiiihhsPKc',12)):
            pc=c.sym[name]&~1
            def read(u,*_,offset=off):
                p=c.read32(u.reg_read(UC_ARM_REG_SP)+offset)
                if p:text.append(bytes(u.mem_read(p,96)).split(b'\0')[0].decode('utf-8','replace').lstrip('\x1f'))
            c.u.hook_add(UC_HOOK_CODE,read,begin=pc,end=pc)
    run(elf,d,keys,settings=True,observe=obs)
    assert d.files[PRIMARY]==BASEVAR and d.committed is None
    return frames

OPEN='SH F5 F1'
SAVE='SH F5'
EXIT='APPS HOME'
DISCARD='APPS HOME F5'
ROWS=[(1.,3.),(2.,5.),(3.,7.)]
V1=payload(ROWS)
V2=payload([(4.,3.),(2.,5.),(3.,7.)])

def check(elf,lang,out):
    images=[];results=[]
    def record(test,d,keys,expected=None,assert_files=None):
        frames=trace(elf,d,keys)
        if expected is not None:
            v=verified(d)
            assert v and v[-1][1]==expected,(test,v,expected)
        if assert_files is not None:
            assert {k:d.files.get(k) for k in LFILES}==assert_files,(test,d.files)
        results.append({'name':test,'keys':keys,'archive_writes':d.writes,'verified_generations':[x[0] for x in verified(d)],
                        'screens':[[k,hashlib.sha256(f).hexdigest(),t] for k,f,t in frames]})
        print('PASS',lang,test,flush=True)
        return frames

    d=make(lang)
    f=record('first_save',d,OPEN+' 1 ENTER 3 ENTER 2 ENTER 5 ENTER 3 ENTER 7 ENTER '+SAVE+' '+EXIT,V1)
    images.append(f[-2][1])
    assert verified(d)==[(1,V1,P1)]
    d=make(lang,d.files)
    f=record('load_update_save',d,OPEN+' 4 ENTER '+SAVE+' '+EXIT,V2)
    assert verified(d)==[(1,V1,P1),(2,V2,P2)]
    images.append(f[2][1])
    # Reopen without modification, re-save: bit identical and no new generation.
    before={k:d.files[k] for k in LFILES}
    d=make(lang,d.files)
    record('same_no_rewrite',d,OPEN+' '+SAVE+' '+EXIT,V2,before)
    # Explicit B values travel with the selected column, including exact zero.
    d=make(lang,{P1:snapshot(8,V1)})
    wanted_b=payload(ROWS,(0.,.5))
    record('set_b_both',d,OPEN+' F1 F3 0 F5 F6 RIGHT F1 F3 0 DOT 5 F5 F6 '+SAVE+' '+EXIT,wanted_b)
    d=make(lang,d.files)
    record('reopen_b_clear_y',d,OPEN+' RIGHT F1 F3 F2 F5 F6 '+SAVE+' '+EXIT,payload(ROWS,(0.,None)))
    # Edits in RAM do not write until Shift-F5, even on explicit discard.
    d=make(lang,{P1:snapshot(8,V1)})
    record('discard_does_not_save',d,OPEN+' 9 ENTER '+DISCARD,V1,{P1:snapshot(8,V1),P2:None})
    # Fresh session enters list stats first, not the worksheet. Existing
    # worksheet must be loaded before offering replacement.
    d=make(lang,{P1:snapshot(9,V1)})
    fromlist='SH F5 F3 . 1 . 2 . SH F6'
    before={P1:snapshot(9,V1),P2:None}
    f=record('copy_cancel',d,fromlist+' F6 APPS HOME',V1,before)
    assert any('Replace XY worksheet' in t or '替换XY数据表' in t for _,_,ts in f for t in ts)
    d=make(lang,{P1:snapshot(9,V1)})
    record('copy_accept_unsaved',d,fromlist+' F5 '+DISCARD,V1,before)
    d=make(lang,{P1:snapshot(9,V1)})
    record('copy_accept_saved',d,fromlist+' F5 '+SAVE+' '+EXIT,payload([(1.,7.),(2.,8.),(3.,9.)]))
    # Newest CRC damaged, older valid: restored V1, save repairs only the inactive slot.
    d=make(lang,{P1:snapshot(1,V1),P2:snapshot(2,V2)[:-1]+b'!'})
    f=record('crc_fallback',d,OPEN+' '+SAVE+' '+EXIT,V1)
    assert P1 in d.files and d.files[P1]==snapshot(1,V1)
    images.append(f[2][1])
    # Invalid latest schema is not silently treated as missing. No overwrite.
    for name,fs in [
        ('both_crc_bad',{P1:b'bad',P2:b'bad'}),('schema_unknown',{P1:snapshot(1,b'LXY\2'+V1[4:])}),
        ('schema_oversize',{P1:snapshot(1,b'LXY\1\x19'+V1[5:])}),
        ('schema_infinity',{P1:snapshot(1,V1[:21]+struct.pack('<d',math.inf)+V1[29:])}),
        ('schema_negative_ub',{P1:snapshot(1,V1[:5]+struct.pack('<d',-0.5)+V1[13:])}),
        ('read_error',{P1:snapshot(1,V1),P2:snapshot(2,V2)})]:
        d=make(lang,fs)
        if name=='read_error':d.read_error=P2
        before={k:d.files.get(k) for k in LFILES}
        f=record(name,d,OPEN+' 9 ENTER 1 ENTER '+SAVE+' '+DISCARD,None,before)
        if name=='both_crc_bad':images.append(f[2][1])
    # Interrupted inactive-slot write never mutates the last verified snapshot.
    d=make(lang,{P1:snapshot(7,V1)});d.short_write=19
    record('short_write',d,OPEN+' 4 ENTER '+SAVE+' '+DISCARD)
    assert verified(d)==[(7,V1,P1)] and d.files[P1]==snapshot(7,V1)
    # Missing cells are not zeros. Save complete and incomplete rows; cold load
    # and save again yields the exact same binary payload.
    d=make(lang)
    changed=payload([(0.,None)])
    record('missing_cell',d,OPEN+' 0 ENTER '+SAVE+' '+EXIT,changed)
    before={k:d.files.get(k) for k in LFILES}
    d=make(lang,d.files)
    f=record('missing_cell_reopened',d,OPEN+' '+SAVE+' '+EXIT,changed,before)
    images.append(f[2][1])
    # Load externally constructed representative binary64 extremes and uBs. No
    # reconstruction from displayed 10-digit strings allowed.
    exact=payload([(float.fromhex('0x1.0000000000001p+0'),-0.0),(1e-150,1e150)],(0.,None))
    d=make(lang,{P1:snapshot(18,exact)})
    record('precision_ub_restore',d,OPEN+' '+SAVE+' '+EXIT,exact,{P1:snapshot(18,exact),P2:None})
    out.mkdir(parents=True,exist_ok=True)
    (out/f'archive-{lang}.json').write_text(json.dumps({'elf_sha256':hashlib.sha256(elf.read_bytes()).hexdigest(),'cases':results},ensure_ascii=False,indent=2))
    png(out/f'archive-{lang}.png',images,1,2)

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('out',type=Path);p.add_argument('--lang',choices=(0,1),type=int,required=True)
    a=p.parse_args();check(a.elf,a.lang,a.out)
