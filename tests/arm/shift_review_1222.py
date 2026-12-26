"""Guarded desktop SHIFT damage: normal FIFO routes, full redraw oracle, both languages."""
from collections import defaultdict
import argparse,json,hashlib
from desktop_panel import Desktop,Volume
from keypad import KEYS
from interaction_review_1222 import Instructions
KEYS['AL']=56
KEYS['VARS']=24
NAME=b'Long-file-title-for-overlapping-narrow-and-wide-header-state-0123456789.txt'


def route(elf,lang,power,forced=False,swap=False):
    config=json.dumps(dict(generation=1,language=lang,power_save=power,enable_charge=False,
                           enable_mem_swap=swap,auto_start=0,contrast=90 if lang else 25,calc_deg=True)).encode()
    v=Volume({b'/':[(NAME,32,False)]},{b'/' + NAME:b'sample text to read in Files\n',
                                     '/existos_config.json':config})
    # Desktop Volume uses the FatFs fixture, which maps config names as strings.
    def counter(c):
        if swap:
            # Model the Loader enable bit at its existing LLAPI boundary;
            # leave actual System enableMemSwap and boot config in the ELF.
            sym=c.sym['ll_mem_swap_enable']
            c.u.mem_write(sym&~1,bytes.fromhex('7047' if sym&1 else '1eff2fe1'))
        return Instructions(c)
    d=Desktop(elf,v,counter=counter)
    assert bool(d.u.mem_read(d.sym['MemorySwapEnable'],1)[0])==swap
    assert d.u.mem_read(d.sym['ui_language_zh'],1)[0]==lang
    frames=[];labels=[];cost=defaultdict(lambda:[0,0,0]);proof=[]
    def key(label,k,second=0,mv=None,refresh=False):
        if mv is not None:d.mv=mv
        if forced:
            frame=d.verify(k,delta=0,second=second,refresh=refresh)
            _,area,ins=d.cost[-2]
        else:
            frame=d.tick(k,delta=0,second=second,refresh=refresh)
            _,area,ins=d.cost[-1]
        frames.append(frame); labels.append(label); q=cost[label];q[0]+=1;q[1]+=area;q[2]+=ins
        if k=='SH': proof.append((label,area))
    def seq(label,s):
        for k in s.split():key(label,k)
    seq('apps-shift','SH SH')
    seq('apps-alpha','AL SH SH AL SH SH AL')
    key('battery-same','SH',mv=1390);key('battery-new','SH',mv=1295)
    key('usb-change','SH',mv=0);key('usb-stable','SH');key('battery-new','SH',mv=1380)
    key('minute-new','SH',second=5);key('minute-stable','SH',second=1);key('minute-stable','SH')
    seq('help','SH VIEWS SH SH F6')
    seq('files-shift','F2 SH SH')
    seq('finder-fallback','MATH SH SH F6')
    seq('viewer-fallback','F2 ENTER SH SH F6')
    seq('term-shift','F3 SH SH AL SH SH AL AL')
    seq('sys-shift','F4 SH SH')
    seq('set-shift','F5 SH SH RIGHT SH SH')
    seq('clock-edit','SH DOWN ENTER SH SH RIGHT UP ENTER')
    seq('info-shift','F6 SH SH')
    seq('return-apps','HOME SH SH')
    key('refresh','SH',refresh=True);key('refresh','SH')
    d.sec=0xffffffff;key('session-change','SH');key('session-stable','SH')
    d.sec=13*3600;d.u.mem_write(d.sym['xTickCount'],(50).to_bytes(4,'little'));key('rtc-recover','SH');key('rtc-recover','SH')
    heap=d.c.call(d.sym['getTotalHeapCapacity'])//1024
    print(elf,'lang',lang,'power',power,'swap',swap,'forced',forced,'frames',len(frames),hashlib.sha256(b''.join(frames)).hexdigest(),dict(cost),'shifts',proof)
    return frames,dict(cost),labels,heap

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('elf');p.add_argument('--baseline')
    a=p.parse_args()
    for lang,power,swap in ((0,'N',False),(1,'S',False),(0,'L',False),(1,'N',False),(1,'L',True)):
        actual,new,labels,heap=route(a.elf,lang,power,swap=swap)
        full,_,_,_=route(a.elf,lang,power,forced=True,swap=swap)
        assert actual==full,(lang,power,'forced vs ordinary')
        if a.baseline:
            before,old,prior_labels,old_heap=route(a.baseline,lang,power,swap=swap)
            assert prior_labels==labels
            # Additional 12B proof (+alignment) moves a live heap metric
            # across a 1-KiB boundary in this fixture. Validate the exact
            # digit cell, not a blanket mask of the Sys body or top bar.
            mismatches=0
            for i,(a_frame,b_frame) in enumerate(zip(actual,before)):
                if a_frame==b_frame:continue
                diff=[j for j,(x,y) in enumerate(zip(a_frame,b_frame)) if x!=y]
                assert labels[i]=='sys-shift' and old_heap!=heap and abs(old_heap-heap)==1 and old_heap//10==heap//10, (lang,power,i,labels[i],len(diff))
                assert all(21<=j//128<29 and 112<=j%128<115 for j in diff),(i,labels[i],diff[:10])
                mismatches+=1
            print('Heap metric in Sys only, actual capacity',old_heap,'->',heap,'KiB; digit differences',mismatches,'frames')
            report={k:(old[k],new[k]) for k in old}
            print('old/new',lang,power,'swap',swap,report)
