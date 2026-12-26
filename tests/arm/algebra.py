"""Algebra desk, physical keys into real Calc workers and saved slot files.
References for the slot commands are literal outputs from the pre-desk Calc
worker on the same six slots, not regenerated from the image under test.
"""
from pathlib import Path
import argparse,hashlib
from fatfs import FatFs,PRIMARY,ALTERNATE,snapshot
from calc import Calc,READ,SAVE
from keypad import run
values={'M1':[[1,2],[3,4]],'M2':[[2,-1],[0,1]],'M3':[[1,0],[0,1],[2,1]],
        'L1':[[1],[2],[3]],'L2':[[4],[5],[6]],'L3':[[4],[1]]}
CASES=[
    ("retain","5 . MATH 4 F3 1 ENTER 2 ENTER 3 ENTER 4 F5 . APPS HOME F6 F5 APPS","",""),
    ("deg","8 F3 F5 F2 F5 ENTER","53.130102354156","53.1301023542"),
    ("base","8 F5 F5 ENTER","(3+4*i)","3+4*i"),
    ("add","8 PLUS F5 F5 ENTER","(4+2*i)","4+2*i"),
    ("sub","8 MINUS F5 F5 ENTER","(2+6*i)","2+6*i"),
    ("mul","8 TIMES F5 F5 ENTER","(11-2*i)","11-2*i"),
    ("div","8 SLASH F5 F5 ENTER","(-1+2*i)","-1+2*i"),
    ("bar","8 LEFT LEFT LEFT LEFT F5 F5 ENTER","(3-4*i)","3-4*i"),
    ("inv","8 LEFT LEFT LEFT F5 F5 ENTER","(0.12-0.16*i)",".12-.16*i"),
    ("sq","8 LEFT LEFT F5 F5 ENTER","(-7+24*i)","-7+24*i"),
    ("rt","8 LEFT F5 F5 ENTER","(2+1*i)","2+i"),
    ("edit","8 5 ENTER NEG 6 ENTER F5 ENTER","(5-6*i)","5-6*i"),
    ("zerodiv","8 SLASH UP 0 UP 0 F5 1 F5 F5 ENTER","(3+4*i)","3+4*i"),
    ("re","8 F5 RIGHT F5 ENTER","3","3"),
    ("im","8 F5 RIGHT RIGHT F5 ENTER","4","4"),
    ("mod","8 F5 LEFT LEFT F5 ENTER","5","5"),
    ("pow","8 1 ENTER 0 ENTER F5 ENTER","1","1"),
    ("clip","8 F5 F4 APPS SH RP ENTER","(3+4*i)","3+4*i"),
    ("rad","8 F3 F5 F2 F5 ENTER","0.92729521800161","0.927295218002"),
    ("m0","5 . MATH F5","det(M1)","-2"),
    ("m1","5 . MATH DOWN F5","inv(M1)","[[-2,1],[3/2,-1/2]]"),
    ("m2","5 . MATH DOWN DOWN F5","rref(M1)","[[1,0],[0,1]]"),
    ("m3","5 . MATH DOWN DOWN DOWN F5","tran(M1)","matrix[[1,3],[2,4]]"),
    ("m4","5 . MATH DOWN DOWN DOWN DOWN F5","rank(M1)","2"),
    ("m5","5 . MATH DOWN DOWN DOWN DOWN DOWN F5","trace(M1)","5"),
    ("m6","5 . MATH DOWN DOWN DOWN DOWN DOWN DOWN F5","eigenvals(M1)","1/2*(sqrt(33)+5),1/2*(-sqrt(33)+5)"),
    ("m7","5 . MATH UP UP UP UP UP UP F5","eigenvects(M1)","[[sqrt(33)-3,-sqrt(33)-3],[6,6]]"),
    ("m8","5 . MATH UP UP UP UP UP F5","lu(M1)","[0,1],[[1,0],[3,1]],[[1,2],[0,-2]]"),
    ("m9","5 . MATH UP UP UP UP F5","qr(M1)","matrix[[1/sqrt(10),3/5/(1/5*sqrt(10))],[3/sqrt(10),-1/5/(1/5*sqrt(10))]],[[sqrt(10),7/5*sqrt(10)],[0,1/5*sqrt(10)]]"),
    ("m10","5 . MATH UP UP UP F5","M1*M2","[[2,1],[6,1]]"),
    ("m11","5 . MATH UP UP F5","M1+M2","[[3,1],[3,5]]"),
    ("m12","5 . MATH UP F5","M1-M2","[[-1,3],[3,3]]"),
    ("l0","4 . MATH F5","dot(L1,L2)","32"),
    ("l1","4 . MATH DOWN F5","cross(L1,L2)","[-3,6,-3]"),
    ("l2","4 . MATH DOWN DOWN F5","l2norm(L1)","sqrt(14)\t3.74165738677"),
    ("l3","4 . MATH DOWN DOWN DOWN F5","L1+L2","[5,7,9]"),
    ("l4","4 . MATH UP UP UP F5","L1-L2","[-3,-3,-3]"),
    ("l5","4 . MATH UP UP 2 F5","sum(L2)","15"),
    ("l6","4 . MATH UP F5","abs(L1)","[1,2,3]"),
    ("bykey","4 . MATH DOWN F5","cross(L1,L2)","[-3,6,-3]"),
    ("reverse","5 . MATH 3 UP UP UP F1 1 F5","M3*M1","[[1,2],[3,4],[5,8]]"),
    ("tall_qr","5 . MATH 3 UP UP UP UP F5","qr(M3)","matrix[[1/sqrt(5),-2/5/(1/5*sqrt(30))],[0,1/(1/5*sqrt(30))],[2/sqrt(5),1/5/(1/5*sqrt(30))]],[[sqrt(5),2/5*sqrt(5)],[0,1/5*sqrt(30)]]"),
    ("tall_lu","5 . MATH 3 UP UP UP UP UP F5","lu(M3)","[0,1,2],[[1,0,0],[0,1,0],[2,1,1]],[[1,0],[0,1],[0,0]]"),
    ("same","4 . MATH 3 F1 3 F5","dot(L3,L3)","17"),
    ("t_rank","5 . MATH 3 DOWN DOWN DOWN DOWN F5","rank(M3)","2"),
    ("group","5 . MATH UP UP F4 ENTER","(M1+M2)","[[3,1],[3,5]]"),
    ("saved","5 . MATH 4 F3 1 ENTER 2 ENTER 3 ENTER 4 F5 . F5","det(M4)","-2"),
    ("see","5 . MATH F3 . F6 F4 ENTER","det(M1)","-2"),
    ("radius","8 F3 NEG 2 F5 F5","",""),
    ("mzero","5 . MATH 9 F4 F5","",""),
    ("argzero","8 0 ENTER 0 ENTER F2 F5","",""),
    ("mismatch","4 . MATH F1 3 F4 F5","",""),
    ("triples","4 . MATH DOWN F1 3 F4 F5","",""),
    ("nonsq","5 . MATH 3 F4 F5","",""),
    ("wrong","5 . MATH UP UP UP F1 3 F4 F5","",""),
    ("discard","5 . MATH 5 F3 8 F6 . F5 . F6 F6","",""),
    ("blockeddiv","8 SLASH UP 0 UP 0 F5 F5","",""),
    ("discharge","4 . MATH 9 F3 7 F6 . F5 . F6 F6","","")
]
def check(elf,capture=None,allow=None):
    out={}
    c=Calc(elf,b'')
    for key,x in values.items():c.grid(SAVE,key,x)
    body=c.shutdown()
    assert body==(b'L1\t[1,2,3]\nL2\t[4,5,6]\nL3\t[4,1]\nM1\t[[1,2],[3,4]]\n'
                  b'M2\t[[2,-1],[0,1]]\nM3\t[[1,0],[0,1],[2,1]]\n')
    db=snapshot(73,body)
    for name,keys,text,answer in CASES:
        if allow and name not in allow:continue
        expected={PRIMARY:db}
        if name=='deg':
            expected['/existos_config.json']=b'{"language":0,"calc_deg":true,"calc_approx":false,"calc_digits":12}'
        vol=FatFs(expected.copy());frames=[]
        vol.fail_save=name=='retain'
        def observe(c,k,fb):
            if k is not None:
                raw=bytes(c.u.mem_read(fb,128*127))
                if capture:capture(name,len(frames),k,raw)
                frames.append(hashlib.sha256(raw).hexdigest())
        print('BEGIN',name,flush=True)
        run(elf,vol,keys+' . . HOME',desk=True,settings=name=='deg',observe=observe)
        if name=='saved':expected[ALTERNATE]=snapshot(74,body+b'M4\t[[1,2],[3,4]]\n')
        if text:expected['/calc_history.txt']=snapshot(1,f'E\t{text}\t{answer}\n'.encode())
        assert expected==vol.files,(name,expected,vol.files)
        assert vol.writes==bool(text)+(name in ('saved','retain')),(name,vol.writes)
        if name in ('saved','retain','discard','discharge'):
            check=Calc(elf,volume=FatFs(vol.files))
            for key,arr in dict(values,**({'M4':values['M1']} if name=='saved' else {})).items():
                assert check.grid(READ,key)==[list(map(str,a)) for a in arr],(name,key)
            assert check.shutdown() is None and not check.volume.writes
        assert name not in out
        out[name]=dict(history=vol.files.get('/calc_history.txt',b'').hex(),writes=vol.writes,screens=frames)
        print('PASS',name,len(frames),text,answer,flush=True)
    return out
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('elf',type=Path);p.add_argument('tags',nargs='*')
    q=p.parse_args();check(q.elf,allow=q.tags)
