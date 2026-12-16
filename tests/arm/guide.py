"""Explicit command guide and read-only name completion on the live Calc keypad."""
from pathlib import Path
import argparse,hashlib
from fatfs import FatFs,PRIMARY,snapshot
from calc import Calc
from keypad import run,KEYS

# Expressions & answers generated with the unmodified command catalogue,
# RAD + exact, no previous bindings. Check order and repeat insertion via
# physical page navigation instead of looking up the command in firmware.
DEMOS=[
    ("abs(-3)", "3"),
    ("acos(1)", "0"),
    ("arg(i)", "1/2*pi"),
    ("asin(0)", "0"),
    ("atan(1)", "1/4*pi"),
    ("conj(2+3*i)", "2-3*i"),
    ("cos(0)", "1"),
    ("cross([1,0,0],[0,1,0])", "[0,0,1]"),
    ("csolve(x^2+1,x)", "list[i,-i]"),
    ("det([[1,2],[3,4]])", "-2"),
    ("diff(x^3,x)", "3*x^2"),
    ("dot([1,2],[3,4])", "11"),
    ("eigenvals([[1,0],[0,2]])", "2,1"),
    ("eigenvects([[1,0],[0,2]])", "[[0,-1],[1,0]]"),
    ("exp(0)", "1"),
    ("expand((x+1)^2)", "x^2+2*x+1"),
    ("factor(x^2-1)", "(x-1)*(x+1)"),
    ("fsolve(x^2-4,x=3)", "2"),
    ("gcd(54,24)", "6"),
    ("im(4+2*i)", "2"),
    ("int(x,x,0,2)", "2"),
    ("inv([[1,0],[0,2]])", "[[1,0],[0,1/2]]"),
    ("l2norm([3,4])", "5"),
    ("lcm(6,9)", "18"),
    ("limit(sin(x)/x,x,0)", "1"),
    ("ln(1)", "0"),
    ("log(1)", "0"),
    ("lu([[1,2],[2,5]])", "[0,1],[[1,0],[2,1]],[[1,2],[0,1]]"),
    ("product(x,x,1,5)", "120"),
    ("qr([[1,0],[0,2]])", "matrix[[1,0],[0,1]],[[1,0],[0,2]]"),
    ("rank([[1,0],[0,2]])", "2"),
    ("re(4+2*i)", "4"),
    ("rref([[1,2],[3,4]])", "[[1,0],[0,1]]"),
    ("seq(x^2,x,1,4)", "[1,4,9,16]"),
    ("simplify((x^2-1)/(x-1))", "x+1"),
    ("sin(0)", "0"),
    ("solve(x^2-4,x)", "list[-2,2]"),
    ("sqrt(9)", "3"),
    ("subst(x^2,x,3)", "9"),
    ("sum(x^2,x,1,4)", "30"),
    ("tan(0)", "0"),
    ("trace([[1,2],[3,4]])", "5"),
    ("tran([[1,2],[3,4]])", "matrix[[1,3],[2,4]]"),
]
CASES={
    "solve":("ALPHA TIMES COMMA SH F6 1 X X2 MINUS 4 COMMA X ENTER","solve(x^2-4,x)\tlist[-2,2]"),
    "sin":("ALPHA TIMES LOG SH F6 2 0 ENTER","sin(0)\t0"),
    "wrap":("SH F6 LEFT 1 0 ENTER","tan(0)\t0"),
    "int":("ALPHA LOG SLASH 4 SH F6 1 X X2 COMMA X COMMA 0 COMMA 1 ENTER","int(x^2,x,0,1)\t1/3\t0.333333333333"),
    "var":("ALPHA SLASH COMMA SH F6 F3 . 1 PLUS 2 ENTER","notebook+2\t25"),
    "var2":("SH F6 F3 . DOWN ENTER TIMES 2 ENTER","notepad*2\t24"),
    "var3":("ALPHA 4 LOG SH F6 VAR . 1 PLUS 2 ENTER","timeScore+2\t40"),
    "abs":("SH F6 1 NEG 5 ENTER","abs(-5)\t5"),
    "existing":("ALPHA TIMES LOG SH ALPHA LP 0 RP LEFT LEFT LEFT SH F6 2 ENTER","sin(0)\t0"),
    "pair":("LP 3 PLUS 4 RP SH F6 MATH 2 TIMES ENTER","(2*3+4)\t10"),
    "nothing":("4 SH F6 F4 1 F5 F6 ENTER","4\t4"),
    "cursor":("ALPHA LOG SLASH 4 SH F6 1 X COMMA X COMMA 0 COMMA 1 SH F6 F1 SH F6 F2 ENTER","int(x,x,0,1)\t1/2\t0.5"),
    "undo":("2 PLUS ALPHA TIMES COMMA LP SH F6 1 BS 5 ENTER","2+sol5\tsol5+2"),
    "read":("SH F6 F3 . F3 F6",None),
    "trig":("SH F6 LEFT LEFT 2 2 ENTER","sqrt(2)\tsqrt(2)\t1.41421356237"),
    "nested":("ALPHA TIMES COMMA SH F6 1 SIN X RP COMMA X SH F6 F4 F6",None),
    "empty":("SH F6 UP DOWN RIGHT LEFT ON",None),
    "exit":("SH F6 F3 . APPS",None),
    "partial":("ALPHA TIMES COMMA SH F6 SH F5",None),
    "inside":("2 PLUS ALPHA TIMES COMMA SH F6 SH F5",None),
    "help":("SH VIEWS RIGHT LEFT F6",None),
    "restart":("SH F6 F4 F6 SH F6 F4 F6 SH F6 F3 . F6",None)
}
def check(elf,capture=None,allow=None):
    assert len(DEMOS)==43 and len(CASES)==22
    KEYS.update(ALPHA=56,COMMA=48,VAR=24,ABC=26,LOG=36,LN=35,TAN=34,POW=49)
    c=Calc(elf,b'')
    for name,num in [('notebook','23'),('notepad','12'),('timeScore','38')]:
        assert c.evaluate(name+':='+num)==num
    record=c.shutdown()
    assert record==b'notebook\t23\nnotepad\t12\ntimeScore\t38\n'
    db=snapshot(73,record);observed={}
    routes=dict(CASES)
    for i,(expr,out) in enumerate(DEMOS):
        keys="SH F6 "+"RIGHT "*(i//4)+"DOWN "*(i%4)+"SH F5 ENTER"
        routes['eg'+expr.split('(')[0]]=(keys,expr+'\t'+out)
    for name,(keys,want) in routes.items():
        if allow and name not in allow:continue
        files={PRIMARY:db} if name.startswith('var') or name in ('read','restart') else {}
        vol=FatFs(files.copy());frames=[]
        def watch(c,k,fb):
            if k is not None:
                raw=bytes(c.u.mem_read(fb,128*127))
                if capture:capture(name,len(frames),k,raw)
                frames.append(hashlib.sha256(raw).hexdigest())
        print('BEGIN',name,flush=True)
        run(elf,vol,keys+' . . HOME',observe=watch)
        history=vol.files.get('/calc_history.txt',b'')
        if want is not None:
            body=("E\t"+want+"\n").encode()
            if name.startswith('eg'):
                entry=history[25:]
                assert entry.endswith(b'\n') and entry.count(b'\n')==1,(name,history)
                parts=entry[:-1].split(b'\t')
                assert len(parts) in (3,4) and b'\t'.join(parts[:3])+b'\n'==body,(name,want,history)
                body=entry
            files['/calc_history.txt']=snapshot(1,body)
            if want.startswith("int("):files[PRIMARY]=snapshot(1,b'assumptions\t[]\n')
        assert vol.files==files,(name,files,vol.files)
        assert vol.writes==(int(bool(history))+int(bool(want and want.startswith('int(')))),(name,vol.writes)
        observed[name]=dict(history=history.hex(),screens=frames,writes=vol.writes)
        print('PASS',name,len(frames),history[25:],flush=True)
    return observed
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('elf',type=Path);p.add_argument('tags',nargs='*')
    q=p.parse_args();check(q.elf,allow=q.tags)
