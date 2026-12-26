"""Linked ROM audit and parser-only comparisons. No evaluating arbitrary builtins."""
from pathlib import Path
import argparse,struct
from elftools.elf.elffile import ELFFile
from unicorn import UC_HOOK_CODE
from calc import Calc,TEXT,RESULT
from math_release import inventory
def syminfo(path):
 with open(path,'rb') as f:
  return list(ELFFile(f).get_section_by_name('.symtab').iter_symbols())
def lookup_symbol_names(syms):
 r={}
 for s in syms:
  if s['st_size'] and s['st_info']['type'] in ('STT_OBJECT','STT_FUNC'):
   r.setdefault(s['st_value'],set()).add(s.name)
 return r
def first_full(keys,target):
 lo=0;n=len(keys)
 while n:
  h=n//2;m=lo+h
  if keys[m]<target:lo=m+1;n-=h+1
  elif target<keys[m]:n=h
  else:
   n=h
   while n:
    hh=n//2;mm=lo+hh
    if keys[mm]<target:lo=mm+1;n-=hh+1
    else:n=hh
   return lo
 return -1
def run(old,new):
 a,b=Calc(old),Calc(new)
 oldinv=inventory(old,a);newinv=inventory(new,b)
 assert oldinv==newinv
 names=oldinv[0]; count=len(names)
 assert count==1551
 raw=a.sym['_ZN4giac23builtin_lexer_functionsE'];meta=b.sym['_ZN4giac13hpBuiltinMetaE']
 olddata=[struct.unpack('<BbHI',a.u.mem_read(raw+12*i+4,8)) for i in range(count)]
 newdata=[(13,-124 if v&127==127 else v&127,0,v>>7) for v in b.u.mem_read(meta,count)]
 assert olddata==newdata
 helper='_ZN4giac12hpBuiltinRawEj'
 for i in range(count):
  b.u.mem_write(RESULT,b'\xa5'*8)
  b.call(b.sym[helper],RESULT,i)
  assert bytes(b.u.mem_read(RESULT,8))==bytes(a.u.mem_read(raw+12*i+4,8)),(i,names[i],b.u.mem_read(RESULT,8).hex(),a.u.mem_read(raw+12*i+4,8).hex())
 print('PASS actual linked hpBuiltinRaw all eight bytes',count,flush=True)
 sa,sb=syminfo(old),syminfo(new); ma,mb=lookup_symbol_names(sa),lookup_symbol_names(sb)
 # Prove every actual function slot retains its at_* symbol, including duplicate aliases.
 ptr='_ZN4giac24builtin_lexer_functions_E'
 for i in range(count):
  p=a.read32(a.sym[ptr]+4*i);q=b.read32(b.sym[ptr]+4*i)
  assert ma[p]&mb[q],(i,names[i],ma[p],mb[q])
 print('PASS linked names/tokens/type/reserved/quote/function slots and decoded descriptors',count,flush=True)
 keys={n.encode() for n in names}
 keys|={n+b'0' for n in keys};keys|={n[:-1] for n in keys};keys|={bytes([i]) for i in range(1,128)}
 # Avoid invalid truncated Unicode strings in parser-only test; raw search can handle bytes.
 encoded=[n.encode() for n in names]; ascii_ix={}
 for i,n in enumerate(encoded):
  if n[:1]!=b'r' and n.isascii():ascii_ix.setdefault(n,i)
 counters=[0,0]
 def hook(i):return lambda *args:counters.__setitem__(i,counters[i]+1)
 a.u.hook_add(UC_HOOK_CODE,hook(0));b.u.hook_add(UC_HOOK_CODE,hook(1))
 ixname='_ZN4giacL14hpBuiltinIndexEPKc';full='_ZN4giac18hpBuiltinFullIndexEPKc';special='_ZN4giac18has_special_syntaxEPKc'
 asc=0
 for n in sorted(keys):
  for c in (a,b):c.u.mem_write(TEXT,n+b'\0')
  if n.isascii() and n[:1]!=b'r':
   x=a.call(a.sym[ixname],TEXT);y=b.call(b.sym[ixname],TEXT)
   assert x==y==(ascii_ix.get(n,-1)&0xffffffff),(n,x,y)
   asc+=1
  y=b.call(b.sym[full],TEXT)
  assert y==first_full(encoded,n)&0xffffffff,(n,y,first_full(encoded,n))
 print('PASS direct range search',asc,'full fallback probes',len(keys),flush=True)
 counters[:]=[0,0]
 for n in sorted(keys):
  for c in (a,b):c.u.mem_write(TEXT,n+b'\0')
  x=a.call(a.sym[special],TEXT);y=b.call(b.sym[special],TEXT)
  assert x==y,(n,x,y)
 print('PASS linked has_special_syntax',len(keys),'ARM instructions',*counters,flush=True)
 # Use the real linked symbol lookup entry, not arbitrary function execution.
 # Construct a read-only 32-bit libstdc++ string view and empty gen as arguments.
 token='_ZN4giac19find_or_make_symbolERKNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEEERNS_3genEPvbPKNS_7contextE'
 counters[:]=[0,0]
 for name in names:
  n=name.encode();out=[]
  for c,m in ((a,ma),(b,mb)):
   buf=TEXT+32;c.u.mem_write(buf,n+b'\0')
   c.u.mem_write(TEXT,struct.pack('<II',buf,len(n))+bytes(16))
   c.u.mem_write(RESULT,bytes(8))
   tk=c.call(c.sym[token],TEXT,RESULT,0,0,stack=struct.pack('<I',0))
   typ,st,rs,value=struct.unpack('<BbHI',c.u.mem_read(RESULT,8))
   # type bitfield's upper bits may retain prior padding; compare actual type and subtype.
   typ&=31
   out.append((tk,typ,st, m.get(value&~3) if typ==13 else value if typ==0 else None, value&3 if typ==13 else None))
  x,y=out
  assert x[:3]==y[:3] and x[4]==y[4],(name,x,y)
  if x[1]==13: assert x[3] and y[3] and x[3]&y[3], (name,x,y)
  elif x[1]==0: assert x[3]==y[3],(name,x,y)
 print('PASS actual find_or_make_symbol',len(names),'ordinal tokens/types/function descriptors; ARM instructions',*counters,flush=True)
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('old',type=Path);p.add_argument('new',type=Path);a=p.parse_args();run(a.old,a.new)
