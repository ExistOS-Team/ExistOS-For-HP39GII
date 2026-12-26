"""Numeric range vs missing-data warning in actual live XY graph.
Run --old-label only against prior gold to validate the numeric route; ship
must differentiate the reasons visibly. No source or disk mutation."""
from lab_live_plot import *
from keypad import KEYS
KEYS.update(POW=49)
def check(elf,lang,old=False):
    groups=[('input',START+' '+ENTER+' PLOT . .'),
        ('range','VIEWS UP ENTER UP UP UP UP NEG 1 POW 3 0 8 ENTER DOWN DOWN DOWN LEFT 1 POW 3 0 8 ENTER PLOT . .'),
        ('range-layer','VIEWS'),
        ('repair','ENTER LEFT 3 ENTER UP UP UP LEFT 0 ENTER PLOT . .'),
        ('missing','VIEWS ENTER DOWN DOWN DOWN DOWN 9 ENTER PLOT . .'),
        ('missing-layer','VIEWS'),('return-graph','F5 . .')]
    # Stop on the layer panel: HOME followed by explicit unsaved data exit.
    r,p=capture(elf,lang,groups)
    s=r['pairs'];t=r['text']
    assert s['range']['source']==254 and s['range']['n']==0 and not s['range']['has']
    assert s['repair']['points']==POINTS,s['repair']
    assert s['missing']['source']==254 and s['missing']['n']==0 and not s['missing']['has']
    if not old:
        range_label='XY 超出绘图范围' if lang else 'XY plot range invalid'
        missing_label='XY 不完整' if lang else 'XY incomplete'
        # In Chinese the compiler's direct mixed glyph toast renderer can
        # bypass the three text hooks, although the pixels are submitted.
        # Keep exact text assertions on the persistent layer manager in
        # both languages, and English on both graph toast and manager.
        # Chinese graph toast: require both different visible raster bands,
        # identical graph region and manually inspect the saved images.
        for name in (('range-layer',) if lang else ('range','range-layer')):
            assert range_label in t[name],(name,t[name])
            assert not any(missing_label in v for v in t[name]),(name,t[name])
        for name in (('missing-layer',) if lang else ('missing','missing-layer')):
            assert any(missing_label in v for v in t[name]),(name,t[name])
            assert range_label not in t[name],(name,t[name])
        assert p['range'][18*128:32*128]!=p['missing'][18*128:32*128]
        assert p['range'][32*128:98*128]==p['missing'][32*128:98*128]
    return r,p
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('out',type=Path);p.add_argument('--old-label',action='store_true');a=p.parse_args()
    rec={}
    for l in (0,1):
        r,p=check(a.elf,l,a.old_label);rec[str(l)]=r
        png(a.out.with_name(a.out.stem+f'-{l}.png'),[p[k] for k in ('input','range','range-layer','repair','missing','missing-layer')],2,3)
        print('PASS range/missing',l,r['keys'],flush=True)
    a.out.write_text(json.dumps({'elf':hashlib.sha256(a.elf.read_bytes()).hexdigest(),'results':rec},ensure_ascii=False,indent=2))
