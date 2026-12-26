"""Exercise the Study Desk through both real entry points and the ARM UI loop."""
from pathlib import Path
import hashlib, argparse
from fatfs import FatFs
from keypad import run, KEYS

def check(elf,screen=None):
    KEYS.update(A=24,B=33,C=26,D=19,E=32,F=41,POW=49,ALPHA=56)
    samples=[
        ('desk','1 F2 0 F5',True,'32','32'),
        ('guide','F4 F4 RIGHT RIGHT RIGHT RIGHT RIGHT RIGHT F6 1 F2 0 F5',True,'32','32'),
        ('draft','2 PLUS SH F5 1 F2 0 ENTER',False,'2+32','34'),
        ('feet','F5 0 1 F3 1 2 ENTER',False,'3.6576',None),
        ('speed','SH F5 1 F2 F2 F2 1 0 F5',False,'36','36'),
        ('gravity','0 DOWN F5',True,'((980665/100000)_(m/s^2))','(196133/20000)_(m/s^2)'),
        ('gravity_plain','0 DOWN F3 F5',True,'(980665/100000)','196133/20000'),
        ('charge','SH F5 0 RIGHT F5',False,'((1602176634*10^(-28))_C)',None),
        ('speed_unit','0 F4',True,'(299792458_(m/s))','299792458_(m/s)'),
        ('alpha_dimless','0 UP UP UP UP UP F4',True,'7.2973525643e-3',None),
        ('xor','SH F5 9 F4 F6 F4 F6 F3 F3 1 ENTER F5',False,'254','254'),
        ('minus','9 DOWN F F F F F2 RIGHT F5',True,'(-1)','-1'),
        ('signed','9 F2 NEG 3 2 7 6 8 SLASH 2 ENTER ENTER',True,'(-16384)','-16384'),
        ('wide','SH F5 9 F1 F1 DOWN '+' '.join(['F']*16)+' F5',False,'18446744073709551615','18446744073709551615'),
        ('cancel','6 UP F6 0 F6 9 F6 1 F6 F6 7',True,'7','7'),
        ('absolute','1 F2 NEG 2 7 4 ENTER BS 3 ENTER',True,'(-459.4)',None),
        ('mil','1 F2 F3 NEG 4 5 9 DOT 6 7 DOWN RIGHT RIGHT F5',True,'0','0'),
        ('scientific','1 F2 F2 F2 1 POW NEG 3 F5',True,'0.0036',None),
        ('pending','9 5 PLUS 6 F6 F5',True,'5','5'),
        ('division','9 5 SLASH 0 ENTER F6 F5',True,'5','5')
    ]
    rows={}
    for tag,keys,direct,expected,answer in samples:
        vol=FatFs()
        screens=[]
        def track(c,key,fb):
            if key is None:return
            frame=bytes(c.u.mem_read(fb,128*127))
            if screen:screen(tag,len(screens),key,frame)
            screens.append(hashlib.sha256(frame).hexdigest())
        run(elf,vol,keys+' ENTER . . HOME',desk=direct,observe=track)
        h=vol.files.get('/calc_history.txt',b'')
        prefix=b'E\t'+expected.encode()+b'\t'
        assert h.count(prefix)==1,(tag,expected,h)
        result=h.split(prefix)[1].split(b'\n')[0].split(b'\t')[0]
        assert result and (answer is None or result==answer.encode()),(tag,h)
        assert vol.writes==1
        rows[tag]={'frames':screens,'history':h.hex()}
        print('PASS',tag,len(screens),result.decode(errors='replace'))
    return rows
def focus_check(elf, baseline=None, image=None):
    from editor import replay
    old_seq='SH F5 RIGHT RIGHT DOWN LEFT LEFT UP'
    seq='SH F5 F4 RIGHT RIGHT DOWN LEFT LEFT UP'
    ticks,h=replay(elf,seq,insns=True)
    assert not h and ticks[2].frame==ticks[-1].frame
    def shade(raw,x,y):
        return (raw[y*128+x//2]>>(0 if x%2 else 4)) & 15
    for current,tick in zip((0,1,2,5,4,3,0),ticks[2:]):
        for j in range(9):
            x,y=6+84*(j%3),17+27*(j//3)
            assert shade(tick.frame,x+3,y+3)==(13 if current==j else 15),(j,current)
    pixels=[t.pixels for t in ticks[3:]]
    assert all(0<p<256*127 for p in pixels),pixels
    print('PASS Lab focus, scroll cycle frame identity and partial transfer:',pixels)
    if baseline:
        before,bh=replay(baseline,old_seq,insns=True)
        assert bh==h
        def totals(ts,i):
            return sum(t.work for t in ts[1:i]), sum(t.work for t in ts[i:]), sum(t.pixels for t in ts[i:])
        print('Lab entry to tools instructions, move instructions and move pixels:',totals(before,2),'->',totals(ticks,3))
        route='SYMB SYMB F5 UP SH LEFT'
        a,b=[replay(e,route,insns=True)[0] for e in (baseline,elf)]
        print('Paths plot/pan instruction callbacks:',[t.work for t in a[2:]],'->',[t.work for t in b[2:]])
        if image:
            from edition import png
            png(image,[t.frame for i in (1,4) for t in (before[i],ticks[i+1])],2,2)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    p.add_argument('--focus',action='store_true')
    p.add_argument('--baseline',type=Path)
    p.add_argument('--image',type=Path)
    a=p.parse_args()
    check(a.elf)
    if a.focus: focus_check(a.elf,a.baseline,a.image)
