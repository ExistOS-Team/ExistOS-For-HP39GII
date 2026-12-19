"""Post-freeze holdout; physical entry or original text restored from a history card.
No thresholds changed based on these cases. Compare with an explicit worker evaluation."""
import argparse
from pathlib import Path
from natural_keys import SETUP,TOGGLE
from fd import KEYS,FatFs,snapshot,H,CFG,session
from numeric import Calc,answer
def check(elf):
    c=Calc(elf)
    routes=[('NEG 2 X2','-2^2'),('LP NEG 2 RP X2','(-2)^2'),('1 SLASH SIN X','1/sin(x)'),
            ('2 POW SIN X','2^(sin(x))'),('SH 3 TIMES 2','pi*2'),('7 ABC 8 RIGHT NEG 1','((7)/(8))-1'),
            ('SH X2 2 ABC 9','sqrt(((2)/(9)))')]
    # In copied text preserve lexical names, exponent notation, quoted spaces
    # and bracket indexing. These are bare evaluations, never Auto Solve.
    for expr in ('atan2(1,2)','log10(100)','1e-3','"a b=c"','[x=2,y=4]',
                 '1/(1+1/x)','diff(sin(x),x)','sum(x^2,x,1,3)','[[1,2],[3,4]][0,1]'):
        routes.append(('UP F1 '+TOGGLE+' '+TOGGLE,expr))
    for keys,expr in routes:
        f={CFG:SETUP}
        if keys.startswith('UP '): f[H]=snapshot(1,('E\t'+expr+'\t0\n').encode())
        v=FatFs(f)
        req,_,_=session(elf,keys+' ENTER . .',v)
        ref=answer(c,expr)
        assert [e.decode() for e,_ in req]==[expr],(keys,expr,req)
        hist=v.files.get('/calc_history.bak',v.files.get(H,b''))
        assert ('E\t'+expr+'\t'+ref).encode() in hist,(keys,expr,ref,hist)
    print('PASS',len(routes),'post-freeze holdouts including precedence, roots, preserved syntax and quotes')
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('elf',type=Path);check(p.parse_args().elf)
