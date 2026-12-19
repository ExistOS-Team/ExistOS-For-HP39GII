"""End-to-end linked Calc, real configuration and pager-independent 4bpp key frames."""
import argparse
import json
from pathlib import Path
from editor import replay
from fd import H, CFG, KEYS, FatFs, session, snapshot
from keypad import run
from fatfs import snapshot

KEYS.update(ABC=26, POW=49)
SETUP = b'{"calc_natural":true,"calc_auto_solve":true,"language":0}'
TOGGLE='SH HOME F2 F5 F6'
SEED=(b'E\t2+3\t5\nE\t-6\t-6\nE\t1/2\t1/2\nE\t[[1,2],[3,4]]\t[[1,2],[3,4]]\n')

def check(elf):
    def sub(keys,problems):
        v=FatFs({CFG:SETUP})
        req,mode,_=session(elf,keys+' ENTER . .',v)
        assert not mode
        eq=[r[0].decode() for r in req]
        assert eq == [e for e,r in problems],(keys,eq,problems)
        history=v.files.get(H,b'')
        for e,r in problems:
            assert ('E\t'+e+'\t'+r).encode() in history,(keys,history,problems)
    for keys,problems in [
        ('1 ABC 2 RIGHT PLUS 1 ABC 3',[('((1)/(2))+((1)/(3))','5/6')]),
        ('1 ABC 2 RIGHT LEFT BS 3',[('((1)/(3))','1/3')]),
        ('2 TIMES ABC 1 PLUS 2 DOWN BS 3',[('2*((1+2)/(3))','2')]),
        ('SH X2 9 RIGHT LEFT BS 4',[('sqrt(4)','2')]),
        ('ABC 1 DOWN BS 3',[('((1)/(3))','1/3')]),
        ('SIN ENTER 0',[('sin(0)','0')]),
        ('8 SLASH 4 SLASH 2',[('8/4/2','1')]),
        ('ABC 1 PLUS 2 DOWN 3 UP DOWN',[('((1+2)/(3))','1')]),
        ('3 ABC SH X2 1 6',[('((3)/(sqrt(16)))','3/4')]),
        ('X POW 1 SLASH 2',[('x^(1/2)','sqrt(x)')]),
        ('3 X2 BS PLUS 4',[('3^2+4','13')]),
        ('1 PLUS 2 SH F1 F5 ABC 6',[('((1+2)/(6))','1/2')]),
        ('1 PLUS 2 SH F1 F5 ABC BS F6 PLUS 3',[('1+2+3','6')]),
        ('ABC ENTER 2 DOWN ENTER 3',[('((2)/(3))','2/3')]),
        ('3 ABC 4 SH LP ON SH RP',[('((3)/(4))','3/4')]),
        ('3 ABC 4 '+TOGGLE+' '+TOGGLE,[('((3)/(4))','3/4')]),
        ('2 X PLUS 3 SH DOT 7',[('solve(2*x+3=7,x)','list[2]')]),
        ('2 LP 3 PLUS 1 RP',[('2*(3+1)','8')]),
        ('1 SH DOT 2',[('1=2','')]),
        ('X SH DOT 2 F5 F4 3 BS',[('solve(x=2,x)','list[2]')]),
        ('1 PLUS 2 ABC 3 SH F4 SH F4',[('1+((2)/(3))','5/3')]),
    ]: sub(keys,problems)
    print('PASS integrated natural expression, toggle, restoration and submit')
    # A forced framebuffer restore repaints without dispatching an editor
    # action. APPS now correctly cancels a pending structural deletion, so
    # it cannot serve as the full-paint oracle for that transient selection.
    groups=['2','ABC','4','RIGHT','PLUS','SH X2','ABC','7','DOWN','8',
            'RIGHT','RIGHT','LEFT','BS','9','SH F4','SH F4','LEFT','RIGHT','PLUS','3','BS']
    seq=' '.join(g+' .' for g in groups)
    tokens=seq.split()
    v=FatFs({CFG:SETUP,H:snapshot(1,SEED)})
    frames=[]
    def obs(c,key,fb):
        if key is not None:
            frames.append((key,bytes(c.u.mem_read(fb,128*127))))
            if len(frames)<len(tokens) and tokens[len(frames)]=='.':
                c.u.mem_write(c.sym['UIForceRefresh'],b'\1')
    run(elf,v,seq+' HOME',settings=True,observe=obs)
    last_hist=None
    for i,(key,f) in enumerate(frames):
        if key=='.':
            prev=frames[i-1]
            assert prev[1]==f,(i,prev[0],[(j//128,j%128) for j,(a,b) in enumerate(zip(prev[1],f)) if a!=b][:20])
        if frames[0][1][14*128:75*128]!=f[14*128:75*128] and key not in ('F4','.','SH'):
            raise AssertionError(('history moved',i,key))
    print('PASS all 22 focused incremental frames equal full; stable history region y=14..74')
if __name__=='__main__':
    a=argparse.ArgumentParser();a.add_argument('elf',type=Path);check(a.parse_args().elf)
