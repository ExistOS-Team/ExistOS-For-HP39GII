"""Real ARM List → NUM: order statistics, box plots and scatter cursor.
Compare --baseline path/to/opt16/System/sys.elf with a matching compiler.
"""
import argparse
import hashlib
import struct

from calc import Calc, TEXT, RESULT
from numeric import answer
from stats import query
from unicorn import UC_HOOK_BLOCK
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_SP
from fatfs import FatFs,PRIMARY,snapshot
from keypad import run


def trace(path,x,y):
    data={PRIMARY:snapshot(11,('L1\t['+','.join(map(str,x))+']\nL2\t['+','.join(map(str,y))+']\n').encode())}
    v=FatFs(dict(data))
    frames,work=[],[]
    blocks=pixels=jobs=0
    def observe(c,k,fb):
        nonlocal blocks,pixels,jobs
        if k is None:
            flush=c.sym['_ZN10UI_Display10flush_rectEiiii']&~1
            stats=c.sym['_ZN10CalcEngine11runStatsJobEv']&~1
            def count(u,pc,size,data):
                nonlocal blocks,pixels,jobs
                blocks+=1
                jobs+=int(pc==stats)
                if pc==flush:
                    x0,y0,x1=[u.reg_read(UC_ARM_REG_R0+i) for i in (1,2,3)]
                    pixels+=(x1-x0+1)*(c.read32(u.reg_read(UC_ARM_REG_SP))-y0+1)
            c.u.hook_add(UC_HOOK_BLOCK,count);c.u.ctl_flush_tb()
        else:
            if k in ('RIGHT','LEFT'):
                frames.append(bytes(c.u.mem_read(fb,128*127)))
                work.append((blocks,pixels))
            pixels=blocks=0
    run(path,v,'SH 7 . NUM . 2 . F4 '+'RIGHT '*24+'LEFT '*24+'F6 HOME',observe=observe)
    assert not v.writes and v.files==data and jobs==2
    return frames, tuple(map(sum,zip(*work)))



def samples():
    a=list(range(-11,13))
    return [(a,[3*i-5 for i in a]),([i/10 for i in a],[round(i*i/7,7) for i in a]),
          ([1,1,1,1,10,-15,1000,-500]*3,[1,2,3,4,1,1,800,0]*3),
          ([17]*24,[5]*24)]


def order(path):
    c=Calc(path)
    assert answer(c,'17')=='17'
    for bad in ('median([])','quartile1([])','quartile3([])','quartiles([])',
                'quantile([],0.5)','median([[]])','median([[],[]])','median([],[])',
                'quartile1([[]])','quartile3([[]])','quartiles([[]])','quantile([[]],0.5)'):
        assert 'Invalid dimension' in answer(c,bad,status=4)
    # The global CAS mode still takes the lower middle for even n. The
    # dedicated numeric view explicitly averages the two middle entries.
    for expr,expected in [('Ans','17'),('median([1,2])','1'),('median([1,2,3,4])','2'),
                          ('median([1,2],[2,1])','1'),('median([[1,3],[2,4]])','[1,3]'),
                          ('quartiles([1,2,3,4])','[[1],[1],[2],[3],[4]]'),
                          ('quantile([1,2,3,4],.75)','3')]:
        assert answer(c,expr)==expected
    c.shutdown()


def check(path):
    cases=[([7],(7,7,7)),([1,2],(1,1.5,2)),([4,1,3,2],(1,2.5,3)),
           ([7]*5,(7,7,7)),([1000,2,1,4,3],(2,3,4)),
           ([2**50,2**50+1],(2**50,2**50+.5,2**50+1))]
    frames=[]
    for values,expected in cases:
        data={PRIMARY:snapshot(2,('L1\t['+','.join(map(str,values))+']\nL2\t['+
                                  ','.join(map(str,reversed(values)))+']\n').encode())}
        v=FatFs(dict(data))
        c=Calc(path,volume=v)
        assert answer(c,'1/7')=='1/7'
        for second in (0,1):
            query(c,1,2*second)
            raw=bytes(c.u.mem_read(TEXT+15,544))
            n=len(values)
            assert struct.unpack_from('<48d',raw,160)[second:n*2:2]==tuple(values[::1-2*second])
            c.u.mem_write(TEXT,raw)
            assert c.call(c.sym['_ZN10calc_stats3boxERK9CalcStatsbRNS_3BoxE'],TEXT,second,RESULT)
            result=struct.unpack('<3d3B?',c.u.mem_read(RESULT,28))
            assert result[:3]==expected and not result[-1], (values,result)
            assert result[3]<=result[4]<=result[5]
            if n==2:
                assert result[3:6]==(0,128,255)
            if min(values)==max(values):
                assert result[3:6]==(128,128,128)
            assert bytes(c.u.mem_read(TEXT,544))==raw
        assert answer(c,'Ans')=='1/7'
        c.shutdown()
        seen=[]
        def observe(c,key,fb):
            if key is not None:
                seen.append(bytes(c.u.mem_read(fb,128*127)))
        run(path,v,'SH 7 . NUM . F2 NUM NUM F1 2 . F1 F1 F2 F2 NUM F1 F2 F3 F4 DOWN UP LEFT RIGHT F6 HOME',observe=observe)
        assert seen[4]==seen[6]==seen[8] and seen[5]==seen[7]!=seen[4]
        assert seen[10]==seen[18] and seen[12]==seen[16] and seen[13]==seen[15]==seen[17]
        assert len(set(seen[i] for i in (10,11,12,13,14,19)))==6
        assert seen[19]==seen[21]==seen[23] and seen[20]==seen[22]
        if n>1:
            assert seen[19]!=seen[20]
        assert not v.writes and v.files==data
        frames.extend(seen[4:24])
    return frames


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf')
    p.add_argument('--baseline')
    args=p.parse_args()
    order(args.elf)
    frames=check(args.elf)
    old=[0,0]; new=[0,0]
    for x,y in samples():
        now,cost=trace(args.elf,x,y)
        assert len(now)==48
        frames.extend(now)
        if args.baseline:
            before,base=trace(args.baseline,x,y)
            assert now==before and all(a*2<b for a,b in zip(cost,base))
            for i in (0,1):
                new[i]+=cost[i]; old[i]+=base[i]
    if args.baseline:
        print('192 scatter moves: ARM blocks, LCD pixels',old,'->',new)
    print('PASS box: 12 invalid inputs, unchanged CAS mode, X/Y boxes, 2 jobs per scatter, no writes,',
          len(frames),'frames',hashlib.sha256(b''.join(frames)).hexdigest()[:16])


if __name__=='__main__':
    main()
