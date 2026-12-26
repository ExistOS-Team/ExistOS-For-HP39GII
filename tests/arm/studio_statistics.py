"""HP39gII actual FIFO/LCD/CAS: pick one documented statistic into an existing draft."""
import sys,math,hashlib
from pathlib import Path
from fractions import Fraction
from keypad import run
from wrap_feedback import volume
from fatfs import PRIMARY,snapshot
from studio_workflow_audit import hist
def check(elf,lang):
    print('ELF',hashlib.sha256(elf.read_bytes()).hexdigest(),'language',lang,flush=True)
    fixture=b'L1\t[1,2,3,4]\nL2\t[3,5,7,9]\nL3\t[7]\nL4\t[4,4,4,4]\n'
    intro='SH F5 4 . NUM . '
    cases=[]
    for i,x in enumerate([2.5,math.sqrt(1.25),math.sqrt(5/3),1,4]):cases.append(('X '+str(i),intro+'DOWN '*i+'ENTER',x))
    cases.append(('F3 accented draft','7 PLUS '+intro+'F3',9.5))
    for i,x in enumerate([2,1,1,2.5,6]):cases.append(('fit '+str(i),intro+'2 . '+'DOWN '*i+'ENTER',x))
    cases.extend([('Y mean',intro+'2 . F2 ENTER',6),
                  ('from graph to summary',intro+'2 . F4 RIGHT RIGHT F3 ENTER',2),
                  ('undefined corr reversible','9 PLUS '+intro+'4 . DOWN DOWN ENTER UP UP ENTER',9),
                  ('one sample SD rejected','9 PLUS '+intro+'DOWN DOWN ENTER UP UP ENTER',16),
                  ('clipboard retained','8 ENTER . . UP SH LP F6 '+intro+'ENTER PLUS SH RP',10.5)])
    for n,k,w in cases:
        source=b'L1\t[7]\n' if n=='one sample SD rejected' else fixture
        disk=volume(lang,bool(lang));disk.files[PRIMARY]=snapshot(73,source)
        run(elf,disk,k+' ENTER . . HOME',settings=True)
        h=hist(disk)
        assert h and h[-1][0]=='E' and math.isclose(float(Fraction(h[-1][2])),w,rel_tol=1e-8),(n,k,h,w)
        assert disk.committed is None and disk.files[PRIMARY]==snapshot(73,source),n
        print('PASS',n,k,h[-1][1:3],flush=True)
if __name__=='__main__':
    for l in (0,1):check(Path(sys.argv[1]),l)
