"""Normal in-bounds 4bpp canvas: linked ARM text vs independent per-pixel reference."""
from pathlib import Path
import random,sys,struct
from calc import Calc,FatFs,ENGINE
from unicorn.arm_const import UC_ARM_REG_R0
def run(elf):
 c=Calc(elf,volume=FatFs(),ui=True);u=c.u; obj=ENGINE+128;buf=0x4120000;txt=buf+0x1000
 u.mem_map(buf,0x2000);W,H=96,40;st=W//2;rng=random.Random(40821)
 fonts={h:bytes(u.mem_read(c.sym[n],95*h)) for h,n in [(8,'VGA_Ascii_5x8'),(12,'orp_Ascii_6x12'),(16,'VGA_Ascii_8x16')]}
 def reset(clip):
  seed=rng.randbytes(st*H);u.mem_write(buf,seed);u.mem_write(obj,struct.pack('<I?3x12iI',buf,False,W,H,st,1,W,H,-1,-1,*clip,0));return bytearray(seed)
 def ink(a,x,y,fg):
  j=y*st+x//2;q=fg>>4
  a[j]=(a[j]&0xf0)|q if x&1 else (a[j]&15)|(q<<4)
 def letter(a,ch,x,y,h,fg,bg,clip):
  l,t,r,b=clip;w=8 if h==16 else 6
  for j in range(h):
   v=fonts[h][(ch-32)*h+j]
   for i in range(w):
    if l<=x+i<=r and t<=y+j<=b:
     if v & (128>>i):ink(a,x+i,y+j,fg)
     elif bg!=-1:ink(a,x+i,y+j,bg)
 count=0
 for h in (8,12,16):
  for ch in range(32,127):
   for offset in range(8):
    for mode in range(3):
     x=16+offset;y=7
     clip=(0,0,W-1,H-1) if mode==0 else (x+1,y+2,x+4,y+h-2) if mode==1 else (x+2,y,x+5,y+h-1)
     fg=rng.randrange(256);bg=rng.randrange(256) if mode==2 else -1
     a=reset(clip);letter(a,ch,x,y,h,fg,bg,clip);c.call(c.sym['_ZN10UI_Display15draw_char_asciiEiichhs'],obj,x,y,ch,stack=struct.pack('<III',h,fg,bg&0xffffffff))
     assert u.mem_read(buf,len(a))==a,(h,ch,offset,mode);count+=1
 print('PASS',count,'single-cell images (ASCII 32..126, 8 alignments, three heights, transparent/opaque and clipped)',flush=True)
 nrows=0
 for h in (8,12):
  for ch in range(32,127):
   for offset in range(8):
    x=8+offset;y=8;n=2+(ch%9); chars=bytes(([ch,32,126,97,36,88,95,66,32,35]*2)[:n]);u.mem_write(txt,chars+b'\0')
    fg=rng.randrange(256);clip=(0,0,W-1,H-1);a=reset(clip);take=n-int(n%4==1)
    for i,v in enumerate(chars[:take]):letter(a,v,x+6*i,y,h,fg,-1,clip)
    got=c.call(c.sym['_ZN10UI_Display9drawText6EiiihPKci'],obj,x,y,h,stack=struct.pack('<III',fg,txt,n))
    assert got==take and u.mem_read(buf,len(a))==a,(h,ch,offset,n,got,take);nrows+=1
 print('PASS',nrows,'multi-cell images, opaque background not assumed',flush=True)
if __name__=='__main__':run(Path(sys.argv[1]))
