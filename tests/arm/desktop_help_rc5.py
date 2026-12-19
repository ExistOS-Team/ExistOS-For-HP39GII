#!/usr/bin/env python3
"""Apps Shift+Views uses the existing Calc keymap without entering Calc."""
from argparse import ArgumentParser
import json
from pathlib import Path
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R1
from desktop_panel import Desktop, Volume
from edition import png
from fd import CFG, KEYS, frames, session
from fatfs import FatFs


def cfg(lang):
    return json.dumps(dict(power_save="S",language=lang,calc_auto_solve=False)).encode()


def card(frame):
    # Strict interior of the shared CalcPickerCard; ignore launcher/Calc
    # titles, bars and paper behind the round-corner outline.
    return b"".join(frame[y*128+7:y*128+121] for y in range(16,109))


def intercept_launches(d):
    calls=[]
    for name in ("RunNativeCalc","RunStudyDesk","RunStudyTool","RunCalcSlots",
                 "RunSurfaceApp","RunNativePython","RunPythonApp"):
        if name not in d.sym:
            continue
        addr=d.sym[name]
        d.u.mem_write(addr & ~1, bytes.fromhex("00207047" if addr & 1 else "0000a0e31eff2fe1"))
        def hit(u,pc,sz,data):
            calls.append((data,u.reg_read(UC_ARM_REG_R1)))
        d.u.hook_add(UC_HOOK_CODE,hit,user_data=name,begin=addr&~1,end=addr&~1)
    return calls


def keymap_frames(elf, lang):
    first=len(frames)
    req,changes,_=session(elf,"SH 0 RIGHT RIGHT F6",FatFs({CFG:cfg(lang)}))
    assert not req and not changes
    f=frames[first:]
    return [f[i] for i in (1,2,3)]


def check(elf, old=None, out=None):
    shots=[]
    for lang in (0,1):
        d=Desktop(elf,Volume(files={CFG:cfg(lang)}))
        launched=intercept_launches(d)
        d.verify("F5")
        d.verify("F1")
        # Nondefault Python tile and remembered prior Settings tab.
        home=d.verify("RIGHT DOWN")
        assert d.num("home_sel")==4 and d.num("lastDesktopPage")==4
        hsym=d.sym["_ZL17desktop_help_page"]
        changed=lambda: int.from_bytes(d.u.mem_read(hsym,1),"little",signed=True)
        p0=d.verify("SH VIEWS")
        assert changed()==0 and d.num("curPage")==0 and d.num("home_sel")==4
        p1=d.verify("F2")
        p2=d.verify("RIGHT")
        assert changed()==2 and len({p0,p1,p2})==3
        assert [card(x) for x in (p0,p1,p2)] == [card(x) for x in keymap_frames(elf,lang)]
        assert d.verify("LEFT")==p1 and d.verify("F1")==p0
        assert d.verify("1 2 3 0")==p0 and not launched
        assert d.verify("F6")==home and changed()==-1
        for exit_key in ("ON","ENTER","HOME","APPS","SH VIEWS"):
            assert d.verify("SH VIEWS")==p0
            assert d.verify(exit_key)==home and changed()==-1, (lang,exit_key)
            assert d.num("home_sel")==4 and d.num("lastDesktopPage")==4
        assert not launched, launched
        # Outside Help, Views and Shift+0 keep the existing desktop meaning.
        d.verify("VIEWS"); assert d.num("curPage")==4
        assert d.verify("VIEWS")==home
        d.verify("VIEWS")
        assert d.verify("SH VIEWS")==home and changed()==-1
        d.verify("SH 0"); assert d.num("curPage")==1
        d.verify("F1")
        d.verify("0"); assert launched==[("RunStudyTool",KEYS["0"])],launched
        if old:
            o=Desktop(old,Volume(files={CFG:cfg(lang)}))
            o.verify("F5 F1")
            o.verify("RIGHT DOWN")
            o.verify("SH VIEWS")
            assert o.num("curPage")==4, (lang,o.num("curPage"))
        shots.extend([home,p0,p1,p2])
    if out:
        out.parent.mkdir(parents=True,exist_ok=True)
        png(out,shots,1,4)
    print("PASS EN/ZH Apps Help: shared Calc pixels, three pages, same focus/page, no app launch, old desktop routes")


if __name__=="__main__":
    p=ArgumentParser(description=__doc__)
    p.add_argument("elf",type=Path)
    p.add_argument("--old-elf",type=Path)
    p.add_argument("--out",type=Path)
    a=p.parse_args()
    check(a.elf,a.old_elf,a.out)
