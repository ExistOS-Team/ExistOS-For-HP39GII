"""Linked ARM data-source/replace modal wording and actual LCD atlas."""
from lab_live_plot import *
if __name__=='__main__':
    ap=argparse.ArgumentParser();ap.add_argument('elf',type=Path);ap.add_argument('out',type=Path)
    a=ap.parse_args();records={}
    for lang in (0,1):
        r,p=lists(a.elf,lang);t=r['text']
        label=('Snapshot; ENTER: current lists','快照，ENTER 读取当前列表')[lang]
        fit=('PLOT graph  NUM test  ENTER use','PLOT 叠图；NUM 检验；ENTER 取值')[lang]
        prompt=('Plot layer only; lists kept','仅更换图层数据，保留列表')[lang]
        assert label in t['snapshot-layer'],t['snapshot-layer']
        assert fit in t['source'],t['source']
        for k in ('replace_prompt','again'):assert prompt in t[k],t[k]
        png(a.out.with_name(a.out.stem+f'-{lang}.png'),[p[k] for k in ('snapshot-layer','source','replace_prompt','cancel','again','live')],2,3)
        records[str(lang)]={k:t[k] for k in ('snapshot-layer','source','replace_prompt','cancel','again')}
        print('PASS source/fit/modal text and snapshot preservation',lang,flush=True)
    a.out.write_text(json.dumps({'elf':hashlib.sha256(a.elf.read_bytes()).hexdigest(),'results':records},ensure_ascii=False,indent=2))
