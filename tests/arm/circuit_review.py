#!/usr/bin/env python3
"""Read-only actual ARM circuit tasks, explicitly compare old/new ELF."""
import argparse, hashlib, math, json
from pathlib import Path
from keypad import run
from wrap_feedback import volume
from system_analysis_flow import history,observe_run
from edition import png
from numeric import Calc,begin,take

DIV='1 2 TIMES 2 SLASH LP 4 PLUS 2 RP ENTER . .'
BASE='3 F1 2 ENTER NEG 1 ENTER 3 ENTER NEG 1 ENTER 2 ENTER 0 '
RLC='1 0 SLASH LP 1 0 PLUS LP 1 0 0 0 TIMES 0 DOT 0 2 MINUS 1 SLASH LP 1 0 0 0 TIMES 0 DOT 0 0 0 1 RP RP TIMES SH 2 RP ENTER . .'
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def count(k):return sum(v!='.' for v in k.split())
def keys(p,lang,name,k,want):
    d=volume(lang,False)
    run(p,d,k+' HOME',settings=True)
    h=history(d);assert h and h[-1][0]=='E',(name,h)
    result=h[-1][2]
    if name=='series-RLC-I':assert abs(complex(result.replace('*i','j').replace('i','j'))-(.5-.5j))<1e-12,result
    else:assert result==want,(name,result,want)
    print('PASS',lang,name,count(k),h[-1],flush=True)
    return dict(keys=count(k),route=k,expression=h[-1][1],result=result)

def journey(p,lang,new,out):
    d,frames=observe_run(p,lang,False,BASE+('F5 F3 RIGHT' if new else 'F5 RIGHT'),True)
    if new:
        first=frames[-3][2];check1=frames[-2][2];check2=frames[-1][2]
        assert '1' in first and '2' in first,first
        assert 'x' in first and 'y' in first,first
        assert ('Left side','等式左边')[lang] in check1 and ('Left side','等式左边')[lang] in check2,(check1,check2)
        assert check1.count('3')>=2 and check1.count('0')>=2 and check2.count('0')>=4,(check1,check2)
        print('PASS simultaneous values and per-row checks',lang,first,check1,check2,flush=True)
        shots=[frames[-4][1],frames[-3][1],frames[-2][1],frames[-1][1]]
        both=count('SH F5 '+BASE+'F5')
    else:
        first=frames[-2][2];second=frames[-1][2]
        assert '2' in first and '1' in second,(first,second)
        assert '1' not in first and '2' not in second,(first,second)
        shots=[frames[-3][1],frames[-2][1],frames[-1][1]]
        both=count('SH F5 '+BASE+'F5 RIGHT')
    png(out/f'circuit-linear-{"new" if new else "old"}-{lang}.png',shots,2,len(shots))
    reports={}
    for name,k,want in (
      ('divider',DIV,'4'),
      ('node-x-paste','SH F5 '+BASE+'F5 F5 ENTER . .','2'),
      ('node-y-paste','SH F5 '+BASE+'F5 RIGHT F5 ENTER . .','1'),
      ('node-exact-whole','SH F5 '+BASE+'F4 APPS SH RP ENTER . .','list[[2,1]]'),
      ('series-RLC-I',RLC,None)
    ):reports[name]=keys(p,lang,name,k,want)
    return dict(elf=sha(p),language=lang,both_node_values=both,
                checked_row1_keys=count('SH F5 '+BASE+'F5 F3') if new else None,
                checked_both_rows_keys=count('SH F5 '+BASE+'F5 F3 RIGHT') if new else None,
                cases=reports)

def cas(p):
    c=Calc(p);res={}
    for expr,want in (
      ('linsolve([2*x-y=3,-x+2*y=0],[x,y])','[2,1]'),
      ('inv([[2,-1],[-1,2]])*[[3],[0]]','[[2],[1]]'),
      ('rref([[2,-1,3],[-1,2,0]])','[[1,0,2],[0,1,1]]'),
      ('10/(10+(1000*(2/100)-1/(1000*(1/10000)))*i)','(1-i)/2'),
      ('abs(1/2-i/2)','1/2*sqrt(2)'),
      ('arg(1/2-i/2)','-1/4*pi'),
      ('1/(1-2e-6*1000^2+0.001*1000*i)','-.5-.5*i')
    ):
      begin(c,expr,False);c.worker();ret=take(c)
      assert ret[0]==0 and ret[1]==want,(expr,ret,want)
      res[expr]=ret
      print('PASS CAS',expr,ret,flush=True)
    return res

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('old',type=Path);p.add_argument('new',type=Path);p.add_argument('out',type=Path);a=p.parse_args()
    a.out.mkdir(parents=True,exist_ok=True)
    result=dict(old=sha(a.old),new=sha(a.new),runs=[])
    print('ELF',result,flush=True)
    for lang in (0,1):
      result['runs'].append(dict(old=journey(a.old,lang,False,a.out),new=journey(a.new,lang,True,a.out)))
      (a.out/'circuit-summary.json').write_text(json.dumps(result,indent=2,ensure_ascii=False)+'\n')
    result['old_cas']=cas(a.old);result['new_cas']=cas(a.new)
    assert result['old_cas']==result['new_cas']
    (a.out/'circuit-summary.json').write_text(json.dumps(result,indent=2,ensure_ascii=False)+'\n')
    print('PASS circuit complete compared old/new, bilingual UI and CAS results',flush=True)
