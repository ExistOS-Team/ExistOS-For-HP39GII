"""Linked NUM/plot numeric expressions in DEG, with independent exact/cotangent oracles."""
import math,sys,struct,argparse
from calc import Calc,TEXT,RESULT,ENGINE
def check(path,old):
 c=Calc(path); fail=0
 def form(expr):
    c.u.mem_write(TEXT,expr.encode()+b'\0')
    if c.call(c.sym['_Z21calcEvalSimpleNumericPKcbPd'],TEXT,1,RESULT):
        return struct.unpack('<d',c.u.mem_read(RESULT,8))[0]
 def point(x,mode):
    lo,hi=struct.unpack('<II',struct.pack('<d',x))
    if c.call(c.sym['_ZNK10CalcEngine17evalPlotPointFastEdbPdi'],ENGINE,0,lo,hi,stack=struct.pack('<3I',mode,RESULT,0)):
        return struct.unpack('<d',c.u.mem_read(RESULT,8))[0]
 for fn in ('sin','cos','tan'):
    c.plot(fn+'(x)')
    angles=[0.,30.,45.,60.,90.,180.,270.,360.,450.,-90.,-180.,-270.,
            math.nextafter(90.,0),math.nextafter(90.,180.),math.nextafter(-90.,0),
            9000000000000090.,float(2**75),float(2**100),float(10**100)]
    for x in angles:
      # Python integer modular arithmetic for exact full turns even beyond 2**53.
      num,den=x.as_integer_ratio(); rem=num%(360*den); quad=((rem+45*den)//(90*den)); delta=(rem-quad*90*den)/den
      v=math.radians(delta); si=math.sin(v); co=math.cos(v)
      sy,cy=[(si,co),(co,-si),(-si,-co),(-co,si)][quad%4]
      want=sy if fn=='sin' else cy if fn=='cos' else sy/cy if cy else None
      for how,value in [('form',form(fn+'('+repr(x)+')')),('point',point(x,1))]:
        ok=(value is None if want is None else value is not None and math.isclose(value,want,rel_tol=7e-15,abs_tol=0))
        if not ok: print('mismatch',how,fn,x,value,want);fail+=1
    assert math.isclose(point(.4,0),getattr(math,fn)(.4),rel_tol=3e-15)
 print('failures',fail,'of',len(angles)*3*2,'RAD controls 3')
 assert (fail>0 if old else fail==0)
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('elf');p.add_argument('--old',action='store_true');a=p.parse_args();check(a.elf,a.old)
