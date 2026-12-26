"""Real linked ARM mixed-layer preservation while editing linked XY data."""
from lab_live_plot import *
def mixed(elf,lang):
    groups=[('mixed','X X2 PLOT . . VIEWS F2 DOWN F2 DOWN F2 F5 . .'),
        ('input','APPS ON SH F5 F1 '+ENTER+' PLOT . .'),
        ('hidden-before','VIEWS UP UP UP F2 F5 . .'),
        ('visible-update','VIEWS F2 ENTER UP UP RIGHT 6 ENTER PLOT . .'),
        ('hidden-after','VIEWS F2 F5 . .'),
        ('restored','VIEWS F2 F5 . .')]
    r,p=capture(elf,lang,groups)
    s=r['pairs'];v=r['views']
    assert s['input']['points']==POINTS and s['visible-update']['points']==CHANGED
    assert not s['hidden-before']['enabled'] and not s['hidden-after']['enabled']
    assert v['input']==v['visible-update']==v['restored']
    assert p['hidden-before']==p['hidden-after'], 'existing mixed layer plot changed during XY round trip'
    assert p['visible-update']==p['restored'], 'visibility toggle did not restore updated composite'
    return r,p
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('out',type=Path);a=p.parse_args()
    rec={}
    for l in (0,1):
        r,p=mixed(a.elf,l);rec[str(l)]=r
        png(a.out.with_name(a.out.stem+f'-{l}.png'),list(p.values()),2,3)
        print('PASS mixed source round trip',l,r['keys'],flush=True)
    a.out.write_text(json.dumps({'elf':hashlib.sha256(a.elf.read_bytes()).hexdigest(),'results':rec},ensure_ascii=False,indent=2))
