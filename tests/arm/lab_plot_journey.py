"""User-level cross-app discriminator: keep a mixed plot while exploring RC.
At every FIFO frame reconstruct only the submitted LCD region via editor.replay;
new graph must visibly appear and the preserved canvas must come back, not a
fresh default. History must contain the RC amplitude and the following sum.
"""
import argparse,hashlib,json,math
from pathlib import Path
from editor import replay
def hashf(b):return hashlib.sha256(b).hexdigest()
def body(t):return t.frame[22*128:96*128]
def journey(elf):
 # Keep RAD calculator defaults. First graph a genuine y=x^2, disable bootstrap
 # sine where appropriate. Study Lab operates inside this same Calc session.
 parts=[
 ('scalar','X X2 PLOT . .'),
 ('mixed','VIEWS F2 DOWN F2 DOWN F2 F5 . .'),
 ('lab','APPS ON SH F5 6 3 F3'),
 ('result','F5 ENTER . .'),
 ('back','SYMB PLOT . .'),
 ('hide','VIEWS F2 UP F2 UP F2 F5 . .'),
 ('sum','APPS 7 PLUS 8 ENTER . .')]
 ticks,history=replay(elf,' '.join(v for _,v in parts))
 assert b'\t15\n' in history,(history,)
 rows=[l for l in history.splitlines() if l.startswith(b'E\t')]
 assert len(rows)==2,history
 r=rows[0].split(b'\t')
 assert abs(float(r[1])-math.sqrt(.5))<1e-6 and abs(float(r[2])-math.sqrt(.5))<1e-6,rows
 states={};idx=0
 for name,keys in parts:
  total=len(keys.split());states[name]=ticks[idx+total-1]; idx+=total
 assert body(states['scalar'])!=body(states['mixed']), 'No visible additional geometry'
 assert body(states['back'])==body(states['mixed']), 'Lost mixed geometry after RC'
 assert body(states['hide'])==body(states['scalar']), 'Old scalar geometry not restored'
 return dict(frames=idx,history=rows[0].decode(),scalar_body=hashf(body(states['scalar'])),
             mixed_body=hashf(body(states['mixed'])),study_screen=hashf(states['lab'].frame),sum=rows[1].decode())
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('elf',type=Path);a=p.parse_args(); print(json.dumps(journey(a.elf),indent=2))
