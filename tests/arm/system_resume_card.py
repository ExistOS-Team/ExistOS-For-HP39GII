#!/usr/bin/env python3
"""Verify actual task card's resume prompt enters previous K, not default."""
from pathlib import Path
import argparse,json,hashlib
from studio_workflow_audit import hook_run
from wrap_feedback import volume
from edition import png
p=argparse.ArgumentParser()
p.add_argument('elf',type=Path);p.add_argument('out',type=Path)
a=p.parse_args();a.out.mkdir(parents=True,exist_ok=True)
for lang in (0,1):
    seq='SH F5 F2 F5 F3 2 F3 SH F4 1 F5 ENTER . . SH F5 F2'
    f=hook_run(a.elf,lang,False,seq.split(),volume(lang,bool(lang)),False)
    card=[t for _,_,t in f[-2]['text']]
    tune=[t for _,_,t in f[-1]['text']]
    assert any(('Resume model' in t or '继续上次模型' in t) for t in card),card
    assert ('2' in tune and any(('Unit negative feedback' in t or '单位负反馈' in t) for t in tune)),tune
    png(a.out/f'card-resume-{lang}.png',[f[-2]['frame'],f[-1]['frame']],2,2)
    (a.out/f'card-resume-{lang}.json').write_text(json.dumps(dict(elf_sha=hashlib.sha256(a.elf.read_bytes()).hexdigest(),route=seq,card=card,tune=tune),ensure_ascii=False,indent=2))
    print('PASS resumed card to actual K',lang,flush=True)
