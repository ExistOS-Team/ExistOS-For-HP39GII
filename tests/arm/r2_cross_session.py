"""Traverse multiple modal owners in one real Calc session, without touching a source matrix/slot."""
import argparse,hashlib,json,math,struct,zlib
from fractions import Fraction
from pathlib import Path
from replicate_journey import seq
import lab_xy_journey as xy
from line_import_gate import M
def native(d,f):
 buf=b''.join(b'\0'+bytes(c*17 for v in f[i:i+128] for c in (v>>4,v&15)) for i in range(0,len(f),128))
 def ch(t,b):return struct.pack('>I',len(b))+t+b+struct.pack('>I',zlib.crc32(t+b))
 d.write_bytes(b'\x89PNG\r\n\x1a\n'+ch(b'IHDR',struct.pack('>IIBBBBB',256,127,8,0,0,0,0))+ch(b'IDAT',zlib.compress(buf,9))+ch(b'IEND',b''))
def main(a):
 cases={}
 groups=[(0,[0,2]),(1,[5,7]),(2,[4,6])]
 q=seq(groups,False)
 route=('7 PLUS '+q+'SH F3 F1 F6 ENTER ENTER . . SH VARS F3 F5 ENTER . . SH F5 3 F1 VARS 1 . . F5 F3 F6 SH F5 ENTER . . SH F5 F1 SH F3 DOWN ENTER ENTER . .')
 for lang in (0,1):
  z,f=xy.run(a.elf,lang,'multitool',route,0.09172111331157184,(),False,False,M)
  h=z['history'];assert len(h)==4 and h[0][2]=='13' and h[2][2]=='[2,3,-1]' and math.isclose(float(Fraction(h[1][2])),13/0.3048,rel_tol=1e-9),h
  cases[str(lang)]=dict(route=route,physical_keys=z['physical_keys'],results=h,
      frame_sha=[x['frame_sha'] for x in z['per_key']])
  indices=[route.split().index('F1',route.split().index('F3')+1),route.split().index('F6',route.split().index('F3')+1),
           route.split().index('VARS')+1,route.split().index('VARS',route.split().index('VARS')+1)+4,
           route.split().index('VARS',route.split().index('VARS')+1)+5]
  for i,n in zip(indices,('assumptions','fit','units','solution','substitute')):
   native(a.out.with_name(f'native-{lang}-{n}.png'),f[i]['frame'])
  print('PASS',lang,len(f),h,flush=True)
 a.out.write_text(json.dumps(dict(elf=hashlib.sha256(a.elf.read_bytes()).hexdigest(),cases=cases),ensure_ascii=False,indent=2)+'\n')
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('out',type=Path);main(p.parse_args())
