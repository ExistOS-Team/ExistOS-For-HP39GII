"""Exercise direct openings and routes through the original study menu.
Each direct number is dispatched by UICore itself. Compare transitions on
the exact calculator framebuffer with the ordinary multi-key operation.
"""
import argparse,hashlib
from pathlib import Path
from desktop_panel import Desktop,Volume
from keypad import run
from fatfs import FatFs,PRIMARY,snapshot

def check(elf,capture=None):
    d=Desktop(elf,Volume())
    shots={};sequence=[]
    for keys in ('HOME','RIGHT','RIGHT','DOWN','LEFT','LEFT','UP','F4','HOME'):
        image=d.verify(keys)
        sequence.append(hashlib.sha256(image).hexdigest())
        shots['panel%02d'%len(sequence)]=image
    assert sequence[0]==sequence[6]
    # The recent page is still available, but doesn't change the launcher.
    assert sequence[0] == sequence[-1]
    d.verify('VIEWS')
    assert d.num('curPage') == 3  # Sys
    assert len(set(sequence[:6]))==6
    pix=sum(d.cost[2*i][1] for i in range(1,7))
    assert 0<pix<6*256*70
    print('HOME',len(sequence),'six incremental moves',pix,flush=True)
    def path(desk,names):
        files={PRIMARY:snapshot(13,b'q\t37\n')}
        disk=FatFs(files.copy())
        images=[];taps=[]
        def watch(c,k,fb):
            if k is not None:
                images.append(bytes(c.u.mem_read(fb,128*127)))
                taps.append(k)
        run(elf,disk,names+' HOME',observe=watch,desk=desk)
        assert disk.files==files and not disk.writes,(desk,disk.files,disk.writes)
        assert len(images)==len(names.split()),(desk,taps,names)
        return images
    marks={}
    for direct,via in [('1',None),('5','1'),('6','3'),('7','7'),('8','8'),('9','9')]:
        tail='. . F6 . .' if via else '. . 3 PLUS 1 BS'
        a=path(direct,tail)
        b=path('4',via+' '+tail) if via else path(False,tail)
        if via:b=b[1:]
        assert a==b,(direct,via,[x==y for x,y in zip(a,b)])
        assert a[0]==a[1] and (via is None or a[1]!=a[-1]),direct
        shots['tool'+direct]=a[0]
        if via:shots['leave'+direct]=a[-1]
        marks[direct]=[hashlib.sha256(x).hexdigest() for x in a]
        print('PASS',direct,'via',via,len(a),'no writes',flush=True)
    assert len({v[0] for v in marks.values()})==6
    if capture:
        for k,x in shots.items():capture(k,x)
    return dict(launcher=sequence,moves=pix,shortcuts=marks)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    check(p.parse_args().elf)
