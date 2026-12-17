"""Printed SHIFT+( / SHIFT+) across Calc and Lab, with byte-checked outputs."""
from pathlib import Path
from editor import replay
from keypad import run
from fatfs import FatFs,PRIMARY,snapshot
import argparse
CASES=[
  ('Calc existing','. 7 SH LP ON SH RP ENTER . .',None,b'E\t7\t7'),
  ('Units copy then Calc','. SH F5 1 F2 0 SH LP APPS SH RP ENTER . .',None,b'E\t32\t32'),
  ('Numeric copy then Units paste','. 2 SH LP ON SH F5 1 F2 SH RP F5 ENTER . .',None,b'E\t35.6\t35.6'),
  ('Constant with unit','. SH F5 2 DOWN SH LP APPS SH RP ENTER . .',None,b'9.80665_(m/s^2)'),
  ('Constant without unit','. SH F5 2 F3 SH LP APPS SH RP ENTER . .',None,b'E\t299792458\t299792458'),
  ('History selected answer','. UP UP SH LP F6 SH RP ENTER . .',b'E\t7+1\t8\nE\t5+1\t6\n',b'E\t8\t8'),
  ('History error keeps clipboard','. 9 SH LP ON UP SH LP F6 SH RP ENTER . .',b'!\t1/0\tundefined\n',b'E\t9\t9'),
  ('Exact unrounded table pair','. SYMB X X2 ENTER . . NUM . SH LP APPS SH RP ENTER . .',None,b''),
  ('List cell copy then paste','. SH 7 . ENTER 2 SH LP ENTER SH RP F5 . F6 HOME',None,b''),
]
def main(path,baseline):
    for label,keys,data,expect in CASES:
        if label=='List cell copy then paste':
            v=FatFs()
            run(path,v,keys)
            assert v.committed==b'L1\t[2,2]\n'
            print('PASS',label,v.committed,flush=True)
            continue
        _,history=replay(path,keys,True,saved=data)
        line=history[25:].splitlines()[-1]
        if expect: assert expect in line,(label,line)
        else: assert line.startswith(b'E\t[') and line.count(b',')>=1,(label,line)
        if baseline and label in ('Calc existing','Numeric copy then Units paste'):
            _,old=replay(baseline,keys,True,saved=data)
            assert old==history,(label,old,history)
        print('PASS',label,line,flush=True)
    v=FatFs({PRIMARY:snapshot(3,b'L1\t[2,4,6]\n')})
    run(path,v,'SH 7 . NUM . SH LP F6 F6 SH RP ENTER . . HOME')
    assert v.files['/calc_history.txt'].endswith(b'E\t4.0\t4\n')
    assert not v.committed
    print('PASS statistics first visible estimate, no save',flush=True)
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('elf',type=Path);p.add_argument('--baseline',type=Path)
    a=p.parse_args();main(a.elf,a.baseline)
