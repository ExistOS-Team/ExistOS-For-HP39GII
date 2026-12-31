#!/usr/bin/env python3
"""Workflow R2: hardware-key Systems Bode journeys and native 4bpp LCD.

Unicorn executes linked ARM code. LCD counts are dirty callback payload, not
panel time. No real user disk, battery, physical LCD, or NAND timing is used.
"""
import argparse
import ast
import cmath
import hashlib
import json
import math
from pathlib import Path

from PIL import Image
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_SP
from keypad import run, ENGINE, TEXT, word
from system_analysis_flow import cases as prior_analysis_cases, has_close, history, numeric
from wrap_feedback import volume

MODEL = "1 1 6 DOWN LEFT 3 LEFT 3 LEFT 1"  # H=16/(1+s)^3, from desktop APPS 7
MOVE = "UP UP RIGHT RIGHT"
OLD = f"F3 {MOVE} F2 {MOVE} F3 7"
NEW = f"F5 9 {MOVE} F3"
AT = "SH F4"
W = .01 * 10000**(14 / 60)

def power(z):
    return 20 * math.log10(abs(z)), math.degrees(cmath.phase(z))

def near(value, expect, *, exact=False):
    assert math.isclose(float(value), expect, rel_tol=2e-10 if exact else 2e-6,
                        abs_tol=2e-11 if exact else 7e-7), (value, expect)

def sha(b):
    return hashlib.sha256(b).hexdigest()

def capture(elf, lang, keys, *, start="7", count=False, save=(), folder=None):
    names = keys.split()
    seq = ["." if k == "REDRAW" else k for k in names]
    ticks = []
    draws, malloc = [], []
    steps = payload = 0
    panel = bytearray(128 * 127)
    def obs(c, key, fb):
        nonlocal steps, payload
        u = c.u
        if key is None:
            def lcd(uc, *args):
                nonlocal payload
                buf, x0, y0, x1 = (uc.reg_read(UC_ARM_REG_R0+i) for i in range(4))
                y1 = c.read32(uc.reg_read(UC_ARM_REG_SP))
                assert buf == fb and 0 <= x0 <= x1 < 256 and 0 <= y0 <= y1 < 127
                payload += (x1//2-x0//2+1) * (y1-y0+1)
                src = uc.mem_read(fb, len(panel))
                for y in range(y0, y1+1):
                    a, b = y*128+(x0>>1), y*128+(x1>>1)+1
                    if x0&1:
                        panel[a]=(panel[a]&240)|(src[a]&15); a+=1
                    if not x1&1:
                        b-=1; panel[b]=(panel[b]&15)|(src[b]&240)
                    panel[a:b]=src[a:b]
            callback = ENGINE+0x7f00
            u.mem_write(callback, bytes.fromhex("1eff2fe1"))
            u.mem_write(TEXT+56, word(callback))
            u.hook_add(UC_HOOK_CODE, lcd, begin=callback, end=callback)
            if count:
                def insn(*args):
                    nonlocal steps
                    steps += 1
                u.hook_add(UC_HOOK_CODE, insn)
            def allocation(uc, *args):
                malloc.append(uc.reg_read(UC_ARM_REG_R0))
            pc = c.sym["malloc"] & ~1
            u.hook_add(UC_HOOK_CODE, allocation, begin=pc, end=pc)
            for sym, offset in (("_ZN10UI_Display17draw_text_clippedEiiihhsPKc", 12),
                                ("_ZN10UI_Display18draw_text_centeredEiiihhsPKc", 12),
                                ("_ZN10UI_Display13draw_text_rawEiihhsPKc",8)):
                pc = c.sym[sym] & ~1
                def text(uc, *args, off=offset):
                    ptr = c.read32(uc.reg_read(UC_ARM_REG_SP)+off)
                    if ptr and (off!=8 or (uc.reg_read(UC_ARM_REG_R1)==6 and uc.reg_read(UC_ARM_REG_R2) in (97,99))):
                        t = bytes(uc.mem_read(ptr, 100)).split(b"\0")[0].decode("utf-8", "replace")
                        draws.append((uc.reg_read(UC_ARM_REG_R1), uc.reg_read(UC_ARM_REG_R2),
                                      t.lstrip("\x1f")))
                u.hook_add(UC_HOOK_CODE, text, begin=pc, end=pc)
            return
        i = len(ticks)
        assert i < len(names) and key == seq[i], (key, seq[i])
        assert panel == u.mem_read(fb, len(panel)), (i, key, "incomplete LCD commit")
        ticks.append(dict(key=names[i], instructions=steps, lcd_bytes=payload,
                          frame=bytes(panel), text=draws.copy(), malloc=malloc.copy()))
        for n, label in save:
            if n == i and folder:
                b = bytes(panel)
                (folder/(label+".4bpp")).write_bytes(b)
                andy = bytes(x for k in b for x in ((k>>4)*17, (k&15)*17))
                Image.frombytes("L", (256, 127), andy).resize((768, 381), Image.Resampling.NEAREST).save(
                    folder/(label+".png"))
        if i+1 < len(names) and names[i+1] == "REDRAW":
            u.mem_write(c.sym["UIForceRefresh"], b"\1")
        draws.clear(); malloc.clear()
        steps = payload = 0
    disk = volume(lang, False)
    run(elf, disk, " ".join(seq)+" HOME", settings=True, desk=start, observe=obs)
    assert len(ticks) == len(names)
    return ticks, disk

def texts(tick):
    return [t for _,_,t in tick["text"]]

def at_y(tick, y):
    return [t for _, yy, t in tick["text"] if yy == y]

def get(tick, label):
    t = texts(tick)
    return t[t.index(label)+1]

def same_panel(a,b):
    assert a["frame"][14*128:] == b["frame"][14*128:], (a["key"], b["key"])

def margin_rows(tick):
    t = texts(tick)
    return [(label,t[i+1],t[i+2]) for i,label in enumerate(t) if label in ("PM", "GM")]

def model_summary(ticks, n):
    part = ticks[n:]
    return {"keys": sum(t["key"] not in (".","REDRAW") for t in part),
            "instructions": sum(t["instructions"] for t in part),
            "lcd_bytes": sum(t["lcd_bytes"] for t in part),
            "ticks": [{**t,"frame":sha(t["frame"])} for t in part]}

def new_pair_numbers(tick, value, w=W):
    vals = at_y(tick,92)
    assert vals[:1] == ["w"] and "dB" in vals and "deg" in vals, vals
    near(vals[1],w)
    # Measure fields in x order. Both labels are emitted before the values.
    ordinates = {x:t for x,y,t in tick["text"] if y==92}
    near(ordinates[110],value[0]); near(ordinates[190],value[1])

def principal(elf, old, lang, out):
    n = len(MODEL.split())
    first, _ = capture(old,lang,f"{MODEL} {OLD}",count=True,
                       save=((n+4,"r1-gain"),(n+9,"r1-phase"),(n+11,"r1-margins")),folder=out)
    db,phi = power(16/(1+1j*W)**3)
    near(get(first[n+4],"w"),W);near(get(first[n+4],"dB"),db)
    near(get(first[n+9],"w"),W);near(get(first[n+9],"deg"),phi)
    assert get(first[n+5],"w") == "0.01", "R1 F2 phase entry did not reset to first sample"
    second, _ = capture(elf,lang,f"{MODEL} {NEW} F6 F2 PLOT F1 PLOT LEFT REDRAW RIGHT REDRAW",
                        count=True,save=((n+5,"r2-pair"),(n+6,"r2-margins"),
                                         (n+7,"r2-pair-return"),(n+8,"r2-full-phase")),folder=out)
    new_pair_numbers(second[n+5],(db,phi))
    assert len(second[n+5]["malloc"])==0
    m = at_y(second[n+1],102)
    assert "PM deg" in m and "GM dB" in m, m
    wc = math.sqrt(16**(2/3)-1)
    pm,gm = 180-3*math.degrees(math.atan(wc)),-20*math.log10(2)
    near(get(second[n+1],"PM deg"),pm);near(get(second[n+1],"GM dB"),gm)
    for frame in (first[n+11],second[n+6]):
        ms = margin_rows(frame)
        assert len(ms)==2 and (ms[0][0],ms[1][0])==("PM","GM"),ms
        for (_,f,v),(wf,mv) in zip(ms,((wc,pm),(math.sqrt(3),gm))):
            near(f,wf);near(v,mv)
    same_panel(second[n+5],second[n+7]) # Menu/details return to same paired reading.
    near(get(second[n+8],"w"),W);near(get(second[n+8],"deg"),phi)
    same_panel(first[n+9],second[n+8])
    new_pair_numbers(second[n+9],(db,phi))
    near(get(second[n+10],"w"),W);near(get(second[n+10],"dB"),db)
    new_pair_numbers(second[n+11],(db,phi))
    for i,t in enumerate(second):
        if t["key"]=="REDRAW":
            assert t["lcd_bytes"]>=16256 and second[i-1]["lcd_bytes"]<2500
            same_panel(t,second[i-1])
    # No heap increase to carry both series; compare actual allocation requests
    # through the same editable model entrance (not sizeof on a desktop ABI).
    assert [t["malloc"] for t in first[:n]]==[t["malloc"] for t in second[:n]]
    a,b = model_summary(first,n),model_summary(second[:n+7],n)
    assert a["keys"]==12 and b["keys"]==7
    return {"r1":a,"r2":b,"r2_cached_detail_instructions":second[n+6]["instructions"],
            "r1_margin_open_instructions":first[n+11]["instructions"],
            "r2_return_instructions":second[n+7]["instructions"],
            "r2_cursor_lcd_bytes":[second[n+i]["lcd_bytes"] for i in range(2,6)],
            "model_entry_malloc":[t["malloc"] for t in second[:n]]}

def edge_cases(elf,lang,out):
    cases={}
    t,d=capture(elf,lang,f"{MODEL} F5 9 {AT} 1 DOT 2 F5 ENTER . .")
    expect = power(16/(1+1.2j)**3)
    h=history(d)
    value=ast.literal_eval(h[-1][1])
    assert len(value)==2
    near(value[0],expect[0],exact=True);near(value[1],expect[1],exact=True)
    cases["typed_1.2_rad_s_handoff"]=value
    # Two gain crossings, not one stability verdict. Analytic positive
    # w^2 roots of (1-w^2)^2+(.2*w)^2=.5^2.
    seq="1 DOT 5 DOWN LEFT DOT 2 LEFT 1 F5 9 F3"
    t,_=capture(elf,lang,seq,save=((len(seq.split())-2,"r2-two-crossings"),),folder=out)
    assert ("2处交越" if lang else "2 crossings") in texts(t[-2]),texts(t[-2])
    got=margin_rows(t[-1])
    assert [a for a,_,_ in got]==["PM","PM"],got
    discriminant=1.96**2-3
    for (_,f,m),x in zip(got,((1.96-math.sqrt(discriminant))/2,
                               (1.96+math.sqrt(discriminant))/2)):
        w=math.sqrt(x);near(f,w)
        near(m,180+math.degrees(cmath.phase(.5/(1-x+.2j*w))))
    cases["two_gain_crossings"]=got
    t,_=capture(elf,lang,"1 LEFT 1 F5 9 F3")
    assert ("连续" if lang else "Continuum") in texts(t[-2]),texts(t[-2])
    assert any("非唯一" in x if lang else "not unique" in x for x in texts(t[-1]))
    cases["unity_continuum"]=True
    t,_=capture(elf,lang,"1 2 DOWN LEFT 0 LEFT 1 F5 9 "+"UP "*5+"REDRAW F3")
    assert ("断点" if lang else "Gaps") in texts(t[-8]),texts(t[-8])
    assert at_y(t[-3],92).count("--")==2 and "?" in at_y(t[-8],102)
    same_panel(t[-3],t[-2])
    # Near a gap also test a marker at the lower phase edge, where
    # the Chinese gap label and the moving marker are physically closest.
    t,_=capture(elf,lang,"1 2 LEFT DOT 0 0 1 DOWN 0 LEFT 1 F5 9 "+"UP "*5+
                "REDRAW RIGHT REDRAW RIGHT REDRAW LEFT REDRAW LEFT REDRAW")
    for i,f in enumerate(t):
        if f["key"]=="REDRAW":same_panel(t[i-1],f)
    cases["imaginary_axis_pole_no_sample"]=True
    # N=s^2+1, D=s^2+2s+1: exact notch. The rounded log-grid
    # midpoint must not be sent as a fake ~-300 dB measurement. The
    # full-volume companion replays the CSV export and verifies its bytes.
    prefix="1 LEFT LEFT 1 DOWN 1 RIGHT 2 F5 9 "+"UP "*5
    t,d=capture(elf,lang,prefix+"REDRAW SH F4 1 F5",
                save=((len(prefix.split())-1,"r2-notch"),),folder=out)
    assert at_y(t[len(prefix.split())-1],92).count("--")==2
    assert ("断点" if lang else "Gaps") in texts(t[len(prefix.split())-6])
    assert at_y(t[len(prefix.split())-6],102)
    same_panel(t[len(prefix.split())-1],t[len(prefix.split())])
    assert at_y(t[-2],59)==["--"] and at_y(t[-2],78)==["--"],texts(t[-2])
    assert not history(d),history(d)
    cases["notch_plot_and_query_agree"]=True
    t,_=capture(elf,lang,"1 F5 8 2 F5 PLOT")
    assert ("开环波特图" if lang else "Loop Bode") in texts(t[-1])
    new_pair_numbers(t[-1],power(2/(1+.01j)),.01)
    near(get(t[-1],"PM deg"),120)
    cases["tuned_loop_gain_and_pm"]=True
    t,_=capture(elf,lang,"VIEWS 1 F5 PLOT F6")
    assert ("波特双图" if lang else "Bode pair") in texts(t[-2]),texts(t[-2])
    assert any("RC" in x for x in texts(t[-1])) and not at_y(t[-1],92)
    cases["linked_rc_source_return"]=True
    return cases

def native_compat(elf,lang):
    # The historical tests assumed the removed pre-v5 Calc→Lab picker.
    # Run the same established numerical checks through the real APPS 7
    # route; keep their original independent numbers and tolerances.
    verified=[]
    for title,old,expected in prior_analysis_cases():
        owner,keys=old.split(' ',1)
        assert owner=="6"
        for former,modern in (
            ("3 MATH ","VIEWS 1 F5 "),("3 F2 MATH ","VIEWS 1 F1 F5 "),
            ("4 MATH ","4 F5 "),("4 F2 MATH ","4 F2 F5 "),
        ):
            if keys.startswith(former):
                keys=modern+keys[len(former):];break
        _,d=capture(elf,lang,keys+" ENTER . .")
        h=history(d)
        assert h and has_close(numeric(h[-1][1]),expected),(lang,title,h,expected)
        verified.append(title)
    return verified

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("baseline",type=Path)
    ap.add_argument("candidate",type=Path)
    ap.add_argument("out",type=Path)
    ap.add_argument("--lang",choices=("en","zh","both"),default="both")
    ap.add_argument("--control-compat",action="store_true")
    a=ap.parse_args()
    a.out.mkdir(parents=True,exist_ok=True)
    results={"r1_elf":sha(a.baseline.read_bytes()),"candidate_elf":sha(a.candidate.read_bytes()),
             "measure":"ARM System UI model instructions / LCD callback bytes; no pager or physical device"}
    for lang in (0,1) if a.lang=="both" else (a.lang=="zh",):
        id=("zh" if lang else "en")
        folder=a.out/id;folder.mkdir(exist_ok=True)
        results[id]={"fixed_journey":principal(a.candidate,a.baseline,int(lang),folder),
                     "edge_cases":edge_cases(a.candidate,int(lang),folder)}
        if a.control_compat:
            ref=native_compat(a.baseline,int(lang))
            new=native_compat(a.candidate,int(lang))
            assert ref==new
            results[id]["historical_numerics_both_via_native_APPS_7"]=new
        (a.out/"summary.json").write_text(json.dumps(results,ensure_ascii=False,indent=2)+"\n")
        j=results[id]["fixed_journey"]
        print(id, "matched R1/R2 route:",
              [(j[k]["keys"],j[k]["instructions"],j[k]["lcd_bytes"]) for k in ("r1","r2")],
              results[id]["edge_cases"],flush=True)

if __name__=="__main__": main()
