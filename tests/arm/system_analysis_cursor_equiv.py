#!/usr/bin/env python3
"""Byte-by-byte LCD-commit equivalence vs the complete-redraw system analyzer.
Uses linked ARM and actual dirty-area callback; every committed frame must
equal the firmware framebuffer (editor.replay) and frozen reference pixels.
"""
import argparse, hashlib, json
from pathlib import Path
from editor import replay
from keypad import run, ENGINE, TEXT, word
from fatfs import FatFs
from wrap_feedback import volume
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_SP

CUBIC='SH F5 6 1 1 6 DOWN LEFT 3 LEFT 3 LEFT 1'
AXIS='SH F5 6 1 DOWN LEFT 0 LEFT 1'
ROUTES={
    'gain':'SH F5 6 1 F3 LEFT LEFT RIGHT LEFT RIGHT UP DOWN LEFT DOWN . SH . F4 F6 F3 F3',
    'phase':CUBIC+' F5 2 LEFT RIGHT RIGHT LEFT UP UP DOWN RIGHT LEFT F1 F2 F3 F3',
    'nyquist':CUBIC+' F5 3 LEFT RIGHT LEFT UP DOWN UP UP RIGHT LEFT F4 F6 F3 F3',
    'cubic-locus':CUBIC+' F5 4 LEFT RIGHT LEFT UP DOWN UP UP MATH MATH MATH RIGHT LEFT F3 F3',
    'step':'SH F5 6 1 DOWN LEFT LEFT 1 F5 5 LEFT RIGHT LEFT UP DOWN UP UP RIGHT LEFT F4 F6 F3 F3',
    'axis-error':AXIS+' F3 '+'UP '*5+'F5 RIGHT LEFT F2 F1 F3 F3',
    'margin-list':CUBIC+' F5 7 RIGHT LEFT UP DOWN . F2 F1',
    'root-list':CUBIC+' F5 6 RIGHT LEFT UP DOWN F2 F1',
}
MODES=('gain','phase','nyquist','cubic-locus','step')

def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def check(reference,candidate,out):
    results={}
    for name,keys in ROUTES.items():
        old,oh=replay(reference,keys,insns=True,blink=(name=='gain'))
        new,nh=replay(candidate,keys,insns=True,blink=(name=='gain'))
        assert oh==nh,(name,'history differs')
        assert len(old)==len(new)
        rows=[]
        for i,(a,b) in enumerate(zip(old,new)):
            assert a.key==b.key,(name,i,a.key,b.key)
            assert a.frame==b.frame,(name,i,a.key,'different committed LCD',hashlib.sha256(a.frame).hexdigest(),hashlib.sha256(b.frame).hexdigest())
            rows.append(dict(index=i,key=a.key,old_pixels=a.pixels,new_pixels=b.pixels,
                             old_instructions=a.work,new_instructions=b.work,
                             frame_sha256=hashlib.sha256(b.frame).hexdigest()))
        data=[r for r in rows if r['key'] in ('RIGHT','LEFT','UP','DOWN') and r['index']>keys.split().index('F3' if name=='gain' else 'F5')+1]
        if name in MODES:
            # Every route starts at first sample; LEFT cannot change it.
            start=keys.split().index('F3') if name=='gain' else keys.split().index('F5',2)
            if name!='gain':start+=1 # mode number opens the plot
            i=start+1
            assert old[i].key==new[i].key=='LEFT'
            assert new[i].frame==new[i-1].frame,(name,'boundary should not change image')
            assert new[i].pixels==0,(name,'boundary should not redraw',new[i].pixels)
            changed=[r for r in rows[i+1:] if r['key'] in ('RIGHT','LEFT','UP','DOWN') and r['frame_sha256']!=rows[r['index']-1]['frame_sha256']]
            assert changed and any(r['new_pixels']<r['old_pixels'] for r in changed),(name,'no cursor pixel saving')
            reduced=[r for r in changed if r['new_pixels']<r['old_pixels']]
            print('CURSOR',name,'changed',len(changed),'reduced',len(reduced),'pixels',[(r['old_pixels'],r['new_pixels']) for r in reduced],flush=True)
        results[name]=rows
        print('PASS',name,len(rows),'same committed LCD frames',flush=True)
    payload=dict(reference_sha256=sha(reference),candidate_sha256=sha(candidate),routes=results)
    if out:out.write_text(json.dumps(payload,indent=2)+'\n')
    print('PASS',sum(map(len,results.values())),'committed LCD frames exactly match complete-redraw reference',flush=True)
def force_compare(elf,out,zh=False):
    # The candidate renders the state by the optimized route, then the test
    # raises the same firmware refresh flag used by physical resume, and on
    # the following idle frame requires an actual full redraw of that state.
    saved={}
    for name,seq in (
        ('gain','SH F5 6 1 F3 LEFT RIGHT . UP . DOWN .'),
        ('phase',CUBIC+' F5 2 RIGHT . UP . DOWN .'),
        ('nyquist',CUBIC+' F5 3 RIGHT . UP . DOWN .'),
        ('cubic-locus',CUBIC+' F5 4 RIGHT . UP . MATH . RIGHT . LEFT .'),
        ('step','SH F5 6 1 DOWN LEFT LEFT 1 F5 5 RIGHT . UP . DOWN .'),
        ('axis-error',AXIS+' F3 '+'UP '*5+'F5 RIGHT . LEFT .'),
    ):
        keys=seq.split(); frames=[]; pixels=0; panel=bytearray(128*127)
        def obs(c,key,fb):
            nonlocal pixels
            u=c.u
            if key is None:
                def transfer(uc,pc,size,opaque):
                    nonlocal pixels
                    buf,x0,y0,x1=[uc.reg_read(UC_ARM_REG_R0+i) for i in range(4)]
                    y1=c.read32(uc.reg_read(UC_ARM_REG_SP))
                    assert buf==fb and 0<=x0<=x1<256 and 0<=y0<=y1<127
                    pixels+=(x1-x0+1)*(y1-y0+1);src=uc.mem_read(fb,len(panel))
                    for y in range(y0,y1+1):
                        start=y*128+(x0>>1);stop=y*128+(x1>>1)+1
                        if x0&1:panel[start]=(panel[start]&240)|(src[start]&15);start+=1
                        if not x1&1:stop-=1;panel[stop]=(panel[stop]&15)|(src[stop]&240)
                        panel[start:stop]=src[start:stop]
                callback=ENGINE+0x7f00
                u.mem_write(callback,bytes.fromhex('1eff2fe1'));u.mem_write(TEXT+56,word(callback))
                u.hook_add(UC_HOOK_CODE,transfer,begin=callback,end=callback)
            else:
                assert panel==u.mem_read(fb,len(panel)),(name,key,'dirty region incomplete')
                frames.append((key,pixels,bytes(panel)));pixels=0
                if len(frames)<len(keys) and keys[len(frames)]=='.':
                    assert 'UIForceRefresh' in c.sym
                    u.mem_write(c.sym['UIForceRefresh'],b'\1')
        run(elf,volume(int(zh),zh),seq+' HOME',observe=obs,settings=True)
        rows=[]
        for i,f in enumerate(frames):
            if f[0]=='.':
                prev=frames[i-1]
                assert f[1]>=32512,(name,i,'forced refresh did not perform full LCD transfer',f[1])
                assert f[2]==prev[2],(name,i,'candidate incremental differs from its own full renderer')
                rows.append(dict(key=prev[0],partial_pixels=prev[1],forced_full_pixels=f[1],lcd_sha256=hashlib.sha256(f[2]).hexdigest()))
        saved[name]=rows
        print('PASS candidate partial/full',name,rows,flush=True)
    if out:out.write_text(json.dumps({'elf_sha256':sha(elf),'language':'zh' if zh else 'en','routes':saved},indent=2)+'\n')
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('reference',type=Path);p.add_argument('candidate',type=Path);p.add_argument('--out',type=Path);p.add_argument('--force-only',action='store_true');p.add_argument('--zh',action='store_true')
    a=p.parse_args()
    if not a.force_only:check(a.reference,a.candidate,a.out)
    if a.force_only:force_compare(a.candidate,a.out,a.zh)
