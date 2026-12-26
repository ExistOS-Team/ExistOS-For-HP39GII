"""Shared Datum glyph optimization, linked ARM renderer; no physical latency claims."""
import argparse
import hashlib
import random
import struct
from collections import Counter
from calc import Calc, FatFs, ENGINE
from desktop_panel import Desktop, Volume, listing
from unicorn import UC_HOOK_CODE


class Instructions:
    def __init__(self,c):
        self.n=0
        c.u.hook_add(UC_HOOK_CODE,self.bump)
        c.u.ctl_flush_tb()
    def bump(self,*args): self.n+=1
    def marker(self): return self.n
    def since(self,start): return self.n-start


def glyphs(path):
    c=Calc(path,volume=FatFs(),ui=True)
    timer=Instructions(c)
    obj,arena=ENGINE+128,ENGINE+512
    rng=random.Random(1222)
    seed=bytes(rng.randrange(256) for _ in range(128*127+64))
    totals=Counter()
    count=0
    for height,font in ((8,'VGA_Ascii_5x8'),(12,'orp_Ascii_6x12')):
        raw=bytes(c.u.mem_read(c.sym[font],height*95))
        for ch in range(32,127):
            shape=raw[(ch-32)*height:(ch-31)*height]
            for x in (0,1,2,3,4,5,6,7,249,250,251):
                y=3+(ch*17+x*11)%(125-height)
                fg=rng.randrange(256); bg=rng.randrange(256)
                clip=(1,1,254,125) if x>248 else (0,0,255,126)
                frame=bytearray(seed)
                l,t,r,b=clip
                for a,bits in enumerate(shape):
                    for d in range(6):
                        if not (l<=x+d<=r and t<=y+a<=b): continue
                        off=32+(y+a)*128+(x+d)//2
                        color=(fg if (bits<<d)&128 else bg)>>4
                        frame[off]=(frame[off]&240)|color if (x+d)&1 else (frame[off]&15)|(color<<4)
                c.u.mem_write(arena,seed)
                header=struct.pack('<I?3x12iI',arena+32,False,256,127,128,1,256,127,-1,-1,*clip,0)
                c.u.mem_write(obj,header)
                start=timer.marker()
                c.call(c.sym['_ZN10UI_Display15draw_char_asciiEiichhs'],obj,x,y,ch,stack=struct.pack('<iii',height,fg,bg))
                instr=timer.since(start)
                assert c.u.mem_read(arena,len(seed))==frame,(height,ch,x,y,fg,bg)
                bounds=(max(x,l),max(y,t),min(x+5,r),min(y+height-1,b))
                assert c.u.mem_read(obj,60)==header[:24]+struct.pack('<4i',*bounds)+header[40:]
                group='clipped' if x+5>r else 'opaque-odd' if x&1 else 'opaque-even'
                totals[group]+=instr
                count+=1
    print(path,'independent reference glyphs',count,'instructions',dict(totals))
    return totals


def daily(path):
    # Navigation through real desktop entry and file list. Explicitly include
    # Term tab, whose cells use opaque 6px text. The fixture models FatFs only.
    files=listing(48)
    d=Desktop(path,Volume({b'/':files}),counter=Instructions)
    groups=(('apps','RIGHT DOWN LEFT UP'),('files','F2 DOWN DOWN UP UP'),
            ('term','F3 1 2 3 BS . .'),('set','F5 DOWN UP DOWN UP'),('apps-return','F1 RIGHT LEFT'))
    frames=[];totals={}
    for name,route in groups:
        start=len(d.cost)
        for key in route.split(): frames.append(d.tick(key))
        sample=d.cost[start:]
        totals[name]=(sum(t[1] for t in sample),sum(t[2] for t in sample))
    print(path,'daily desktop frames',len(frames),hashlib.sha256(b''.join(frames)).hexdigest(),totals)
    return frames,totals


def terminal(path):
    d=Desktop(path,Volume(),counter=Instructions)
    d.tick('F3',delta=0)
    frames=[]
    cases=['1','2','LEFT','3','BS','ON']+['4']*44+['BS']*7+['ON','5','6','ON']
    for key in cases:
        frames.append(d.verify(key,delta=0))
    shell=d.c.read32(d.sym['console'])
    assert shell
    # Continue through actual terminal output entry. The key event replay
    # has finished; the ARM calls below use the fixture's isolated stack.
    ptr=ENGINE+0x7000
    report=[]
    for line in (b'',b'hello',b'\r',b'\n',b'world',b'\b\b',b'X'*42,b'\b'*45,
                 b'A'*86,b'\n\n',b'L1\nL2\nL3\n',b'line\n'*15,b'after scroll',b'\b'*13):
        d.u.mem_write(ptr,line+b'\0')
        d.boxes.clear()
        start=d.counter.marker()
        d.c.call(d.sym['_ZN9SimpShell4putsEPKc'],shell,ptr)
        pixels=sum((r-l+1)*(b-t+1) for l,t,r,b in d.boxes)
        insns=d.counter.since(start)
        normal=bytes(d.panel)
        assert normal==d.u.mem_read(d.framebuffer,len(normal))
        d.c.call(d.sym['_ZN9SimpShell7refreshEv'],shell)
        assert normal==d.panel,(line[:20],len(line))
        frames.append(normal)
        report.append((repr(line[:12]),len(line),pixels,insns))
    print(path,'terminal key/full repaint and output frames',len(frames),'output (prefix,len,pixels,instructions)',report)
    return frames


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf');p.add_argument('--baseline');p.add_argument('--glyph-only',action='store_true')
    a=p.parse_args()
    new=glyphs(a.elf)
    if not a.glyph_only: frames,work=daily(a.elf);term=terminal(a.elf)
    if a.baseline:
        old=glyphs(a.baseline)
        print('Opaque speedups', {k:round(old[k]/new[k],3) for k in new})
        if not a.glyph_only:
            baseline,prior=daily(a.baseline)
            assert terminal(a.baseline)==term,'terminal frame differences'
            # Source changes may legitimately alter UI outside this local patch.
            # Any discrepancy is reported rather than silently counted as speedup.
            assert baseline==frames, 'desktop frame differences require review'
            print('Desktop old -> new',prior,work)
