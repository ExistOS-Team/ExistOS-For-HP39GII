"""Linked Calc/Y= Wrap: long input, failed structural edits, parked views and Chinese labels."""
import argparse
import json
from pathlib import Path

from edition import png
from fd import CFG, H, KEYS, FatFs, session, snapshot
from keypad import run
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_SP

ROWS=128
SOFT=slice(112*ROWS,127*ROWS)
LONG='1+'*95+'1'
KEYS.update(ABC=26)


def config(zh,natural):
    return json.dumps({'language':zh,'calc_natural':natural}).encode()


def volume(zh,natural,expr=None):
    data={CFG:config(zh,natural)}
    if expr:
        data[H]=snapshot(1,('E\t'+expr+'\t0\n').encode())
    return FatFs(data)


def trace(path, keys, disk, force=False):
    rows=[]
    text=[]
    seq=keys.split()
    def observe(c,key,fb):
        if key is not None:
            rows.append((key,bytes(c.u.mem_read(fb,128*127)),tuple(text)))
            text.clear()
            if force and len(rows)<len(seq) and seq[len(rows)]=='.':
                c.u.mem_write(c.sym['UIForceRefresh'],b'\1')
            return
        for name,off in (('_ZN10UI_Display13draw_text_rawEiihhsPKc',8),
                         ('_ZN10UI_Display18draw_text_centeredEiiihhsPKc',12),
                         ('_ZN10UI_Display17draw_text_clippedEiiihhsPKc',12)):
            pc=c.sym[name]&~1
            def call(u,*_,offset=off):
                ptr=c.read32(u.reg_read(UC_ARM_REG_SP)+offset)
                if not ptr: return
                val=bytes(u.mem_read(ptr,96)).split(b'\0')[0]
                x,y=(u.reg_read(UC_ARM_REG_R0+i) for i in (1,2))
                text.append((x,y,val.decode('utf-8','replace')))
            c.u.hook_add(UC_HOOK_CODE,call,begin=pc,end=pc)
    run(path,disk,keys+' HOME',settings=True,observe=observe)
    assert [f[0] for f in rows]==keys.split()
    return rows


def text_at(row,y,expected):
    return any(label==expected and y0==y for _,y0,label in row[2])


def test(path,out=None,old=False,pre_plot=False):
    images=[]
    for zh in (0,1):
        for natural in (False,True):
            insert='ABC' if natural else 'F1'
            keys=f'UP F1 SH F1 F5 {insert} F6 ENTER . .'
            d=volume(zh,natural,LONG)
            result=trace(path,keys,d)
            req,_,_=session(path,keys,volume(zh,natural,LONG))
            assert req==[(LONG.encode(),0)],(zh,natural,req)
            failure=result[5]
            en='Wrap: need space or a whole term' if natural else 'Wrap: editor full'
            z='选区：请选完整项并保留空间' if natural else '选区：编辑区已满'
            if not old:
                assert text_at(failure,(77 if zh else 79)-(18 if natural else 0),('\x1f'+z) if zh else en),(zh,natural,failure[2])
                assert not any('Wrap:' in t or '选区：' in t for _,_,t in result[6][2]),(zh,natural)
            images.append(failure[1])

        just_fits=LONG[2:]
        req,_,_=session(path,'UP F1 SH F1 F5 ENTER ENTER . .',volume(zh,True,just_fits))
        assert req==[(('('+just_fits+')').encode(),0)],(zh,req)
        req,_,_=session(path,'UP F1 SH F1 F5 SH LP ON SH RP ENTER . .',volume(zh,True,LONG))
        assert req==[(LONG.encode(),0)],(zh,req)

        # An invalid, nonempty part of an identifier may be copied, but
        # must not be turned into the operand of a new natural fraction.
        keys='UP F1 SH LEFT SH F1 RIGHT RIGHT ABC F6 ENTER . .'
        q=trace(path,keys,volume(zh,True,'abc+2'))
        req,_,_=session(path,keys,volume(zh,True,'abc+2'))
        assert req==[(b'abc+2',0)]
        want='\x1f选区：请选完整名称或数字' if zh else 'Wrap: select a whole name or number'
        if old:
            assert not text_at(q[8],61,want),('old bug unexpectedly repaired',zh)
        else:
            assert text_at(q[8],59 if zh else 61,want),(zh,q[8][2])

        # The legacy workbench used VIEWS/F3. The new direct route retains
        # the selection via SHIFT+PLOT; a no-selection control uses SYMB/PLOT
        # to open existing curves without importing the control draft.
        prefix='1 PLUS 2'
        if not pre_plot:
            tool=' VIEWS F3 . . NUM . APPS' if old else ' SH PLOT . . NUM . APPS'
            parked=trace(path,prefix+' SH F1 LEFT'+tool+' SH LP ON SH RP ENTER . .',volume(zh,True))
            control=tool if old else ' SYMB PLOT . . NUM . APPS'
            ordinary=trace(path,prefix+control,volume(zh,True))
            req,_,_=session(path,prefix+' SH F1 LEFT'+tool+' SH LP ON SH RP ENTER . .',volume(zh,True))
            assert req==[(b'2',0)],(zh,req)
            for i in (6,8):
                assert (parked[i+3][1][SOFT]==ordinary[i][1][SOFT])!=old,(zh,i)
            images.extend((parked[5][1],parked[9][1],parked[11][1]))
        if not old:
            # A and B belong to the same Calc session. The original range
            # must survive a visit to the blank editing page without copying.
            keys=prefix+' SH F1 LEFT VIEWS VIEWS SH LP ON SH RP ENTER . .'
            req,_,_=session(path,keys,volume(zh,True))
            assert req==[(b'2',0)],(zh,req)
            for natural in (True,False):
                q=trace(path,prefix+' SH F1 . LEFT . F6 .',volume(zh,natural),force=True)
                for i in (4,6,8):
                    assert q[i][1]==q[i+1][1],(zh,natural,q[i][0],'local != full')
            q=trace(path,'1 F2 F6 F1 F6',volume(zh,True))
            assert text_at(q[0],113,'\x1f常用' if zh else 'Func'),(zh,q[0][2])
            assert any(t==('\x1f常用模板' if zh else 'Quick Templates') for _,_,t in q[1][2]),(zh,q[1][2])
            assert any(t==('\x1fCAS 模板' if zh else 'CAS Templates') for _,_,t in q[3][2]),(zh,q[3][2])
            if pre_plot:
                images.extend((q[0][1],q[1][1],q[3][1]))

        keys='SYMB DOWN ENTER SIN X RP SH F1 LEFT F6 SH F1 F5 SH LP F6 APPS SH RP ENTER . .'
        req,_,_=session(path,keys,volume(zh,False))
        assert req==[(b'sin(x)',0)],(zh,req)
        q=trace(path,keys,volume(zh,False))
        if not old:
            assert any(t==('\x1f选区' if zh else 'Wrap') for _,y,t in q[7][2] if y==0)
            assert not any(t==('\x1f选区' if zh else 'Wrap') for _,y,t in q[9][2] if y==0)
        images.extend((q[7][1],q[9][1]))
        print('PASS', 'ZH' if zh else 'EN', '191-byte atomic failure, cancel/recall, parked selection, SYMB copy',
              '(old defects reproduced)' if old else '')
    if out:
        out.mkdir(parents=True,exist_ok=True)
        png(out/'wrap-1x.png',images,1,7)
        png(out/'wrap-2x.png',images,2,7)
        mono=bytes(((15 if n>>4>=8 else 0)<<4)|(15 if n&15>=8 else 0) for n in range(256))
        png(out/'wrap-mono-2x.png',[f.translate(mono) for f in images],2,7)


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    p.add_argument('--out',type=Path)
    p.add_argument('--observe-old',action='store_true')
    p.add_argument('--pre-plot',action='store_true',help='interim A/B-only ELF predating read-only SHIFT+PLOT')
    a=p.parse_args()
    test(a.elf,a.out,a.observe_old,a.pre_plot)
