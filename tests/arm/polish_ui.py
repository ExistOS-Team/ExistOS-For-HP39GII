"""Compare V1 and polished headers/Plot Analysis from native ARM 4bpp frames."""
import argparse
from pathlib import Path
from types import SimpleNamespace
from unicorn import UC_HOOK_CODE
from draft_motion import Screen
from desktop_panel import Desktop, Volume, listing
from edition import png
from editor import replay
from fatfs import FatFs
from keypad import run
from ui_design import panels, nib

PLOT = 'SYMB X X2 ENTER . . PLOT . .'
# Forward across both overflow edges and the wrap; backward across the
# wrap and overflowing top edge; then arrows with no mapped menu action.
MOVES = ('DOWN '*9 + 'UP '*9 + 'LEFT RIGHT').split()
X,Y,W,H,N = 32,31,188,13,6


def paint_test(elf, reference=False, force=False):
    begin=PLOT.split()
    # Explicit reference redraw follows each press on the same live state.
    keys=begin+['MATH']+[k for m in MOVES for k in ([m,'.'] if force else [m])]+['F6']
    costs=[]
    expected=(0,0)
    states=[]
    plot=opened=last=screen=None
    work=0
    def instruction(*_):
        nonlocal work
        work+=1
    def observe(c,key,fb):
        nonlocal screen,work,plot,opened,last,expected
        if key is None:
            screen=Screen(SimpleNamespace(c=c,u=c.u,fb=fb))
            if not force: c.u.hook_add(UC_HOOK_CODE,instruction)
            return
        pixels=screen.lcd.area()
        frame=bytes(screen.image())
        assert frame==screen.lcd.pixels,('incomplete LCD submission',key)
        rects=list(screen.lcd)
        screen.lcd.clear()
        ops,work=work,0
        i=len(states)
        states.append(frame)
        if i==len(begin)-1: plot=frame
        if i<len(begin): return
        if i==len(keys)-1:
            assert frame==plot,'graph/trace/labels not restored'
            return
        if key=='.' and force:
            assert frame==last,('forced repaint mismatch',i)
            assert pixels>=256*127
            return
        if key=='MATH': opened=frame
        prev,first=expected
        if key in ('UP','DOWN'):
            sel=(prev+(-1 if key=='UP' else 1))%9
            first=max(0,sel-N+1) if reference else max(sel-N+1,min(first,sel))
        else: sel=prev
        if key=='MATH':
            assert nib(frame,32,33)==1
        else:
            assert frame[:29*128]==opened[:29*128],('top changed on selection',key)
            assert frame[109*128:]==opened[109*128:],('footer changed on selection',key)
            assert all(30<=l<=r<=224 and Y<=t<=b<Y+N*H for l,t,r,b in rects),rects
            (old,_)=expected
            if sel==old: assert not rects and pixels==0,key
            elif not reference and first==expected[1]:
                assert rects==[(32,Y+min(sel,old)*H-first*H,
                                219,Y+max(sel,old)*H-first*H+H-2)],(key,sel,first,rects)
            if not force: costs.append((ops,pixels))
        for r in range(N):
            y=Y+r*H
            focused=first+r==sel
            assert nib(frame,X,y+2)==(1 if focused else 15),(key,sel,first,r)
            assert nib(frame,X+2,y+2)==(13 if focused else 15),(key,sel,first,r)
        thumb=Y+(26*first)//3
        assert [i for i in range(Y,Y+N*H) if nib(frame,222,i)==6]==list(range(thumb,thumb+52)),(key,sel,first)
        last,expected=frame,(sel,first)
        if force and key!='MATH': c.u.mem_write(c.sym['UIForceRefresh'],bytes((1,)))
    run(elf,FatFs(), ' '.join(keys)+' HOME', observe=observe)
    if not force:
        print(elf,'normal move instructions/pixels',tuple(map(sum,zip(*costs))),
              'wrapping UP/DOWN and unmapped LEFT/RIGHT; areas', [p for _,p in costs],flush=True)
    return states


def key_equivalents(elf):
    # Cross a page boundary to item 7. All three ways of selecting it
    # must still open and close the exact same Window Setup dialog.
    setup=replay(elf,PLOT+' MATH 7 F6')[0]
    assert setup[-1].frame==setup[-4].frame
    for confirm in ('ENTER','F5'):
        result,_=replay(elf,PLOT+' MATH '+'DOWN '*6+confirm+' F6')
        assert [t.frame for t in result[-2:]]==[t.frame for t in setup[-2:]]
    on,_=replay(elf,PLOT+' MATH UP UP ON MATH F6')
    assert on[-1].frame==on[-3].frame
    assert on[-2].frame==setup[-3].frame
    assert on[-1].frame==setup[-1].frame
    print('PASS digit 7 / ENTER / F5; ON / F6; re-open resets viewport',flush=True)


def gallery(elf, light=False):
    for tag,frames in panels(elf):
        if light: assert all(f[13*128:14*128]==bytes((0xbb,))*128 for f in frames),tag
        yield tag,frames
    keys=[PLOT,PLOT+' MATH '+'DOWN '*5,PLOT+' MATH '+'DOWN '*6,PLOT+' MATH '+'DOWN '*6+' UP']
    frames=[replay(elf,k)[0][-1].frame for k in keys]
    yield '05-Plot-Focus',frames


def capture(new,old,out,original=None):
    refs=[list(gallery(old)),list(gallery(new,True))]
    if original: refs.insert(0,list(gallery(original)))
    out.mkdir(parents=True,exist_ok=True)
    # The first four galleries use the same screen samples as the first
    # handoff. The fifth illustrates exactly when the menu scrolls.
    for groups in zip(*refs):
        tag=groups[0][0]
        assert all(name==tag for name,_ in groups)
        frames=[raw for row in zip(*(images for _,images in groups)) for raw in row]
        png(out/(tag+'.png'),frames,2 if original else 3,len(groups))


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    p.add_argument('--baseline',type=Path,required=True)
    p.add_argument('--original',type=Path)
    p.add_argument('--images',type=Path)
    a=p.parse_args()
    if a.images: capture(a.elf,a.baseline,a.images,a.original)
    else:
        paint_test(a.baseline,reference=True)
        paint_test(a.elf)
        paint_test(a.elf,force=True)
        key_equivalents(a.elf)
        print('PASS actual LCD transfers and both scroll edges against forced repaints',flush=True)
