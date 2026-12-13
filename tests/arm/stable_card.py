"""Real ARM926 APPS -> Calc. Fixed input across F<>D and independent display work.

--baseline takes the matching opt37 ELF. Work is executed Unicorn basic blocks
and submitted LCD pixel areas, not device latency. replay() reconstructs the
physical panel from transfers, checking against framebuffer RAM after each key.
"""
import argparse
import hashlib
import io
import json
from contextlib import redirect_stdout
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0
from compact import samples
from editor import replay
from fd import H, CFG, DEC, FatFs, session, snapshot, THIRD, E3
from keypad import run
from radicals import TYPE, RREF, EXACT, VIEW, DEC_VIEW


def band(frame, y, h):
    return frame[y*128:(y+h)*128]


def work(ticks):
    return (sum(t.work for t in ticks), sum(t.pixels for t in ticks))


def history(expr, result, tag='E'):
    return (tag+'\t'+expr+'\t'+result+'\n').encode()


def allocation(path):
    # Verify the two large UI allocations directly; no additional AST pool.
    sizes=[]
    def observe(c,key,fb):
        if key is None:
            def hook(u,pc,size,opaque):
                n=u.reg_read(UC_ARM_REG_R0)
                if n>4000:
                    sizes.append(n)
            addr=c.sym['malloc']&~1
            c.u.hook_add(UC_HOOK_CODE,hook,begin=addr,end=addr)
    run(path,FatFs(),TYPE+'F3 UP F3 F4 F3 F2 F3 F6 F6 HOME',settings=True,observe=observe)
    return sizes


def play(path, old=False):
    frames=[]
    metrics={}
    def test(seq,rich=True,saved=None):
        t,h=replay(path,seq,rich,saved=saved)
        frames.extend(x.frame for x in t)
        return t,h

    forms=dict(samples())
    jobs=[
        ('rref', TYPE, None), ('DEC-rref', DEC+TYPE, None),
        ('scalar', THIRD, None), ('root','SH X2 2 RP ENTER . . ',None),
        ('list','SH 5 1 SLASH 3 COMMA 2 SLASH 3 COMMA 3 SLASH 7 COMMA 4 SLASH 9 SH 6 ENTER . . ',None)]
    for tag,n in [('thirds',5),('tri',5),('dense',5),('thirds',6),('sequence',6),('tri',6)]:
        jobs.append((tag+str(n),'UP F1 ENTER . . ',history(forms[tag,n],'0')))
    saved_history=[]
    for name,seq,saved in jobs:
        t,h=test(seq+'F3 '*8,saved=saved)
        saved_history.append(h)
        exact,decimal=t[-9].frame,t[-8].frame
        assert exact!=decimal and all(t[i-8].frame==(decimal if i%2==0 else exact) for i in range(8)),name
        assert exact[:14*128]==decimal[:14*128] and exact[92*128:]==decimal[92*128:]
        if name=='rref':
            assert h==snapshot(1,history(RREF,EXACT))
            rows=exact,decimal
            # Actual compact expression height 11; the 49-row matrix and
            # that input fit in 68 of 77 rows. Compare *all* input pixels.
            if old:
                assert band(exact,26,13)!=band(decimal,26,13)
                assert band(decimal,52,13)!=bytes([255])*(13*128)
            else:
                assert band(exact,26,13)==band(decimal,26,13)!=bytes([255])*(13*128)
                assert all(tick.pixels<13000 for tick in t[-8:])
        if name=='DEC-rref':
            assert h==snapshot(1,history(RREF,DEC_VIEW,'A'))
            if not old:
                assert band(exact,26,13)==band(decimal,26,13)==band(rows[0],26,13)
        if name=='scalar':
            assert h==snapshot(1,E3)
        metrics[name]=(work(t[-11:-8]),work(t[-8:]))
    # Neither a transient preview nor an archived text field can replace Ans.
    v=FatFs()
    keys=TYPE+'F3 SH ENTER SH 5 0 COMMA 2 SH 6 ENTER . . F3 UP F2 ENTER . .'
    r,m,_=session(path,keys,v)
    assert r==[(RREF.encode(),0),(b'ans[0,2]',0),(b'-1.09403081017',0)] and not m
    assert b'\t1/5*(sqrt(2)+2*sqrt(3)-3*sqrt(6)-3)\n' in v.files[H]
    v=FatFs()
    r,m,_=session(path,TYPE+'F3 UP F2 ENTER . .',v)
    assert r==[(RREF.encode(),0),(VIEW.encode(),0)] and not m
    # Restore the natural view after visiting 1D. The latest answer keeps
    # the same two natural layouts and settings writes stay user-initiated.
    mode='SH HOME DOWN DOWN RIGHT F6 '
    v=FatFs()
    r,m,_=session(path,TYPE+mode+'F3 F3 '+mode+'F3',v)
    assert r==[(RREF.encode(),0)] and not m and json.loads(v.files[CFG])['calc_pretty']
    assert v.files[H]==snapshot(1,history(RREF,EXACT))
    w=FatFs(v.files)
    assert session(path,'UP F3 F6 F3',w)==([],[],[]) and w.files==v.files and not w.writes
    line,h=test(TYPE+'F3 F3',False)
    assert line[-1].frame==line[-3].frame!=line[-2].frame
    assert band(line[-1].frame,69,8)==band(line[-2].frame,69,8)
    assert h==snapshot(1,history(RREF,EXACT))
    # Both: unchanged input and divider. Result: stable restoration.
    # Input: no F3 action. CopyE returns the untouched original expression.
    t,h=test(TYPE+'UP F4 F3 F3 F2 F3 F3 F2 F3 F1 ENTER . .')
    both,a,b,res,x,y,inp,noop=[z.frame for z in t[-12:-4]]
    assert both==b!=a
    # opt37's dec view shrank the selected card *behind* the popup too.
    # The Both input itself never changed. Check the entire row on opt38.
    for z in range(32,53):
        k=slice(z*128+5,z*128+123)
        assert both[k]==a[k]
    assert (band(both,32,21)==band(a,32,21)) == (not old)
    assert res==y!=x and inp==noop and inp!=res
    assert h==snapshot(1,history(RREF,EXACT)*2)
    # Same-width restored history, 2D horizontal pans and ordinary editing:
    # compare full pixels across binaries, not just a speed counter.
    controls=[]
    for mode in (False,True):
        data=b'E\t1/3\t1/3\t0.333333333333\nE\tQ\t'+b'+'.join(b'sqrt(%d)'%i for i in range(105,113))+b'\n'
        t,h=test('UP'+' RIGHT'*6+' LEFT'*6+' F6',mode,data)
        assert h==snapshot(1,data) and t[0].frame==t[-2].frame
        controls.extend(q.frame for q in t)
        metrics['pan-'+('2D' if mode else '1D')]=work(t[1:-1])
    t,h=test('. '+'1 PLUS 2 TIMES 3 SLASH 4 MINUS 5 PLUS '*3)
    assert not h
    controls.extend(q.frame for q in t)
    metrics['30 edit keys']=work(t[1:])
    t,h=test('1 SLASH 0 ENTER . . UP F4 F2 F2 F6 F6')
    controls.extend(q.frame for q in t)
    assert h and b'1/0' in h
    metrics['large UI allocations']=allocation(path)
    return frames,metrics,saved_history,controls,rows


def main():
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument('elf')
    cli.add_argument('--baseline')
    args=cli.parse_args()
    calls=io.StringIO()
    with redirect_stdout(calls):
        frames,metrics,saved,controls,(exact,decimal)=play(args.elf)
        old={}
        if args.baseline:
            _,old,prior,ref,(a,b)=play(args.baseline,True)
            assert prior==saved and ref==controls
            # Confirm the unchanged natural input against opt37's *decimal*
            # input and the two original output images at their own positions.
            assert band(exact,26,13)==band(b,52,13)
            assert band(exact,40,52)==band(a,40,52)
            assert band(decimal,53,25)==band(b,66,25)
            assert sum(metrics['large UI allocations']) < sum(old['large UI allocations'])
            for k in ('rref','scalar','list','thirds5','tri5'):
                assert 2*metrics[k][1][0] < old[k][1][0],k
                assert metrics[k][1][1] < old[k][1][1]
            for k in ('rref','scalar','list','thirds5','tri5','dense5','thirds6','sequence6','tri6'):
                assert metrics[k][1][0] < old[k][1][0]
                assert metrics[k][0][0] < 1.08*old[k][0][0]
    print('blocks/LCD pixels: (ENTER + two ticks, eight F3); controls single total')
    for key,current in metrics.items():
        print(key,old.get(key,'-'),'->',current)
    print('PASS fixed input and cold acquisition, honest legacy comparison in',len(controls),'control frames;',
          len(frames),'key frames',hashlib.sha256(b''.join(frames)).hexdigest()[:16])


if __name__=='__main__':
    main()
