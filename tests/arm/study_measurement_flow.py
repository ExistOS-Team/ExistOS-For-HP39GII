"""Actual HP39gII-model user flows for linked Lab measurement and quantities.
Source list snapshots are constructed test fixtures, not observational data.
No physical LCD timing or battery behavior is inferred from this simulator.
"""
import argparse, ast, math
from pathlib import Path
from keypad import run, KEYS
from wrap_feedback import volume
from fatfs import PRIMARY, snapshot
from edition import png

KEYS.update(COMMA=48)
BASE='SH F5 2 '
MAN='1 ENTER 2 ENTER 3 ENTER 4 ENTER '
L1=b'L1\t[1,2,3,4]\nL2\t[1/2,3/2,5/2]\nL3\t[1,a]\n'
SAMPLE=math.sqrt(5/3); SE=SAMPLE/2; UC=math.hypot(SE,.5)

def fixtures(elf,lang,natural,keys,payload=None,history=None,direct=False):
    disk=volume(lang,natural)
    if payload is not None:disk.files[PRIMARY]=snapshot(7,payload)
    if history is not None:disk.files['/calc_history.txt']=snapshot(1,history)
    original=disk.files.get(PRIMARY)
    frames=[]
    def observe(c,key,fb):
        assert c.u.mem_read(c.sym['ui_language_zh'],1)[0]==lang
        if key is None:
            assert c.call(c.sym['config_get_calc_natural'])==int(natural)
        else:
            frames.append((key,bytes(c.u.mem_read(fb,128*127))))
    run(elf,disk,keys+' HOME',settings=True,desk=direct,observe=observe)
    assert original==disk.files.get(PRIMARY),(keys,'list changed')
    assert disk.committed is None,(keys,'unexpected variable save')
    return disk,frames

def read_last(disk):
    data=disk.files.get('/calc_history.txt',b'').decode().splitlines()
    assert len(data)>=2,data
    line=data[-1].split('\t');assert len(line)>=3,line
    return line[:3]

def near(text,value):
    return math.isclose(float(text.strip('()')),value,rel_tol=1e-10,abs_tol=1e-12)

def cases():
    # case name, key route, expected scalar or summary, existing list fixture,
    # optional prior result fixture; direct Lab entrance is independent.
    return [
      ('mean',BASE+MAN+'F5 F5 ENTER . .',2.5,None,None),
      ('sample',BASE+MAN+'F5 DOWN F5 ENTER . .',SAMPLE,None,None),
      ('se',BASE+MAN+'F5 DOWN DOWN F5 ENTER . .',SE,None,None),
      ('combined',BASE+MAN+'F3 0 DOT 5 F5 '+'DOWN '*4+'F5 ENTER . .',UC,None,None),
      ('explicit_zero',BASE+MAN+'F3 0 F5 '+'DOWN '*4+'F5 ENTER . .',SE,None,None),
      ('single_mean',BASE+'7 ENTER F5 F5 ENTER . .',7,None,None),
      ('single_sd_refused',BASE+'7 ENTER F5 DOWN F5 APPS 8 ENTER . .',8,None,None),
      ('missing_B_refused',BASE+MAN+'F5 '+'DOWN '*4+'F5 APPS 9 ENTER . .',9,None,None),
      ('summary',BASE+MAN+'F3 0 DOT 5 F5 F4 APPS SH RP ENTER . .',[4,2.5,SAMPLE,SE,.5,UC],None,None),
      ('missing_summary',BASE+MAN+'F5 F4 APPS SH RP ENTER . .',[4,2.5,SAMPLE,SE,None,None],None,None),
      ('one_summary',BASE+'7 ENTER F5 F4 APPS SH RP ENTER . .',[1,7,None,None,None,None],None,None),
      ('keep_session',BASE+'2 ENTER 4 ENTER F6 2 F5 F5 ENTER . .',3,None,None),
      ('delete_row',BASE+'1 ENTER 2 ENTER 3 ENTER UP F2 F5 F5 ENTER . .',1.5,None,None),
      ('list_mean',BASE+'F1 1 F5 . . F5 F5 ENTER . .',2.5,L1,None),
      ('list_fraction',BASE+'F1 2 F5 . . F5 F5 ENTER . .',1.5,L1,None),
      ('invalid_list_preserves',BASE+'2 ENTER 4 ENTER F3 0 DOT 5 F5 F6 F1 3 F5 . . F6 F5 '+'DOWN '*4+'F5 ENTER . .',math.hypot(1,.5),L1,None),
      ('absent_list_preserves',BASE+'2 ENTER 4 ENTER F1 9 F5 . . F6 F5 F5 ENTER . .',3,L1,None),
      ('replace_clears_B',BASE+'2 ENTER 4 ENTER F3 0 DOT 5 F5 F6 F1 1 F5 . . F5 F4 APPS SH RP ENTER . .',[4,2.5,SAMPLE,SE,None,None],L1,None),
      ('last_numeric_list','SH 5 1 COMMA 2 COMMA 3 COMMA 4 SH 6 ENTER . . '+BASE+'SH F4 F5 F5 ENTER . .',2.5,None,None),
      ('clipboard_numeric_list','SH 5 1 COMMA 2 COMMA 3 COMMA 4 SH 6 ENTER . . UP SH LP F6 '+BASE+'SH RP F5 F5 ENTER . .',2.5,None,None),
      ('c_to_kmh','SH F5 0 MATH F5 ENTER . .',299792458*3.6,None,None),
      ('gravity_to_g0','SH F5 0 DOWN MATH F5 ENTER . .',1,None,None),
      ('p0_to_atm','SH F5 0 '+'DOWN '*9+'MATH '+'RIGHT '*3+'F5 ENTER . .',1,None,None),
      ('from_quantity','SH F5 1 MATH MATH F5 ENTER . .',299792458*3.6,None,None),
      ('cancel_source','SH F5 1 MATH F6 F5 ENTER . .',1/.3048,None,None),
      ('unsupported_charge','SH F5 0 '+'DOWN '*4+'MATH F6 F6 7 ENTER . .',7,None,None),
      ('original_exact','SH F5 0 MATH F6 F5 ENTER . .','(299792458_(m/s))',None,None),
      ('data_to_existing_stats','SH F5 4 . NUM . SH LP APPS SH RP ENTER . .',2.5,L1,None)
    ]

def check(elf,out=None,capture_only=False):
    count=0;images=[]
    for lang,natural in ((0,False),(1,True)):
        for index,(name,keys,want,payload,history) in enumerate([] if capture_only else cases()):
            # Every other simple case enters directly from desktop Study Lab.
            direct=bool(index%2 and keys.startswith('SH F5 '))
            if direct: keys=keys[len('SH F5 '):]
            disk,_=fixtures(elf,lang,natural,keys,payload,history,direct)
            kind,expr,value=read_last(disk)
            if isinstance(want,list):
                parsed=ast.literal_eval(expr.replace('undef','None'))
                assert len(parsed)==len(want),(name,expr,want)
                for a,b in zip(parsed,want):
                    assert a is None if b is None else a is not None and math.isclose(a,b,rel_tol=1e-10),(name,expr,want)
            elif isinstance(want,str):
                assert kind=='E' and expr==want,(name,kind,expr,want)
            else:
                assert kind=='E' and near(expr,want) and near(value,want),(name,kind,expr,value,want)
            count+=1
            print('PASS',name,lang,'desktop' if direct else 'Calc Lab',expr,value,flush=True)
        if out:
            for name,route,payload in (
                ('stats_direct','SH F5 F3 .',L1),
                ('measure_entry',BASE+MAN+'.',None),
                ('source',BASE+'F1 2 .',None),
                ('measure_B',BASE+MAN+'F3 .',None),
                ('measure_result',BASE+MAN+'F3 0 DOT 5 F5 .',None),
                ('measure_missing',BASE+'7 ENTER F5 .',None),
                ('constant_to_unit','SH F5 0 MATH .',None),
                ('constant_unsupported','SH F5 0 '+'DOWN '*4+'MATH .',None),
                ('imported_data',BASE+'F1 1 F5 . . .',L1)):
                _,frames=fixtures(elf,lang,natural,route,payload)
                images.append(frames[-1][1]);print('CAPTURE',name,lang,flush=True)
    if out:png(out,images,2,3)
    print('PASS',count,'measurement and unit-constant workflows; read-only list snapshots')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path);p.add_argument('--out',type=Path);p.add_argument('--capture-only',action='store_true')
    a=p.parse_args();check(a.elf,a.out,a.capture_only)
