"""R6 independent ordinary catalog validation: linked inventory, searches, UI and oracle."""
import argparse,json,re,contextlib,io,sys
from pathlib import Path
from calc import Calc, TEXT, ENGINE
from numeric import begin,take
from math_release import inventory
from focus_r3 import letters,KEYS
from wrap_feedback import volume
from catalog_expansion_review import inspect_insert
from fd import session
KEYS.update(ALPHA=56)
HERE=Path(__file__).resolve().parent
ROWS=json.loads((HERE/"catalog_r6_manifest.json").read_text())
p=argparse.ArgumentParser();p.add_argument("baseline",type=Path);p.add_argument("candidate",type=Path);p.add_argument("--keypad",choices=["en","zh"]);p.add_argument("--out",type=Path);args=p.parse_args()
old,new=Calc(args.baseline),Calc(args.candidate)
bn,bf,br,bk=inventory(args.baseline,old);nn,nf,nr,nk=inventory(args.candidate,new)
assert len(br)==415 and len(nr)==450 and nr[:415]==br and bn==nn and bf==nf and bk==nk
names=[r[0] for r in nr];assert names[415:]==[r[0] for r in ROWS]
c=Calc(args.candidate,volume=volume(0,False),ui=True); sym=c.sym
filt=sym["_Z17calcCatalogFilterhPKcP18CalcCatalogMatchesi"]
match=sym["_ZNK18CalcCatalogMatchesixEi"]
get=sym["_Z14calcCatalogGeti"]
prefix=sym["_Z27calcCatalogCompletionPrefixPKcj"]
completion=sym["_Z23calcCatalogCompletionIdj"]
from catalog_abi import zh_name
zhd=sym["_Z19calcCatalogDetailZhiRA64_c"];end=sym.get("_Z19calcCatalogDetailEniRA64_c",sym.get("_Z19calcCatalogDetailEni"))
def cstr(ptr,n=128): return bytes(c.u.mem_read(ptr,n)).split(b"\0",1)[0].decode()
def filter(query,cat=0):
 c.u.mem_write(TEXT,query.encode()+b"\0")
 count=c.call(filt,cat,TEXT,ENGINE,480)
 return [c.call(match,ENGINE,k) for k in range(count)]
def complete(query):
 c.u.mem_write(TEXT,query.encode()+b"\0")
 packed=c.call(prefix,TEXT,len(query));start,n=packed&65535,packed>>16
 return [c.call(completion,start+k) for k in range(n)]
# check old linked translations were not accidentally reordered or changed during repacking
old_ui=Calc(args.baseline,volume=volume(0,False),ui=True)
def oldstr(ptr,n=128):return bytes(old_ui.u.mem_read(ptr,n)).split(b"\0",1)[0].decode()
for i in range(415):
 assert zh_name(c,i)==oldstr(old_ui.call(old_ui.sym["_Z13calcCatalogZhi"],i))
 assert cstr(c.call(end,i,TEXT+256))==oldstr(old_ui.call(old_ui.sym["_Z19calcCatalogDetailEni"],i))
 assert cstr(c.call(zhd,i,TEXT+256),64)==oldstr(old_ui.call(old_ui.sym["_Z19calcCatalogDetailZhiRA64_c"],i,TEXT+256),64)
demos=[cstr(c.read32(sym["_ZN5guideL7catalogE"]+12*k)) for k in range(43)]
results=[]
for i,row in enumerate(ROWS,415):
 name,template,hint,cat,rank,label,py,detail_zh,detail_en,expr,want=row
 recipe=template.replace("@","");caret=template.index("@")
 entry=c.call(get,i)
 assert nr[i][1]==recipe and len(recipe)-nr[i][3]==caret
 assert zh_name(c,i)=="\x1f"+label
 assert cstr(c.call(end,i,TEXT+256))==detail_en and cstr(c.call(zhd,i,TEXT+256),64)=="\x1f"+detail_zh
 assert nn[nn.index(name)]==name and nf[nn.index(name)] is not None
 physical="".join(ch for ch in name.lower() if ch.isalpha());pins="".join(s[0] for s in py.split())
 for q in (name,name.lower(),name[-3:],physical,pins):
  assert i in filter(q),(name,q)
 assert i in filter(name,nr[i][2]) and i in filter(pins,nr[i][2])
 assert i in complete(name.lower())
 ids=filter(physical); math_rank=ids.index(i)
 q=re.match("[a-z]+",name.lower()).group()
 ds=[x for x in demos if x.startswith(q)]
 covered={("ln" if x=="log" else x).lower() for x in ds}
 ids=[k for k in complete(q) if names[k].lower() not in covered]
 completion_rank=len(ds)+ids.index(i)
 # Always test computation in both modes against the unchanged R5 solver.
 outputs=[]
 for mode in (False,True):
  rr=[]
  for path in (args.baseline,args.candidate):
   w=Calc(path);begin(w,expr,mode);w.worker();rr.append(take(w))
  assert rr[0]==rr[1] and rr[1][0]==0,(name,mode,rr)
  if mode==False:assert rr[1][1]==want,(name,rr,want)
  outputs.append(rr[1])
 if args.keypad:
  lang=int(args.keypad=="zh");natural=bool(lang)
  with contextlib.redirect_stdout(io.StringIO()):
   inspect_insert(args.candidate,"MATH "+letters(physical)+" . "+"DOWN "*math_rank+"F5",lang,natural,recipe,caret)
   inspect_insert(args.candidate,"ALPHA "+letters(q)+" SH F6 "+"DOWN "*completion_rank+"F5",lang,natural,recipe,caret)
 results.append(dict(name=name,recipe=recipe,caret=caret,pinyin=pins,expression=expr,answers=outputs,math_rank=math_rank,completion_prefix=q,completion_rank=completion_rank,eval=nf[nn.index(name)]))
 print("PASS",name,"MATH",math_rank+1,"COMP",q,completion_rank+1,"EX/DEC",outputs,flush=True)
assert not c.call(get,450)
assert len(filter(""))==450
# Additional ordinary semantics for generic distribution, hypothesis testing, distributions and three coordinates.
extra=[("cdf(normald,0,1,0)","1/2"),("icdf(normald,0,1,0.975)","1.95996398454"),
("studentt([13,25],10,2,0)","0"),("Heaviside(0)","1"),("Heaviside(1)","1"),("laplace(Dirac(x-1),x,s)","exp(-s)"),
("spherical2rectangular([3,0,0])","[3,0,0]"),("is_collinear(0,1,i)","0"),("companion(x^2+3*x+2,x)","[[0,-2],[1,-3]]")]
for expr,want in extra:
 w=Calc(args.candidate);begin(w,expr);w.worker();r=take(w);assert r[:2]==(0,want),(expr,r)
print("PASS",len(results),"new rows, 415 unchanged rows/translations, full list; 35 x2 mode samples and",len(extra),"extra anchors")
if args.out:args.out.write_text(json.dumps(results,ensure_ascii=False,indent=2))
