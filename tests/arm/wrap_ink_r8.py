"""Wrap corners alone disappear on the linked Calc/SYMB LCD output."""
from pathlib import Path
import argparse
from editor import replay

def px(img,x,y):
    b=img[y*128+x//2]
    return (b & 15) if x&1 else b>>4

def check(old,new=None):
    for label,prefix,y,left,right in (
        ('Calc','X PLUS 3',96,9,27),
        ('SYMB','SYMB DOWN ENTER X PLUS 3',39,62,80),
    ):
        # One, two, three selected cells; retreat to two and then cancel.
        seq=prefix+' SH F1 LEFT LEFT LEFT RIGHT F6'
        a,old_hist=replay(old,seq,True)
        b,new_hist=replay(new,seq,True) if new else (None,old_hist)
        assert new_hist==old_hist
        for i,t in enumerate(a):
            width={len(a)-5:6,len(a)-4:12,len(a)-3:18,len(a)-2:12}.get(i,0)
            corners={(x,yy) for yy in (y,y+11) for x in
                     list(range(right-width,right-width+3))+list(range(right-3,right))} if width else set()
            if width:
                assert right-18==left
                assert all(px(t.frame,x,yy)==1 for x,yy in corners),(label,i,corners)
                assert any(px(t.frame,x,y+2)==11 for x in range(right-width,right)),(label,i)
            if b:
                other=b[i]
                assert t.key==other.key and 0<=t.pixels-other.pixels<=(72 if width else 0),(label,i,t.pixels,other.pixels)
                diffs={(x,yy) for yy in range(127) for x in range(256)
                       if px(t.frame,x,yy)!=px(other.frame,x,yy)}
                assert diffs==corners,(label,i,diffs,corners)
                assert all(px(other.frame,x,yy)==11 for x,yy in corners),(label,i)
        print('PASS',label,'all four 3-pixel corners, paper and cancel',flush=True)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path,nargs='?')
    p.add_argument('--baseline',type=Path,required=True)
    a=p.parse_args()
    check(a.baseline,a.elf)
