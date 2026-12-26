#!/usr/bin/env python3
"""Read-only two-node resistor change, compare correct unscaled/scaled KCL routes."""
from pathlib import Path
import sys,hashlib,json
from system_analysis_flow import observe_run,history,numeric,has_close
from edition import png
p=Path(sys.argv[1]);out=Path(sys.argv[2])
base='3 F1 2 ENTER NEG 1 ENTER 3 ENTER NEG 1 ENTER 2 ENTER 0 F5'
routes={
 'unscaled':base+' F1 RIGHT 1 DOT 5 ENTER NEG 0 DOT 5 ENTER ENTER NEG 0 DOT 5 ENTER 1 DOT 5 F5',
 'scaled':base+' F1 RIGHT 3 RIGHT RIGHT 6 DOWN LEFT 3 F5'
}
result={'elf':hashlib.sha256(p.read_bytes()).hexdigest(),'runs':[]}
for lang in (0,1):
  for name,seq in routes.items():
    _,rows=observe_run(p,lang,False,seq,True)
    a,b=('2.25','0.75')
    assert a in rows[-1][2] and b in rows[-1][2],(lang,name,rows[-1][2])
    first=rows[2+len(base.split())-1];assert '2' in first[2] and '1' in first[2],first[2]
    result['runs'].append(dict(lang=lang,method=name,keys=2+len(seq.split()),route='SH F5 '+seq,first=[2,1],second=[2.25,.75]))
    if name=='scaled':
      png(out/f'circuit-iteration-{lang}.png',[first[1],rows[-2][1],rows[-1][1]],2,3)
      seq2=seq+' SH F5 ENTER . .'
      d,_=observe_run(p,lang,False,seq2,True)
      h=history(d);assert h and has_close(numeric(h[-1][1]),(2.25,.75)),h
      result['runs'][-1]['all_value_keys']=2+sum(k!='.' for k in seq2.split())
      result['runs'][-1]['all_value_history']=h[-1]
      print('PASS',lang,'scaled vector transferred without retyping',h[-1],flush=True)
    print('PASS',lang,name,2+len(seq.split()),[2.25,.75],flush=True)
(out/'circuit-iteration.json').write_text(json.dumps(result,indent=2)+'\n')
