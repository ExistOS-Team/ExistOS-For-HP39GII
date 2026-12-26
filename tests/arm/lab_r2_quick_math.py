"""Portable basic verification on the actual supplied ARM ELF, not a host reimplementation."""
import argparse,hashlib,sys,math
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('elf',type=Path);p.add_argument('source_tree',type=Path,help='extracted work/ directory')
p.add_argument('--sim-deps',type=Path,help='optional dir for Unicorn2/pyelftools')
args=p.parse_args();src=args.source_tree.resolve()
sys.path[:0]=[str(src/'tests'/'arm'),str(src/'tools')]+([str(args.sim_deps.resolve())] if args.sim_deps else [])
from numeric import Calc,begin,take
c=Calc(args.elf.resolve())
print('ELF SHA256',hashlib.sha256(args.elf.read_bytes()).hexdigest())
for expr,expect in [
 ('diff(x^3,x)','3*x^2'),('is_collinear(0,1,2)','1'),('ordinate([3,4])','4'),
 ('normald_icdf(1e-20)',-9.2623400898),('normald_icdf(1e-300)',-37.0470962994),
 ('normald_icdf(1-10^(-300))',37.0470962994),('exponentiald_icdf(2,1e-20)',5e-21),
 ('plot(x^2,x=-1..1)','Graphic object')]:
 begin(c,expr,False,False);c.worker();code,ans,_=take(c)
 if not isinstance(expect,str): ok=math.isclose(float(ans),expect,rel_tol=2e-11,abs_tol=0.)
 else:ok=ans==expect
 if code!=0 or not ok:raise SystemExit(f'FAIL {expr}: {code} {ans!r}; expected {expect!r}')
 print(f'PASS {expr}: {ans}')
