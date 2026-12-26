"""Independent linked list ↔ NUM-table ↔ main Plot snapshot verification.

Real keypad/UI/CalcStats and simulated LCD transfers. Only synthetic RAM files;
no real device, writes, flash timing or user records.
"""
import argparse
import hashlib
import json
import math
import struct
from pathlib import Path
from calc import ENGINE,TEXT,word
from fatfs import FatFs,PRIMARY,snapshot
from keypad import run
from edition import png
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2,UC_ARM_REG_R3,UC_ARM_REG_SP

BASE_ROWS=b'L1\t[-4,-1,1,5]\nL2\t[-7,-1,3,11]\nL3\t[4,1,0,-5]\n'
POINTS=[(-4.,-7.),(-1.,-1.),(1.,3.),(5.,11.)]
OTHER=[(-4.,4.),(-1.,1.),(1.,0.),(5.,-5.)]
TABLE=[(i/2,(i/2)**2) for i in range(6)]
Y0=14

def symbol(c,name):
    hits=[v for k,v in c.sym.items() if name in k and k.startswith('_ZN')]
    assert len(hits)==1,(name,hits)
    return hits[0]&~1

def capture(elf,groups,rows,zh=False):
    config=json.dumps(dict(language=int(zh),calc_natural=bool(zh))).encode()
    initial={PRIMARY:snapshot(77,rows),'/existos_config.json':config}
    disk=FatFs(initial)
    labels=[name for name,keys in groups for _ in keys.split()]
    sequence=' '.join(keys for _,keys in groups)
    frames=[];publishes=[];panels={};state={};views={}
    current=[0]
    panel=bytearray(128*127)
    def observe(c,key,fb):
        if key is None:
            def request(u,*_):
                s=u.reg_read(UC_ARM_REG_R1)
                n,ys=bytes(u.mem_read(s+104,2))
                pairs=struct.unpack('<'+'d'*2*n,u.mem_read(s+160,n*16))
                publishes.append((labels[len(frames)],u.reg_read(UC_ARM_REG_R2),
                    bool(u.reg_read(UC_ARM_REG_R3)),bool(c.read32(u.reg_read(UC_ARM_REG_SP))&255),
                    ys,list(zip(pairs[::2],pairs[1::2]))))
            def load(u,*_):current[0]=u.reg_read(UC_ARM_REG_R0)
            def projected(u,*_):
                if len(frames)<len(labels):
                    p=u.reg_read(UC_ARM_REG_R0)
                    views[labels[len(frames)]]=struct.unpack('<4d',u.mem_read(p,32))
            for name,fn in (('publishDataOverlay',request),('calc_data7Overlay4load',load),('calc_data6pixelX',projected)):
                a=symbol(c,name);c.u.hook_add(UC_HOOK_CODE,fn,begin=a,end=a)
            def transfer(u,*_):
                buf,x0,y0,x1=[u.reg_read(UC_ARM_REG_R0+i) for i in range(4)]
                y1=c.read32(u.reg_read(UC_ARM_REG_SP))
                assert buf==fb and 0<=x0<=x1<256 and 0<=y0<=y1<127
                source=u.mem_read(fb,len(panel))
                for y in range(y0,y1+1):
                    a,b=y*128+(x0>>1),y*128+(x1>>1)+1
                    if x0&1:
                        panel[a]=(panel[a]&240)|(source[a]&15);a+=1
                    if not x1&1:
                        b-=1;panel[b]=(panel[b]&15)|(source[b]&240)
                    panel[a:b]=source[a:b]
            callback=ENGINE+0x7f00
            c.u.mem_write(callback,bytes.fromhex('1eff2fe1'))
            c.u.mem_write(TEXT+56,word(callback))
            c.u.hook_add(UC_HOOK_CODE,transfer,begin=callback,end=callback)
            return
        assert panel==c.u.mem_read(fb,len(panel)),key
        stage=labels[len(frames)]
        frames.append(key)
        panels[stage]=bytes(panel)
        if current[0]:
            # Fixed overlay ABI: 24 double pairs, two Bounds, fit endpoints/r,
            # and eight one-byte source/flag fields. No application edits.
            raw=bytes(c.u.mem_read(current[0],496))
            ox,oy,sz,enabled,fit,has_fit,r_defined,from_table=raw[488:496]
            assert 1<=sz<=24
            pairs=struct.unpack_from('<'+'d'*2*sz,raw)
            state[stage]=dict(x=ox,y=oy,n=sz,enabled=bool(enabled),fit=bool(fit),
                              has_fit=bool(has_fit),r_defined=bool(r_defined),from_table=bool(from_table),
                              pairs=list(zip(pairs[::2],pairs[1::2])),
                              original=struct.unpack_from('<4d',raw,384),
                              fitted=struct.unpack_from('<4d',raw,416),
                              line=struct.unpack_from('<4d',raw,448),
                              r=struct.unpack_from('<d',raw,480)[0] if r_defined else None)
    run(elf,disk,sequence+' HOME',settings=True,observe=observe)
    assert len(frames)==len(labels)
    assert disk.files==initial and not disk.writes,('unexpected disk change',disk.files,disk.writes)
    return panels,state,publishes,views,len(frames)

def shade(f,x,y):
    if not 0<=x<256 or not 0<=y<127:return None
    return (f[128*y+x//2]>>(0 if x%2 else 4))&15

def project(bounds,x,y):
    xmin,xmax,ymin,ymax=bounds
    return ((x-xmin)/(xmax-xmin)*255,Y0+(ymax-y)/(ymax-ymin)*97)

def near(f,x,y,col):
    a,b=int(x+.5),int(y+.5)
    return any(shade(f,a+i,b+j)==col for i in (-1,0,1) for j in (-1,0,1))

def markers(frame,bounds,pairs,minimum):
    checked=0
    for x,y in pairs:
        a,b=project(bounds,x,y)
        # Existing axis captions and legend reserve the first/last 11
        # chart pixels, so independently check the actual visible diamonds.
        if not 4<=a<=251 or not Y0+13<=b<=Y0+84:continue
        for dx,dy in ((-2,0),(2,0),(0,-2),(0,2)):
            assert near(frame,a+dx,b+dy,1),(bounds,x,y,a,b,dx,dy)
        checked+=1
    assert checked>=minimum,(checked,bounds,pairs)
    return checked

def main_flow(elf,zh):
    groups=[
        ('original','X X2 PLOT . .'),
        ('import','F6 SH 7 . NUM . 2 . SH F5 . .'),
        ('table','NUM . VIEWS .'),
        ('table-prompt','F1|F5 .'),
        ('table-cancel','F6 .'),
        ('table-prompt2','F1 .'),
        ('table-replace','F5 . .'),
        ('list-fit','F6 SH 7 . NUM . 3 .'),
        ('list-prompt','SH F5|F5 .'),
        ('list-cancel','F6 .'),
        ('list-prompt2','SH F5 .'),
        ('list-replace','F5 . .'),
        ('no-fit','VIEWS UP F1 F5 . .'),
        ('fit','VIEWS F1 F5 . .'),
        ('pan','RIGHT . .'),
        ('pan-back','LEFT . .'),
        ('original-restore','VIEWS F2 F3 F5 . .')
    ]
    p,s,events,v,n=capture(elf,groups,BASE_ROWS,zh)
    assert events==[
        ('import',0,False,False,2,POINTS),
        ('table-replace',0,True,True,1,TABLE),
        ('list-replace',0,False,True,3,OTHER),
    ],events
    # Both burst-confirm attempts and explicit cancels preserve previous
    # exact data and source. Then each fresh confirm changes only snapshot.
    for name in ('table','table-prompt','table-cancel','table-prompt2'):
        assert s[name]==s['import'],(name,s[name])
    for name in ('list-fit','list-prompt','list-cancel','list-prompt2'):
        assert s[name]==s['table-replace'],(name,s[name])
    assert p['table']==p['table-cancel'] and p['list-fit']==p['list-cancel']
    assert p['table-prompt']!=p['table'] and p['list-prompt']!=p['list-fit']
    assert s['import']['pairs']==POINTS and not s['import']['from_table'] and s['import']['y']==1
    assert s['table-replace']['pairs']==TABLE and s['table-replace']['from_table']
    assert s['list-replace']['pairs']==OTHER and not s['list-replace']['from_table'] and s['list-replace']['y']==2
    assert s['import']['original']==s['table-replace']['original']==s['list-replace']['original']
    assert not s['no-fit']['fit'] and s['fit']['fit']
    assert p['no-fit']!=p['list-replace'] and p['fit']==p['list-replace']
    points=0
    for stage,pairs in (('import',POINTS),('table-replace',TABLE),('list-replace',OTHER),('no-fit',OTHER),('fit',OTHER)):
        assert v[stage]==s[stage]['fitted']
        points+=markers(p[stage],v[stage],pairs,1)
    # Original f1 = x^2 remains in the chart and remains the actual source of
    # NUM data (checked above); inspect a non-data point of the original curve.
    for stage,x in (('import',2),('table-replace',1.75),('list-replace',-1.7)):
        assert near(p[stage],*project(v[stage],x,x*x),0),(stage,x)
    assert v['pan'][0]>v['fit'][0] and v['pan'][2:]==v['fit'][2:]
    points+=markers(p['pan'],v['pan'],OTHER,1)
    assert all(math.isclose(a,b,rel_tol=1e-14,abs_tol=1e-14) for a,b in zip(v['pan-back'],v['fit']))
    points+=markers(p['pan-back'],v['pan-back'],OTHER,1)
    assert not s['original-restore']['enabled']
    original=s['original-restore']['original']
    assert near(p['original-restore'],*project(original,1,1),0)
    assert p['original-restore']!=p['fit']
    print('PASS',n,'linked frames, 3 intended publishes, both cancel/burst guards, source labels,',
          points,'independent actual diamonds, fit toggle, pan/restore, original f1, zero RAM-file writes; zh',zh)
    return p

def degenerate(elf,zh):
    groups=[('import','SH 7 . NUM . 2 . SH F5 . .'),
            ('no-fabrication','VIEWS UP F1 F5 . .')]
    for x,y,kind in (('[2,2,2]','[-5,0,7]','constant-X'),('[-2]','[3]','singleton')):
        b=('L1\t'+x+'\nL2\t'+y+'\n').encode()
        p,s,e,v,n=capture(elf,groups,b,zh)
        assert len(e)==1 and not s['import']['has_fit'] and not s['import']['r_defined']
        assert s['import']==s['no-fabrication'] and p['import']==p['no-fabrication']
        markers(p['import'],v['import'],s['import']['pairs'],1)
        print('PASS',kind,'shows actual points without fitted line or defined r',n,'frames')
    p,s,e,v,n=capture(elf,[('reject','SH 7 . NUM . 2 . SH F5 .')],b'L1\t[1,2,3]\nL2\t[2,4]\n',zh)
    assert not e and not s and not v
    print('PASS incompatible list length never publishes',n,'frames')

def capacity(elf,zh=False):
    # Exactly the previously verified 12-curve configuration, then add one
    # real data snapshot. The chosen measurements retain similar view bounds.
    setup=('SYMB ENTER F1 X ENTER . . DOWN ENTER F1 X X2 PLUS F3 X2 F4 4 ENTER . . '
           'DOWN ENTER F1 X X2 ENTER . . DOWN ENTER F1 1 DOT 5 ENTER . . PLOT . . 1 F1 . . '
           'VIEWS F2 DOWN F2 DOWN F2 F5 . .')
    for chooser,formula in ((0,'NEG 2'),(0,'2'),(1,'2'),(2,'1'),(3,'NEG 1')):
        setup+=' VIEWS F3 '+'DOWN '*chooser+'ENTER F3 '+formula+' F5 F5 . .'
    rows=b'L1\t[-5.4,-2.3,1.2,4.5,5.4]\nL2\t[-2,1.1,-.8,.6,2]\n'
    groups=[('all12',setup),('all13','APPS SH 7 . NUM . 2 . SH F5 . .'),
            ('hide-D','VIEWS DOWN DOWN DOWN DOWN DOWN F2 F5 . .'),
            ('show-D','VIEWS F2 F5 . .')]
    for i in range(11,-1,-1):
        groups.extend([(f'hide-{i}','VIEWS UP F2 F5 . .'),(f'show-{i}','VIEWS F2 F5 . .')])
    p,s,e,v,n=capture(elf,groups,rows,zh)
    assert len(e)==1 and s['all13']['n']==5 and s['all13']['enabled']
    assert s['all13']['has_fit'] and not s['hide-D']['enabled'] and s['show-D']['enabled']
    markers(p['all13'],v['all13'],s['all13']['pairs'],1)
    def body(f): return f[28*128:100*128]
    ref=body(p['all13'])
    deltas={}
    for i in ('D',*range(11,-1,-1)):
        off=body(p[f'hide-{i}']);on=body(p[f'show-{i}'])
        changed=sum(a!=b for a,b in zip(ref,off))
        assert changed>0,(i,'layer not visible')
        assert on==ref,(i,'layer re-enable changed graph body')
        deltas[i]=changed
    print('PASS',n,'actual keys, all 13 entries individually visible (12 curves + 1 data snapshot with optional fit), each toggles and restores graph pixels,',deltas)
    return p

if __name__=='__main__':
    a=argparse.ArgumentParser(description=__doc__)
    a.add_argument('elf',type=Path);a.add_argument('--atlas',type=Path)
    opt=a.parse_args()
    print('ELF',opt.elf,hashlib.sha256(opt.elf.read_bytes()).hexdigest(),flush=True)
    en=main_flow(opt.elf,False);cn=main_flow(opt.elf,True)
    degenerate(opt.elf,True)
    max_layers=capacity(opt.elf)
    if opt.atlas:
        keys=('original','import','table','table-prompt','table-replace','list-fit','list-prompt','list-replace','no-fit','fit','pan','original-restore')
        png(opt.atlas,[o[k] for o in (en,cn) for k in keys]+[max_layers["all12"],max_layers["all13"],max_layers["hide-D"],max_layers["show-D"]],1,4)
