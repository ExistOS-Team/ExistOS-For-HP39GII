#!/usr/bin/env python3
"""Build-identified ARM ABI and keyboard/renderer contracts. Fail closed on missing assets."""
import argparse,hashlib,json,os,re,shlex,subprocess,sys
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('out',type=Path);a=p.parse_args()
out=a.out.resolve();out.mkdir(parents=True,exist_ok=True)
work=Path(__file__).resolve().parents[2]
pkg=Path(os.environ.get('HP39_TEST_PACKAGE',work.parent)).resolve()
q=pkg/'qa'
assert (pkg/'qa-r10'/'controls_current.py').is_file(),f'Missing release-route QA; HP39_TEST_PACKAGE must name this candidate package: {q}'
def pick(var,items):
 if os.environ.get(var):items=[Path(os.environ[var]).expanduser().resolve()]
 for path in items:
  if path.is_file():return path
 raise SystemExit(f'Missing {var}: set it to an existing file. Searched: '+', '.join(map(str,items)))
if os.environ.get('HP39_ARM_ELF') and not os.environ.get('HP39_TEST_ELF'):os.environ['HP39_TEST_ELF']=os.environ['HP39_ARM_ELF']
chain_hint=os.environ.get('HP39_TEST_CHAIN','10')
elf=pick('HP39_TEST_ELF',[pkg/f'build-both-gcc{chain_hint}/System/sys.elf',pkg/f'delivery/gcc{chain_hint}/sys.elf'])
sha=lambda f:hashlib.sha256(f.read_bytes()).hexdigest()
elfsha=sha(elf)
seal=elf.parent/'FIRMWARE.sha256'
if seal.is_file():
 expected=next((line.split()[0] for line in seal.read_text().splitlines() if line.split()[-1]=='sys.elf'),None)
 assert expected==elfsha,('ELF not identical to checkpoint seal',elf)
g=os.environ.get('HP39_TEST_CHAIN',next((m[1] for part in elf.parts if (m:=re.search(r'gcc(10|14)$',part))),chain_hint))
if g not in ('10','14'):raise SystemExit('Specify HP39_TEST_CHAIN=10 or 14 for a custom ELF path')
bf=pick('HP39_TEST_CXX_FLAGS',[elf.parent/'CMakeFiles/sys.elf.dir/flags.make',pkg/f'build-both-gcc{g}/System/CMakeFiles/sys.elf.dir/flags.make'])
flag=bf.read_text();cxx=Path(re.search(r'^# compile CXX with (.*)$',flag,re.M).group(1))
version=subprocess.check_output([str(cxx),'-dumpversion'],text=True).strip()
assert version.split('.')[0]==g,('Compiler/ELF chain mismatch',g,version)
opt=sum((shlex.split(re.search('^'+k+r' = (.*)$',flag,re.M).group(1)) for k in ('CXX_DEFINES','CXX_INCLUDES','CXX_FLAGS')),[])
nm=cxx.with_name(cxx.name.replace('g++','nm'));obj=out/'layout.o'
subprocess.run([str(cxx),*opt,'-I'+str(work/'System/applications/user/calc'),'-c',str(work/'tests/ui/arm_layout.cpp'),'-o',str(obj)],check=True)
raw=subprocess.check_output([str(nm),'-S','--radix=d',str(obj)],text=True)
sizes={k:int(v) for v,k in re.findall(r'^\d+\s+(\d+)\s+[A-Z]\s+layout_(\w+)$',raw,re.M)}
assert len(sizes)==4 and 0<sizes['Book']<496 and 0<sizes['Desk']<=2048 and 0<sizes['Nav']<=224
arm=work/'tests/arm'
# This path only contributes the installed Python Unicorn/elftools libraries.
# It is not the source of any executable firmware or test corpus.
sim=Path(os.environ.get('HP39_ARM_SIM',pkg.parent/'ExistOS-For-HP39GII/build/arm-sim')).resolve()
env={**os.environ,'PYTHONDONTWRITEBYTECODE':'1','PYTHONPATH':os.pathsep.join(map(str,
 (pkg/'qa-r9',pkg/'qa-r8/data',q/'r6-data',q/'r4-data',q/'r5-data',arm,work/'tools',sim,q/'r4-core',q/'r3-legacy/giac')))}
print('ARM926 layout:',sizes,'ELF:',elf,'SHA:',elfsha,flush=True)
groups={
 'focus-and-HOME-APPS':(q/'r6-hub/verify.py',elf,out/'hub','--part','graphs','--lang','both'),
 'old-curve-menu-to-live-XY/params':(pkg/'qa-r10/controls_current.py',elf,out/'controls'),
 'r6-object-and-repaint':(pkg/'qa-r10/objects_current.py',elf,out/'graph'),
 'full-command-info':(q/'r6-calc/catalog_help.py',elf,out/'catalog-help'),
 'history-3d-and-drafts':(pkg/'qa-r10/history_compat.py',elf,out/'history'),
 'curve-sampling-and-bitmap-ownership':(q/'r3-legacy/native/native-plots.py',elf,out/'native-plots.json',q/f'r3-legacy/ref/gcc{g}/native4.json'),
 'selection-history-packed-pixels':(arm/'history_browse.py',elf),
 'restored-natural-input-slots':(q/'r4-core/natural_depth.py',elf),
 'current-integral-box-table-lists-and-repaint':(pkg/'qa-r10/linked_current.py',elf,out/'current-links'),
 'live-pending-worker':(q/'r4-core/pending_keys.py',elf),
 'native-calculator-and-grid':(q/'r4-core/native_core.py',elf,out/'native-core'),
 'reference-solver-and-variables':(pkg/'qa-r10/engineering_journeys.py',elf,out/'reference-zh','--lang','1'),
 'reference-en':(pkg/'qa-r10/engineering_journeys.py',elf,out/'reference-en','--lang','0'),
 'reference-numeric-continuity':(work/'tests/ui/reference_extra.py',elf,out/'reference-extra'),
 'solver-ode-tables':(pkg/'qa-r10/solver_modes.py',elf,out/'solver','--lang','0'),
 'solver-ode-tables-zh':(pkg/'qa-r10/solver_modes.py',elf,out/'solver-zh','--lang','1'),
 'r6-solver-matrix-en':(pkg/'qa-r10/solver_legacy.py',elf,out/'r6-solver-en','--lang','0'),
 'r6-solver-matrix-zh':(pkg/'qa-r10/solver_legacy.py',elf,out/'r6-solver-zh','--lang','1'),
 'probability-distributions':(pkg/'qa-r10/chance_current.py',elf,out/'chance','--expanded-fields'),
 'study-data-inspection':(pkg/'qa-r10/worksheet_current.py',elf,out/'data','--extended'),
 'worksheet-dialogs-and-undo':(pkg/'qa-r10/worksheet_workflow.py',elf,out/'worksheet-dialogs'),
 'legacy-data-and-inference':(pkg/'qa-r9/legacy_native_journey_r9.py',elf,out/'legacy-data'),
 'origin-fit-xy':(pkg/'qa-r10/origin_current.py',elf,out/'origin-fit'),
}
from host_cases import repl
assert all(label in groups for items in repl.values() for label in items.split(', ')), 'unbound ARM replacement'
from concurrent.futures import ThreadPoolExecutor
def check(item):
 label,args=item
 assert Path(args[0]).is_file(),('Missing required route',label,args[0])
 log=out/(label.replace('/','-')+'.log')
 print('ARM required:',label,flush=True)
 with log.open('w') as f:
  try: rc=subprocess.run([sys.executable,'-Bu',*map(str,args)],env=env,stdout=f,stderr=subprocess.STDOUT,timeout=600).returncode
  except subprocess.TimeoutExpired: rc=124
 print('PASS' if rc==0 else 'FAIL',label,flush=True)
 if rc:print(log.read_text(errors='replace')[-1400:],flush=True)
 assert sha(elf)==elfsha,'ELF modified during acceptance'
 return dict(label=label,exit=rc,log=log.name)
with ThreadPoolExecutor(max_workers=max(1,min(4,int(os.environ.get('HP39_UI_JOBS','2'))))) as pool:
 results=list(pool.map(check,groups.items()))
passed=[r['label'] for r in results if r['exit']==0]
(out/'contracts.json').write_text(json.dumps(dict(elf_sha256=elfsha,chain=g,compiler=version,layout=sizes,passed=passed,results=results),indent=2))
bad=[r['label'] for r in results if r['exit']]
print('ARM contracts:',len(passed),'passed /',len(groups),'mandatory; failures:',bad,flush=True)
raise SystemExit(bool(bad))
