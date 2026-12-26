#!/usr/bin/env python3
"""Real ARM routes of reduced/reordered R4 Lab, no compatibility claim for migrated keys."""
import argparse,hashlib,json
from pathlib import Path
from studio_workflow_audit import hook_run,volume,hist,png
from fatfs import PRIMARY,snapshot
ONE=b'L1\t[1,2,3,4]\n'
TWO=b'L1\t[1,2,3]\nL2\t[4,5,6]\n'
MATRIX=b'M1\t[[1,2],[3,4]]\n'
INVALID=b'L1\t[1,x]\n'
CONST=b'L1\t[2,2,2]\nL2\t[3,4,5]\n'
SINGLE=b'L1\t[6]\n'
LARGE=('L1\t['+','.join(map(str,range(1,26)))+']\n').encode()

def check(elf,prefix,lang):
 out={};images=[];focused=[]
 def run(name,route,source=None,answer=None,pairs=(),checks=()):
  d=volume(lang,bool(lang))
  if source is not None:d.files[PRIMARY]=snapshot(73,source)
  frames=hook_run(elf,lang,False,route.split(),d,True)
  if answer is not None:
   h=hist(d);assert len(h)==1 and float(h[0][2])==answer,(name,h)
  for a,b in pairs:assert frames[a]['frame']==frames[b]['frame'],(name,a,b)
  for idx,term in checks:
   raw='\n'.join(t for _,_,t in frames[idx]['text'])
   assert term[lang] in raw,(name,idx,term,raw)
  assert d.committed is None,(name,'write')
  if source is not None:assert d.files[PRIMARY]==snapshot(73,source)
  keys=sum(k['key']!='.' for k in frames)
  out[name]=dict(route=route,physical_keys=keys,answer=answer,instructions=sum(f['instructions'] for f in frames),sha256=hashlib.sha256(frames[-1]['frame']).hexdigest())
  images.append(frames[-1]['frame'])
  if name in ('unique_auto','multi_choose_x','multi_switch_fit','empty_refuse','oversize_refuse'):focused.extend(frames[i]['frame'] for i,_ in checks)
  print('PASS',lang,name,out[name],flush=True)
  return frames
 run('unique_auto','7 PLUS SH F5 F3 . . ENTER ENTER . .',ONE,9.5,checks=((6,('X:L1','X:L1')),))
 run('old_editor_route','7 PLUS SH F5 4 . NUM . ENTER ENTER . .',ONE,9.5)
 run('multi_choose_x','7 PLUS SH F5 F3 . 2 . ENTER ENTER . .',TWO,12,checks=((5,('Choose X','选择X')),(7,('X:L2','X:L2'))))
 run('multi_switch_fit','SH F5 F3 . 2 . F6 1 . 2 . ENTER ENTER . .',TWO,1,checks=((3,('Choose X','选择X')),(5,('X:L2','X:L2')),(8,('X:L1','X:L1')),(10,('Y:L2','Y:L2'))))
 run('return_parent','SH F5 RIGHT F3 . 1 . F6 F6',TWO,pairs=((2,8),))
 run('single_sample_undef','7 SH F5 F3 . . DOWN DOWN ENTER APPS ENTER . .',SINGLE,7,checks=((5,('X:L1','X:L1')),(8,('Undefined','无定义'))))
 run('constant_x_undef','7 SH F5 F3 . 1 . 2 . ENTER APPS ENTER . .',CONST,7,checks=((8,('X:L1','X:L1')),(9,('Undefined','无定义'))))
 run('nonreal_refuse','7 SH F5 F3 . . APPS ENTER . .',INVALID,7,checks=((5,('need a finite real','需有限实数')),))
 run('empty_refuse','7 SH F5 F3 . ENTER APPS ENTER . .',MATRIX,7,checks=((4,('Need 1-24 item list','需1-24项列表')),(5,('Need list','需含')),))
 run('oversize_refuse','7 SH F5 F3 . ENTER APPS ENTER . .',LARGE,7,checks=((4,('Need 1-24 item list','需1-24项列表')),(5,('Need list','需含')),))
 run('stats_readonly','SH F5 F3 . F2 BS MATH F6',TWO,pairs=((3,4),(3,5),(3,6),(1,7)))
 d=volume(lang,bool(lang));d.files[PRIMARY]=snapshot(73,TWO)
 f=hook_run(elf,lang,False,'SH F5 F3 . RIGHT . LEFT . F6'.split(),d,True,True)
 assert f[4]['frame']==f[5]['frame'] and f[6]['frame']==f[7]['frame'] and f[3]['frame']==f[7]['frame']
 assert d.files[PRIMARY]==snapshot(73,TWO) and d.committed is None
 out['picker_partial']=dict(partial=[f[i]['pixels'] for i in (4,6)],full=[f[i]['pixels'] for i in (5,7)],instructions_partial=[f[i]['instructions'] for i in (4,6)],instructions_full=[f[i]['instructions'] for i in (5,7)])
 print('PASS picker_partial',out['picker_partial'],flush=True)
 # Shared original data editors still return to the newly placed matching tile.
 run('list_home','SH F5 F4 RIGHT RIGHT RIGHT F5 . F6',TWO,pairs=((5,8),))
 run('matrix_home','SH F5 F4 RIGHT RIGHT RIGHT RIGHT F5 . ON',MATRIX,pairs=((6,9),))
 run('measure_resume','SH F5 F4 RIGHT F5 1 ENTER 2 ENTER 3 F6 2',pairs=((9,11),))
 # Each title captured directly from the physical digit, with shifted Calc chords unchanged.
 for digit,head in [('1',('Units','单位')),('2',('Measurements','重复测量')),('3',('Solver','解题')),('6',('Engineering','工程工具')),('7',('Probability','概率')),('8',('Complex','复数')),('9',('Base-N','进制')),('0',('Constants','常数'))]:
  run('home_'+digit,'SH F5 '+digit,checks=((2,head),))
 f=run('guide_return','SH F5 F4 F4 LEFT F6',pairs=((2,5),),checks=((4,('Constants','常数')),))
 for desktop,lab,heads in [('5','1',('Units','单位')),('6','9',('Base-N','进制')),('7','3',('Solver','解题')),('8','7',('Probability','概率')),('9','8',('Complex','复数')),('0','SH VIEWS',('Key map','按键说明'))]:
  f=hook_run(elf,lang,desktop,['.'],volume(lang,bool(lang)),True)
  actual='\n'.join(t for _,_,t in f[-1]['text'])
  assert heads[lang] in actual,(desktop,actual)
  direct=hook_run(elf,lang,False,['SH','F5']+lab.split(),volume(lang,bool(lang)),True)
  assert f[-1]['frame']==direct[-1]['frame'],(desktop,lab)
  out['desktop_'+desktop]=dict(physical_desktop=desktop,lab_equiv=lab,frame_sha256=hashlib.sha256(f[-1]['frame']).hexdigest())
  print('PASS desktop shortcut',desktop,lab,flush=True)

 png(prefix.with_name(prefix.name+'-%d.png'%lang),images,2,2)
 png(prefix.with_name(prefix.name+'-focus-%d.png'%lang),focused,2,2)
 prefix.with_name(prefix.name+'-%d.json'%lang).write_text(json.dumps(dict(elf_sha256=hashlib.sha256(elf.read_bytes()).hexdigest(),language=lang,test_results=out),ensure_ascii=False,indent=2)+'\n')
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('prefix',type=Path);p.add_argument('--lang',type=int,required=True)
 a=p.parse_args();check(a.elf,a.prefix,a.lang)
