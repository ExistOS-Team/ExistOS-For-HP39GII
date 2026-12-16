#!/usr/bin/env python3
"""Stable exact arc preview: key frames, copied numbers, preserved exact Ans, live-only F<>D and ON."""
from cas_circles import Calc,run,hit,expect
from fd import session,frames,FatFs,H,snapshot,DEC,CFG
from decimal import Decimal as R
import argparse,json
def main(p,old):
    e=b'int(sqrt(1-x^2),x,32765/32766,32766/32767)'
    ref=R('7.276734830373510848358365611332168853904108477270388011431694767770E-12')
    seed=b'E\t'+e+b'\t0\n'
    v=FatFs({})
    session(p,DEC+'1 ENTER . .',v)
    cfg=json.loads(v.files[CFG])
    tests=0
    for deg in (False,True):
        c=Calc(p);name,h=hit(c,'hpArcPreview')
        ans=run(c,e.decode(),False,deg)
        assert not ans[0] and len(h)==1 and abs(R(ans[2])/ref-1)<R('6e-12'),(ans,h)
        exact=ans[1].encode();assert 128<len(exact)<255 and b'atan' in exact
        assert run(c,'ans',False,deg)[1]==ans[1]
        if old:
            orig=run(Calc(old),e.decode(),False,deg)
            assert orig[:2]==ans[:2] and not orig[2]
        for i,digits in enumerate((0,6,9,12,13)):
            cfg.update(calc_approx=False,calc_digits=digits,calc_scientific=bool(i%2),calc_deg=deg,calc_pretty=bool((i+int(deg))%2))
            def archive():
                frames.clear();return FatFs({H:snapshot(1,seed),CFG:json.dumps(cfg).encode()})
            v=archive();req,ch,_=session(p,'UP F1 ENTER . . F3 F3 ON SH ENTER ENTER . .',v)
            assert req==[(e,0),(b'ans',0)] and not ch and frames[4]==frames[6]!=frames[5],(cfg,req,ch)
            lines=b'E\t'+e+b'\t'+exact+b'\nE\tans\t'+exact+b'\n'
            assert v.files['/calc_history.bak']==snapshot(2,seed+lines)
            v=archive();req,ch,_=session(p,'UP F1 ENTER . . F3 UP F2 ENTER . .',v)
            assert len(req)==2 and not ch and req[0]==(e,0) and not req[1][1]
            displayed=R(req[1][0].decode())
            assert abs(displayed/ref-1)<R(6).scaleb(-(digits or 12)),(cfg,displayed,ref)
            tests+=1
            print('PASS UI',deg,digits,displayed,'F3 copy, exact Ans and byte-identical history')
        assert len(h)==1
    tag,_=hit(Calc(p),'hpArcPreview')
    v=FatFs({H:snapshot(1,seed)})
    keys='4 3 SLASH 4 7 ENTER . . UP UP F1 ENTER F3 ON F3 . . ON SH ENTER ENTER . .'
    req,ch,pause=session(p,keys,v,hold=3,skip=1,pause_at=(tag,1))
    assert req==[(b'43/47',0),(e,0),(b'ans',0)] and not ch and len(pause)==4 and pause[0]==pause[1]
    lines=b'E\t43/47\t43/47\t0.914893617021\nE\tans\t43/47\t0.914893617021\n'
    assert v.files['/calc_history.bak']==snapshot(2,seed+lines)
    print('PASS',tests,'UI modes; ON during preview restores previous history and Ans')
if __name__=='__main__':
    ap=argparse.ArgumentParser();ap.add_argument('elf');ap.add_argument('--guard')
    args=ap.parse_args();main(args.elf,args.guard)
