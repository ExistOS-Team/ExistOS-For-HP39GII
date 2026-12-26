"""Verify actual LCD rail/label geometry on both toolchains against R2 baseline."""
import argparse,json
from pathlib import Path
from desktop_panel import Desktop,Volume
from keypad import run,KEYS
from wrap_feedback import volume
from surface import Surface
from python_app import PythonKeys
from edition import png

W=128
STRIP=slice(112*W,127*W)
LEFT=[0,43,85,128,171,213,256]
def px(frame,x,y):
    b=frame[y*W+x//2]
    return (b&15) if x%2 else b>>4
def rail(frame):
    return frame[112*W:113*W]
def collect(elf,lang,new):
    frames={}
    d=Desktop(str(elf), Volume(files={'/existos_config.json':json.dumps({'language':lang}).encode()}))
    assert d.u.mem_read(d.sym['ui_language_zh'],1)[0]==lang
    for name,key in [('desk-home','HOME'),('desk-on','SH'),('desk-off','SH'),
                     ('desk-files','F2'),('desk-files-on','SH'),('desk-files-off','SH'),
                     ('desk-settings','F5'),('desk-settings-on','SH'),('desk-settings-off','SH')]:
        frames[name]=d.verify(key)
    for tag in ('desk','desk-files','desk-settings'):
        f=frames[tag+'-home'] if tag=='desk' else frames[tag]
        on=frames[tag+'-on'];off=frames[tag+'-off']
        assert f[STRIP]==off[STRIP], (tag,lang,'shift cycle')
        assert f[113*W:]==on[113*W:],(tag,lang,'labels unchanged')
        if new:
            assert f[STRIP]==on[STRIP],(tag,lang,'rail unchanged')
            assert rail(on).count(0xaa)>=110,(tag,lang,'rail color')
            assert f[:14*W]!=on[:14*W],(tag,lang,'header cue absent')
    keys=' . SH SH 1 SH SH BS MATH SH SH F6 '
    seen=[]
    def observe(c,key,fb):
        if key is not None:
            seen.append(bytes(c.u.mem_read(fb,128*127)))
    run(elf,volume(lang,True),keys+' HOME',settings=True,observe=observe)
    for i,(k,f) in enumerate(zip(keys.split(),seen)):
        frames[f'calc-{i}-{k}']=f
    if new:
        for a,b in [(0,1),(1,2),(3,4),(4,5),(7,8),(8,9)]:
            assert rail(seen[a])==rail(seen[b]),('Calc SHIFT rail',lang,a,b)
    s=Surface(elf,direct=True)
    s.u.mem_write(s.c.sym['ui_language_zh'],bytes([lang]))
    s.settle()
    frames['surface-edit']=s.force()
    for name,key in [('surface-edit-on','SH'),('surface-edit-off','SH'),('surface-graph','F5'),
                     ('surface-graph-on','SH'),('surface-graph-off','SH')]:
        f=s.tick(key)
        assert f==s.force(),(lang,name,'partial vs full')
        frames[name]=f
    if new:
        for tag in ('surface-edit','surface-graph'):
            assert rail(frames[tag+'-on'])==rail(frames[tag+'-off']), (lang,tag,'rail')
    s.finish()
    p=PythonKeys(elf,{'/test.py':b'print(3)'})
    p.u.mem_write(p.c.sym['ui_language_zh'],bytes([lang]))
    for n,k in [('python-library','DOWN'),('python-lib-on','SH'),('python-lib-off','SH'),
                ('python-editor','ENTER'),('python-edit-on','SH'),('python-edit-off','SH')]:
        frames[n]=p.tick(k)
    p.finish()
    if new:
        for tag in ('python-lib','python-edit'):
            assert rail(frames[tag+'-on'])==rail(frames[tag+'-off']),(lang,tag,'rail')
    return frames

def compare(before,after,lang):
    # Desktop home uses all six cells in a fixed layout. Exclude one-column
    # separators and two-row active mark; compare precise glyph pixels, not OCR.
    shifted=unchanged=0
    for i in range(6):
        a,b=LEFT[i]+1,LEFT[i+1]-1
        def glyph(frame,dy):
            # Focus mark at center of cell can touch row 113. Its narrow
            # rectangle is intentionally omitted by comparing rows 114..124.
            return [px(frame,x,y+dy) for y in range(114,124) for x in range(a,b)]
        equal=glyph(before,0)==glyph(after,0)
        move=glyph(before,0)==glyph(after,1)
        if lang:
            assert move and not equal,(i,'Han not exactly one row down')
            shifted+=1
        else:
            assert equal,(i,'ASCII moved')
            unchanged+=1
    if lang:
        for i in range(6):
            a,b=LEFT[i]+1,LEFT[i+1]-1
            assert all(px(after,x,126)==14 for x in range(a,b)),('bottom margin',i)
    return shifted,unchanged

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    p.add_argument('--baseline',required=True,type=Path)
    p.add_argument('--out',required=True,type=Path)
    args=p.parse_args();args.out.mkdir(exist_ok=True,parents=True)
    for lang in (0,1):
        old=collect(args.baseline,lang,False);new=collect(args.elf,lang,True)
        assert old.keys()==new.keys()
        shifted,unchanged=compare(old['desk-home'],new['desk-home'],lang)
        # Desktop body is unchanged by softkey baseline fixes.
        assert old['desk-home'][:112*W]==new['desk-home'][:112*W]
        for name,frame in new.items():
            (args.out/f'{lang}-{name}.lcd').write_bytes(frame)
        picks=('desk-home','desk-on','calc-0-.','calc-1-SH','surface-edit-on','surface-edit-off','python-lib-on','python-edit-on')
        png(args.out/f'compare-{lang}.png',[f for n in picks for f in (old[n],new[n])],2,2)
        print('PASS',lang,len(new),'frames',shifted,'Han cells down 1px,',unchanged,'ASCII cells unchanged',flush=True)
