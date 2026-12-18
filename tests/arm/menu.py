"""Actual APPS -> Calc FIFO navigation in ARM firmware, not real LCD time.
Compare opt28 and current calculator frames, except the new Page label.
"""
import argparse
import hashlib
from editor import replay
from fatfs import snapshot


def walk(path, insns=False):
    menu = ('DOWN '*8 + 'DOWN UP ' + 'UP '*8)
    cases = [('cold','.'),
             ('open','F1'),('CAS','DOWN RIGHT LEFT UP LEFT RIGHT DOWN UP'),
             ('switch','F6 F2'),('Func','UP RIGHT DOWN LEFT LEFT DOWN UP RIGHT'),
             ('switch','F6 F5'),('Menu', menu),
             ('switch','F6 SH HOME'),('Modes','DOWN '*6+'UP '*6),
             ('open-catalog','F6 MATH'),
             ('list','DOWN '*4+'UP '*4), ('scroll','DOWN '*11+'UP '*11),
             ('filter','RIGHT DOWN X X DOWN BS F3 LEFT UP'), ('close','F6'),
             ('draft','1 PLUS F1 UP F6 2 ENTER . . F2 RIGHT F6'),
             ('symb','SYMB ENTER F2 RIGHT DOWN F6 ON APPS')]
    saved = b'E\t1/3\t1/3\t0.333333333333\nE\tx^2\t(x+1)^2\n'
    keys = ' '.join(k for _, k in cases)
    t,h = replay(path,keys,True,insns=insns,saved=saved)
    assert h==snapshot(2,saved+b'E\t1+2\t3\n'),h
    data,rows,menu_keys = {},[],set()
    i=0
    for label, keys in cases:
        j=i+len(keys.split())
        part=t[i:j]
        if label in ('CAS','Func','Menu','Modes','list','scroll','filter'):
            data[label]=(sum(x.work for x in part),sum(x.pixels for x in part))
        for x in part:
            if label=='Menu': menu_keys.add(i)
            if label in ('list','scroll','filter') or x.key=='MATH':
                rows.append(i)
            i+=1
        assert i==j
    print('insns' if insns else 'blocks',data)
    return [x.frame for x in t],data,set(rows),menu_keys


def navigation(path):
    frames=[]
    # Page and row in the real command list, insert into the Calc editor,
    # evaluate, then check the worker's recovered text. No CAS shortcuts.
    for chord, fill, expected in [
        ('RIGHT DOWN DOWN DOWN DOWN', ' SH DOWN SH DOWN 1 SH DOWN 1 0',
         b'E\tsum(x^2,x,1,10)\t385\n'),
        ('RIGHT F4 SH F4', '', b'E\tdiff(x^2,x)\t2*x\n'),
        ('RIGHT SH DOWN SH UP', '', b'E\tdiff(x^2,x)\t2*x\n')]:
        t,h=replay(path,'MATH '+chord+' F5 X X2'+fill+' ENTER . .',True)
        assert h==snapshot(1,expected), (chord,h)
        frames.extend(x.frame for x in t)
    # Both directions at the ends and an empty filter survive SHIFT.
    t,h=replay(path,'MATH SH UP SH F4 SH DOWN F4 SH UP X X X F4 SH DOWN F3 F6',True)
    assert not h
    assert t[0].frame==t[2].frame==t[4].frame==t[9].frame==t[-2].frame
    assert t[6].frame==t[7].frame and t[12].frame==t[13].frame==t[15].frame
    frames.extend(x.frame for x in t)
    return frames


def pairing(path, original):
    now, work, rows, menu_keys=walk(path)
    if original:
        old, prev, other, old_menu_keys=walk(original)
        assert rows==other and old_menu_keys==menu_keys and len(now)==len(old)
        menu=now[min(menu_keys)-1]
        for k,(f,before) in enumerate(zip(now,old)):
            if k in rows:
                # Only the previously unlabelled F4 softkey is new.
                assert f!=before
                for j,(x,y) in enumerate(zip(f,before)):
                    if x!=y:
                        assert j//128>=112 and 64<=j%128<85, (k,j)
            elif k in menu_keys:
                # The old shadow overwrote 9 bytes of Close on every move.
                first=112*128+106
                assert f[:first]==before[:first] and f[first+9:]==before[first+9:]
                assert f[112*128:]==menu[112*128:]
                assert f!=before
            else:
                assert f==before,k
        for label in ['CAS','Func','Modes','Menu','list','scroll']:
            assert work[label][0]*2 < prev[label][0] and work[label][1]<prev[label][1]
        # Count ARM instructions separately from translated blocks.
        for elf, expected, tag in [(original,old,'before'),(path,now,'after')]:
            again,w,_,_=walk(elf,True)
            assert again==expected
            print(tag,'arrows: instructions and LCD',
                  tuple(sum(v[i] for k,v in w.items() if k!='filter') for i in (0,1)))
    return now+navigation(path)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--baseline',help='Opt28, same toolchain')
    parser.add_argument('elf')
    args=parser.parse_args()
    frames=pairing(args.elf,args.baseline)
    print('PASS menu, F4 pages, limits, SHIFT, filters and inserts',
          len(frames),'frames',hashlib.sha256(b''.join(frames)).hexdigest()[:16])
