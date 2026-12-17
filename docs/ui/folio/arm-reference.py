from pathlib import Path
from PIL import Image
from hashlib import sha256
from polish_ui import gallery
elf=Path('build/catalog-v36/final10/System/sys.elf')
print('ELF',sha256(elf.read_bytes()).hexdigest(), flush=True)
for label,frames in gallery(elf,True):
    def decode(col,row,scale,fn):
        f=Image.open(fn).convert('L')
        x,y=(4+264*col)*scale,(4+135*row)*scale
        p=bytes(f.crop((x,y,x+256*scale,y+127*scale)).resize((256,127),0).tobytes())
        assert all(q%17==0 for q in p)
        return bytes((p[j]//17)*16+p[j+1]//17 for j in range(0,len(p),2))
    paper=Path('build/ui-v36-polish/review/b/docs/ui/paper')/('Paper-'+label+'.png')
    print(label, [sum(a!=b for a,b in zip(frame,decode(2,row,2,paper))) for row,frame in enumerate(frames)],flush=True)
    if label[:2]!='05':
        native=Path('build/ui-v36/review/b/docs/ui/native')/(label+'.png')
        print('Native vs Paper first two columns',sum(decode(c,r,3,native)!=decode(c,r,2,paper) for c in range(2) for r in range(4)),flush=True)
from desktop_panel import Desktop,Volume,listing
d=Desktop(elf,Volume({b'/':listing(31,'reverse')}))
moves=[]
for start in range(6):
    for end in range(6):
        if abs(start//3-end//3)+abs(start%3-end%3)!=1:continue
        d.tick(('HOME '+'RIGHT '*(start%3)+'DOWN '*(start//3)).strip())
        key={-1:'LEFT',1:'RIGHT',3:'DOWN',-3:'UP'}[end-start]
        prev=d.tick(key);r=d.boxes.copy()
        assert prev==d.tick(refresh=True,delta=0)
        moved=sum((x1-x0+1)*(y1-y0+1) for x0,y0,x1,y1 in r)
        wire=sum((x1//3-x0//3+1)*3*(y1-y0+1) for x0,y0,x1,y1 in r)
        moves.append((start,end,r,moved,wire))
print('Apps all adjacent transitions',moves,'panel area/bytes',sum(m[-2] for m in moves),sum(m[-1] for m in moves))

