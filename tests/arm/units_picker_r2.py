"""R2 same-input unit/constant/round-trip routes through the actual ARM Lab.
Usage: python -B units_picker_r2.py R2.elf [--baseline R1.elf] [--prefix evidence/prefix]
"""
import argparse, math, json
from pathlib import Path
from editor import replay
from keypad import KEYS
from edition import png
KEYS['VARS']=24

def run_case(elf,seq):
    ticks,hist=replay(elf,seq+' ENTER . .',insns=True)
    cards=[line.split(b'\t') for line in hist.splitlines() if line.startswith(b'E\t')]
    assert len(cards)==1,(seq,hist)
    raw=cards[0][1].decode()
    try: value=float(raw.strip('()'))
    except ValueError: raise AssertionError((seq,hist))
    return ticks,value,raw,hist

def stats(ticks):
    return {'keys':len([t for t in ticks if t.key!='.']),
            'arm_instructions':sum(t.work for t in ticks[1:]),
            'lcd_pixels':sum(t.pixels for t in ticks[1:])}

def check(elf,baseline,prefix):
    # Use identical physical quantities and verify the inserted Calc card,
    # not only the workbench renderer. Baseline uses shortest known native
    # cycle paths; no artificially long prior sequence.
    cases=[
      ('yd', 'SH F5 1 1 0 0 DOWN RIGHT RIGHT RIGHT RIGHT RIGHT RIGHT F5',
             'SH F5 1 1 0 0 DOWN VARS 8 F5',100/.9144),
      ('pressure', 'SH F5 1 F2 F2 F2 F2 F2 F2 F2 1 0 1 3 2 5 DOWN RIGHT RIGHT RIGHT F5',
                   'SH F5 1 SYMB 8 1 0 1 3 2 5 DOWN VARS 5 F5',1),
      ('avogadro','SH F5 2 RIGHT RIGHT UP UP F3 F4',
                  'SH F5 0 VARS 7 F3 F4',6.02214076e23),
      ('reverse','SH F5 1 1 0 0 DOWN RIGHT RIGHT RIGHT RIGHT RIGHT RIGHT F4 RIGHT RIGHT RIGHT RIGHT RIGHT F5',
                 'SH F5 1 1 0 0 DOWN VARS 8 NUM F5',100),
      ('absolute','SH F5 1 F2 NEG 2 7 3 DOT 1 5 F4 LEFT F5',
                  'SH F5 1 F2 NEG 2 7 3 DOT 1 5 NUM F5',-273.15),
    ]
    rows=[];screens=[]
    for name,old,new,val in cases:
        if baseline:
            a,x,raw,hist=run_case(baseline,old)
            assert math.isclose(x,val,rel_tol=1e-12,abs_tol=1e-12),(name,x,val)
        b,y,newraw,hist=run_case(elf,new)
        assert math.isclose(y,val,rel_tol=1e-12,abs_tol=1e-12),(name,y,val)
        if name in ('reverse','absolute'):assert newraw in ('100','(-273.15)'),(name,newraw)
        row={'name':name,'new':stats(b),'new_card':newraw}
        if baseline:
            row.update(old=stats(a),old_card=raw,
                       keys_saved=stats(a)['keys']-stats(b)['keys'])
        print(name,row);rows.append(row)
        for i,t in enumerate(b):
            if t.key in ('SYMB','VARS','NUM') or (i>0 and b[i-1].key in ('SYMB','VARS')):screens.append(t.frame)
    # Negative input and picker cancellation leave both unit and typed draft
    # intact. A new value typed after NUM must NOT use old anchor.
    edge=[
      ('cancel','SH F5 1 1 2 DOT VARS F2 F6 7 DOWN F5',12.7/.3048),
      ('edit','SH F5 1 1 0 0 NUM 2 F5',2*.3048),
      ('const','SH F5 0 MATH NUM F5',299792458),
      ('tempdelta','SH F5 1 SYMB F2 8 NEG 1 0 F5',-18.),
      ('draft','2 PLUS SH F5 1 SYMB 8 1 0 1 3 2 5 DOWN VARS 5 F5',None),
    ]
    for name,seq,val in edge:
        if val is None:
            ts,hist=replay(elf,seq+' ENTER . .',insns=True)
            assert b'E\t2+1\t3' in hist,(name,hist)
        else:
            ts,v,raw,hist=run_case(elf,seq)
            assert math.isclose(v,val,rel_tol=1e-12,abs_tol=1e-12),(name,v,val)
        print('PASS',name)
    # Below absolute zero by less than binary64 spacing: no result card,
    # whereas the same decimal in the temperature-difference group is valid.
    below='SH F5 1 F2 NEG 2 7 3 DOT 1 5 '+' '.join('000000000000001')+' F5 ENTER . .'
    ts,hist=replay(elf,below,insns=True)
    assert not any(x.startswith(b'E\t') for x in hist.splitlines()),hist
    print('PASS sub-ULP absolute-zero rejection')
    if prefix:
        Path(str(prefix)+'.json').write_text(json.dumps(rows,indent=2))
        png(Path(str(prefix)+'.png'),screens,2,2)
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('--baseline',type=Path)
    p.add_argument('--prefix',type=Path);p.add_argument('--baseline-only',action='store_true')
    a=p.parse_args()
    if a.baseline_only:
        for seq in [
          'SH F5 1 1 0 0 DOWN RIGHT RIGHT RIGHT RIGHT RIGHT RIGHT F5',
          'SH F5 1 F2 F2 F2 F2 F2 F2 F2 1 0 1 3 2 5 DOWN RIGHT RIGHT RIGHT F5',
          'SH F5 2 RIGHT RIGHT UP UP F3 F4',
          'SH F5 1 1 0 0 DOWN RIGHT RIGHT RIGHT RIGHT RIGHT RIGHT F4 RIGHT RIGHT RIGHT RIGHT RIGHT F5',
          'SH F5 1 F2 NEG 2 7 3 DOT 1 5 F4 LEFT F5']:
            t,v,raw,h=run_case(a.elf,seq);print(seq,raw,stats(t))
    else:check(a.elf,a.baseline,a.prefix)
