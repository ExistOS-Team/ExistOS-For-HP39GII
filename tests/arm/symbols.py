"""APPS → Calc natural input/output, 2D pages and LCD edges on linked ARM926.
--baseline takes opt36 from the same compiler. No real display timings.
"""
import argparse
from contextlib import redirect_stdout
import hashlib
import io
import re
from editor import replay
from fd import KEYS, snapshot
from formula import crop

KEYS.update(AL=56, COMMA=48)
frames=[]

O='AL COMMA COMMA AL AL '
# Current F1 2 already owns the commas and both empty bound fields.
# Leave the denominator, then navigate to the two bounds by parameter.
I='F1 2 1 SLASH LP 1 PLUS X X2 RP RIGHT SH DOWN NEG '+O+'SH DOWN '+O
LEGACY_I='F1 2 1 SLASH LP 1 PLUS X X2 RP RIGHT RIGHT COMMA MINUS '+O+'COMMA '+O+'RP ' 
TYPED=[
    ('1 SLASH 0 ','1/0','infinity',0,1),
    ('PLUS '+O,'+oo','oo',1,1),
    ('NEG '+O,'-oo','-oo',1,1),
    ('SH X2 '+O+'RP ','sqrt(oo)','oo',1,1),
    ('1 SLASH '+O,'1/oo','0',1,0),
    (I,'int(1/(1+x^2),x,-oo,oo)','pi\t3.14159265359',2,0),
    ('SH 5 '+O+'COMMA MINUS '+O+'SH 6 ','[oo,-oo]','[+infinity,-infinity]',2,2)]
def record(e): return ('E\tf(1)\t'+e+'\n').encode()

def binary(frame, y0, y1, x0, x1):
    return [bytes(int((frame[128*y+x//2]>>(0 if x&1 else 4)&15)<10) for x in range(x0,x1)) for y in range(y0,y1)]
def infinity(frame, old=False, panel=False):
    # Compare actual raster ink, not only AST width. The optional
    # historical opt36 shape is a separate legacy oracle.
    x0,x1,y0,y1=(10,246,32,105) if panel else (8,250,15,92)
    rows=binary(frame,y0,y1,x0,x1)
    mask=('0110110','1001000','1001000','1001000','0110110') if old else (
          '0110110','1001001','1001001','1001001','0110110')
    w=len(mask[0])
    ref=[bytes(int(k) for k in s) for s in mask]
    out=[]
    for y in range(len(rows)-4):
        x=rows[y].find(ref[0])
        while x!=-1:
            if all(rows[y+r][x:x+w]==v for r,v in enumerate(ref)):
                out.append((x+x0,y+y0))
            x=rows[y].find(ref[0],x+1)
    return out


def entered(path, old):
    seen=0
    for keys,expr,out,n,m in TYPED:
        if old and keys==I: keys=LEGACY_I
        t,h=replay(path,keys+'ENTER . . UP F4 F2 F2',True)
        assert h==snapshot(1,('E\t'+expr+'\t'+out+'\n').encode()),(expr,h)
        # Input uses small symbols, the result uses normal symbols; the
        # full-screen panel also pans and can display each independently.
        for i,count in [(-5,n+m),(-3,n+m),(-2,m),(-1,n)]:
            positions=infinity(t[i].frame,old,i!=-5)
            assert len(positions)==count,(expr,i,positions,count)
            assert not infinity(t[i].frame,not old,i!=-5),(expr,i,old)
            seen+=len(positions)
        if expr=='1/0':
            assert infinity(t[-5].frame,old)==[(242 if old else 241,82)]
        if not old:
            frames.extend(q.frame for q in t)
    return seen


def compact(path):
    # Inline small input, known origin, exactly eight rows. Exercise both
    # ascenders and the adapted, non-truncated beta and mu descenders.
    for e,rows in [('theta','70 88 88 f8 88 88 70 00'),('delta','30 40 30 48 88 88 70 00'),
                   ('Delta','20 20 50 50 88 88 f8 00'),('lambda','40 20 20 50 50 88 88 00'),
                   ('beta','70 88 88 f0 88 88 f0 80'),('mu','88 88 88 88 d8 a4 80 80')]:
        seed=('E\t'+e+'\t'+e+'\n').encode()
        t,h=replay(path,'.',True,saved=seed)
        assert h==snapshot(1,seed)
        raster=binary(t[0].frame,67,75,17,23)
        assert bytes(sum(b<<(7-i) for i,b in enumerate(line)) for line in raster)==bytes.fromhex(rows)
        frames.append(t[0].frame)
    for e in ('oo','inf','∞','infinity'):
        seed=('E\t'+e+'\t'+e+'\n').encode()
        t,h=replay(path,'. UP F4 F2',True,saved=seed)
        assert h==snapshot(1,seed) and infinity(t[0].frame)==[(17,68),(241,82)],(e,h)
        assert infinity(t[-1].frame,panel=True)==[(124,66)]
        frames.extend(q.frame for q in t)
    for e,n in [('sum(x,x_1,x^4,oo)+product(x,x,1,oo)',2),('limit(sqrt(x),x,oo)',1),
                ('sqrt(oo)+1/oo+polar_complex(1,oo)',3), ('[[oo,pi],[-oo,1/3]]',2)]:
        t,h=replay(path,'UP F4 F2',True,saved=record(e))
        assert h==snapshot(1,record(e))
        assert len(infinity(t[-1].frame,panel=True))==n,e
        frames.extend(q.frame for q in t)


def views(path, old):
    control=[]
    for e in ('pi+sqrt(2)+1/3','int(x,x,0,pi)','sum(x,x,1,4)+product(x,x,1,4)',
              'polar_complex(1,pi/4)','[[pi,1],[2,3]]','sqrt(3)/(2*pi)','x<=2'):
        t,h=replay(path,'. UP F4 F2',True,saved=record(e))
        assert h==snapshot(1,record(e))
        control.extend(q.frame for q in t)
    if not old: frames.extend(control)
    costs=[]
    for edge in ('pi','oo'):
        e='['+edge+','+'pi,'*24+edge+']'
        t,h=replay(path,'UP F4 F2 RIGHT RIGHT RIGHT LEFT LEFT LEFT SH RIGHT RIGHT SH LEFT LEFT',
                   True,saved=record(e))
        assert h==snapshot(1,record(e))
        assert t[2].frame==t[8].frame==t[13].frame==t[14].frame
        assert t[10].frame==t[11].frame!=t[2].frame
        assert t[11].pixels==t[14].pixels==0
        if edge=='pi':
            control.extend(q.frame for q in t)
        else:
            # Compare old unclipped visible part to new complete loops.
            # One 16px step pushes the left glyph out of view; Shift-right
            # reveals the far glyph. No column left behind on the return.
            assert infinity(t[2].frame,old,True)==[(18,66)]
            assert not infinity(t[3].frame,old,True)
            assert infinity(t[10].frame,old,True)==[(232 if old else 231,66)]
        for i in range(3,6):
            earlier=crop(t[i-1].frame)
            later=crop(t[i].frame)
            for y in range(73):
                assert earlier[118*y+8:118*(y+1)]==later[118*y:118*(y+1)-8]
        costs.append((sum(x.work for x in t[3:9]),sum(x.pixels for x in t[3:9])))
        if not old: frames.extend(q.frame for q in t)
    return control,costs


if __name__=='__main__':
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument('elf')
    cli.add_argument('--baseline')
    args=cli.parse_args()
    with redirect_stdout(io.StringIO()) as out:
        count=entered(args.elf,False)
        compact(args.elf)
        control,costs=views(args.elf,False)
    stack=list(zip(*[(int(x),int(y)) for x,y in re.findall(r'UI/worker (\d+) (\d+)',out.getvalue())]))
    if args.baseline:
        with redirect_stdout(io.StringIO()):
            assert count==entered(args.baseline,True)
            old,before=views(args.baseline,True)
        assert old==control
        for (b,p),(a,q) in zip(before,costs):
            assert a<b and p==q
        print('Identical control frames:',len(control),'six pans (blocks, LCD):',before,'->',costs)
    print('PASS',count,'exact infinity rasters across actual key flows; Greek, aliases,',
          'mixed lower limits, two-edge clipping and neighbors;',len(frames),'frames',
          hashlib.sha256(b''.join(frames)).hexdigest()[:16], 'UI/worker stack',tuple(map(max,stack)))
