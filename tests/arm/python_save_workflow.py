#!/usr/bin/env python3
"""Real Python/Files key dispatch, explicit save, actual VM, two disk models.

Run on the project workstation with its Unicorn and dosfstools installed:
 /usr/bin/python3 -B work/tests/arm/python_save_workflow.py SYS.elf OUT \
     --rom LINKED_LOADER.elf --baseline SEALED_R1_SYS.elf
Never mounts a device. --rom runs the linked ARM FAT/Loader path on RAM NAND.
"""
from __future__ import annotations

import argparse
from collections import Counter
import json
import os
from pathlib import Path
import struct
import sys

repo = Path(__file__).resolve().parents[4]
r1 = Path(os.environ.get("HP39_WORKFLOW_R1", repo / "ExistOS-v5.0-Workflow-R1"))
sys.path.insert(0, str(r1 / "qa-workflow"))
from workflow_harness import Record, WorkflowVolume, arm, digest, machine
_calc_owner=arm.FullMachine.__init__.__globals__
_old_calc=_calc_owner["Calc"]
from real_fat import native_machine as _native_machine, linked
_calc_owner["Calc"]=_old_calc


def native_machine(*args,**kwargs):
    saved=_calc_owner["Calc"]
    _calc_owner["Calc"]=linked.MountedCalc
    try:
        return _native_machine(*args,**kwargs)
    finally:
        _calc_owner["Calc"]=saved
from files_reader_workflow import mount_state
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import (
    UC_ARM_REG_LR as LR, UC_ARM_REG_PC as PC, UC_ARM_REG_R0 as R0, UC_ARM_REG_R1 as R1,
    UC_ARM_REG_R3 as R3, UC_ARM_REG_SP as SP,
)

SAMPLE = "/Lab/Run.py"
SOURCE = b"print(3)\r\n"
ORIGINAL = {SAMPLE: SOURCE, "/note.txt": b"test fixture\n"}
DEFAULT = "/draft.py"
TEMP = "/draft.py.tmp"
ENTRY = "APPS 2 SYMB"
EXPR1 = "F4 1 3 7"
EXPR2 = "F4 1 4 2"
CHOOSE = "SH F5"


def select(lang, english, chinese):
    return chinese if lang else english


def text_save(lang):
    return select(lang, "Save copy", "另存程序")


def text_done(lang):
    return select(lang, "Saved. See .py in Files.", "已另存，可在文件中查看")


def text_editor(lang):
    return select(lang, "RAM draft", "内存草稿")


class Worker:
    """Run real MicroPython worker on its linked 28 KiB shared ARM stack."""
    def __init__(self, m):
        self.m = m
        self.starts = 0
        self.peak = []
        self.pending = []
        addr = m.sym["xTaskCreateStatic"] & ~1

        def capture(u, *_):
            taskname = arm.r9.cstr(u, u.reg_read(R1))
            if taskname == "Python":
                self.pending.append((m.sym["_ZN5pyapp3Job6workerEPv"],u.reg_read(R3)))
                self.starts += 1
                m.stop_reason = "python"
                u.emu_stop()
        m.u.hook_add(UC_HOOK_CODE, capture, begin=addr, end=addr)
        m.u.ctl_flush_tb()

    def run(self):
        m = self.m
        arm.send(m, "F5")
        assert len(self.pending) == 1
        code, arg = self.pending.pop()
        u = m.u
        ui = u.context_save()
        u.mem_write(m.cas_stack, b"\xa5" * 28672)
        u.reg_write(SP, m.cas_stack+28672)
        u.reg_write(R0, arg)
        m.c.run(code, m.sym["vTaskSuspend"] & ~1)
        peak = len(bytes(u.mem_read(m.cas_stack, 28672)).lstrip(b"\xa5"))
        assert 0 < peak < 28672
        self.peak.append(peak)
        u.context_restore(ui)
        u.reg_write(R0, 7)
        arm.send(m, ".")
        return m.screen_texts()


def sealed_old(elf, lang, out):
    """Old editor can run but only serializes one private session draft."""
    m = machine(elf, lang, ORIGINAL)
    rec = Record(m, out, counter=False)
    rec.step("01-r1-real-draft", ENTRY+" "+EXPR1, match="print(37)")
    rec.step("02-r1-shift-f5-still-run-label", "SH", match=select(lang,"Run","运行"))
    assert not [e for e in m.volume.events if e[0] == "f_write"]
    arm.send(m,"SH")  # clear the Shift used for the prior label check
    data = arm.shutdown(m)
    assert {p:v for p,v in data.items() if p.lower().endswith(".py")} == {SAMPLE: SOURCE}
    cold = machine(elf, lang, data, previous=m.volume)
    c = Record(cold, out, counter=False)
    c.step("03-r1-private-draft-restored", "APPS 2", match="print(37)")
    return {**rec.rows, **c.rows}


def good_pair(elf, lang, out):
    """Two saves from one editor, built-in catalog selection and Files later."""
    m = machine(elf, lang, ORIGINAL)
    worker = Worker(m)
    r = Record(m, out)
    r.step("01-first-draft", ENTRY+" "+EXPR1, match="print(37)")
    r.step("02-shift-explicit-action", "SH", match=select(lang,"Save","另存"))
    # Hold both confirm keys across the frame; neither a queued event nor
    # held key can publish file bytes or initiate MicroPython.
    before = list(m.volume.events)
    m.held_keys |= {arm.KEYS["F5"], arm.KEYS["ENTER"]}
    m.events += [0x10000 | arm.KEYS[k] for k in ("F5", "ENTER", "F5")]
    m.step_tick(".")
    r.step("03-no-queued-confirm", match="/draft.py")
    r.step("04-no-held-confirm", "F5 ENTER", match=text_save(lang))
    assert m.volume.events == before and not worker.starts
    m.held_keys.clear()
    m.events += [arm.KEYS[k] for k in ("F5","ENTER")]
    m.step_tick(".")
    r.step("05-one-fresh-save", "F5", match=text_done(lang))
    d = m.volume
    writes_1 = d.events[len(before):]
    assert d.files[DEFAULT] == b"print(37)" and TEMP not in d.files
    assert [(e[1],e[2]) for e in writes_1 if e[0]=="f_open" and e[2]&2] == [(TEMP,6)]
    assert len([e for e in writes_1 if e[0]=="f_rename"]) == 1
    assert not worker.starts
    r.step("06-library-new-file-selected", "F6", match="draft.py")
    r.step("07-preview-not-autorun", "ENTER", match="print(37)")
    assert not worker.starts
    r.step("08-second-draft", "F6 SYMB "+EXPR2, match="print(42)")
    r.step("09-change-name-not-second-slot", CHOOSE+" 2", match="/draft2.py")
    r.step("10-confirm-enter", "ENTER", match=text_done(lang))
    assert d.files["/draft2.py"] == b"print(42)" and d.files[DEFAULT] == b"print(37)"
    assert all(d.files[p]==b for p,b in ORIGINAL.items())
    assert not worker.starts
    assert not d.handles and not d.dirs
    fs = arm.shutdown(m)
    if any(p.startswith("/session") for p in fs):
        tag=arm.tags(fs).get(4)
        assert not tag or not tag[0]&1, "clean exported draft is not resaved as unsaved"
    cold = machine(elf, lang, fs, previous=m.volume)
    rw = Worker(cold)
    c = Record(cold, out)
    c.step("11-cold-files-choose", "APPS F2 2 F5", match="print(37)")
    labs = rw.run()
    assert "37" in labs, labs
    c.step("12-first-real-worker-result", match="37")
    c.step("13-cold-second-preview", "F6 F6 3 F5", match="print(42)")
    labs = rw.run()
    assert "42" in labs, labs
    c.step("14-second-real-worker-result", match="42")
    assert rw.starts == 2 and all(cold.volume.files[p]==b for p,b in ORIGINAL.items())
    assert not cold.volume.handles and not cold.volume.dirs
    return dict(stages={**r.rows, **c.rows}, source_files_unchanged=True,
        saved_scripts={p:digest(fs[p]) for p in (DEFAULT,"/draft2.py")},
        non_run_publish_count=2, cold_worker_stack_bytes=rw.peak)


class FaultDisk(WorkflowVolume):
    fail = None
    def call(self,u,address,size,data):
        op = self.functions[address]
        x = u.reg_read(R0)
        y = u.reg_read(R1)
        fail = self.fail
        if fail == "open-memory" and op == "f_open" and arm.r9.cstr(u,y) == TEMP:
            self.events.append((op,TEMP,"out of memory"))
            u.reg_write(R0,17)  # FR_NOT_ENOUGH_CORE
            return
        if fail == "corrupt-bytes" and op == "f_read" and self.handles[x][0] == TEMP:
            super().call(u,address,size,data)
            u.mem_write(y,b"z")  # Successful FatFs read, wrong stored byte.
            return
        if fail == "late-collision" and op == "f_rename" and arm.r9.cstr(u,x) == TEMP:
            self.files[DEFAULT] = b"injected concurrent file"
        if fail == "uncertain-rename" and op == "f_rename" and arm.r9.cstr(u,x) == TEMP:
            # Names may cross-link on a FAT rename interrupted after
            # registering a destination and before removing the source.
            self.files[DEFAULT] = self.files[TEMP]
            self.events.append((op,TEMP,DEFAULT,"uncertain"))
            u.reg_write(R0,1)
            return
        if fail == "detach-after-open" and op == "f_open" and arm.r9.cstr(u,y) == TEMP:
            super().call(u,address,size,data)
            u.mem_write(self.calc.sym["UIMediaResumeEpoch"],struct.pack("<I",99))
            return
        super().call(u,address,size,data)


def fault_machine(elf,lang,files):
    old = arm.Volume
    arm.Volume = FaultDisk
    try:
        return arm.boot(elf,lang,files)
    finally:
        arm.Volume = old


def faults(elf,lang,out):
    checks = {}
    x = select
    for case, labels in (
        ("existing-name",("Name exists","同名文件已存在")),
        ("existing-stage",("Temp exists","临时文件已存在")),
        ("short-write",("Disk full","磁盘已满")),
        ("read-failure",("Save failed. Draft kept.","保存失败，草稿已保留")),
        ("sync-failure",("Save failed. Draft kept.","保存失败，草稿已保留")),
        ("close-failure",("Check .py.tmp","检查 .py.tmp")),
        ("unlink-failure",("Check .py.tmp","检查 .py.tmp")),
        ("open-memory",("Out of memory","内存不足")),
        ("corrupt-bytes",("Save failed. Draft kept.","保存失败，草稿已保留")),
        ("late-collision",("Name exists","同名文件已存在")),
        ("uncertain-rename",("Not confirmed","无法确认")),
        ("detach-after-open",("Disk unavailable","磁盘不可用")),
        ("already-offline",("Disk unavailable","磁盘不可用")),
        ("media-replaced-before-confirm",("Disk unavailable","磁盘不可用")),
    ):
        fixture=dict(ORIGINAL)
        if case=="existing-name":fixture["/DRAFT.PY"]=b"foreign file"
        if case=="existing-stage":fixture["/DRAFT.PY.TMP"]=b"unowned staging file"
        m=fault_machine(elf,lang,fixture)
        r=Record(m,out/case,counter=False)
        r.step("01-typed",ENTRY+" "+EXPR1,match="print(37)")
        r.step("02-name",CHOOSE,match=text_save(lang))
        d=m.volume
        if case in ("short-write","unlink-failure"):d.short_limits[TEMP]=3
        if case=="read-failure":d.fail_ops.add(("f_read",TEMP))
        if case=="sync-failure":d.fail_ops.add(("f_sync",TEMP))
        if case=="close-failure":d.fail_ops.add(("f_close",TEMP))
        if case=="unlink-failure":d.fail_ops.add(("f_unlink",TEMP))
        if case in ("open-memory","corrupt-bytes","late-collision","uncertain-rename","detach-after-open"):d.fail=case
        if case=="already-offline":mount_state(m,elf,False)
        if case=="media-replaced-before-confirm":
            m.u.mem_write(m.sym["UIMediaResumeEpoch"],struct.pack("<I",4))
        t=len(d.events)
        r.step("03-refused","F5",match=x(lang,*labels),avoid=text_done(lang))
        traces=d.events[t:]
        assert all(d.files[p]==b for p,b in fixture.items()),(case,d.files)
        if case in ("close-failure","unlink-failure","uncertain-rename","detach-after-open"):
            assert TEMP in d.files
        else:assert TEMP not in d.files, (case,d.files)
        if case in ("already-offline","media-replaced-before-confirm"):
            assert not traces
        elif case in ("late-collision","uncertain-rename"):
            assert d.files[DEFAULT]==(b"print(37)" if case=="uncertain-rename" else b"injected concurrent file")
        else: assert DEFAULT not in d.files
        if case in ("close-failure","uncertain-rename","detach-after-open"):
            assert not any(e[0]=="f_unlink" for e in traces), (case, traces)
        if case=="detach-after-open":
            assert not any(e[0] in ("f_write","f_read","f_rename") for e in traces)
        r.step("04-editor-unchanged-after-cancel","F6",match="print(37)")
        r.same("01-typed","04-editor-unchanged-after-cancel")
        if case not in ("already-offline","detach-after-open","media-replaced-before-confirm"):
            assert not d.handles and not d.dirs
        checks[case]=dict(stages=r.rows,attempt_calls=traces)
    return checks


def nested_and_name(elf,lang,out):
    m=machine(elf,lang,ORIGINAL)
    r=Record(m,out,counter=False)
    r.step("01-files-source","APPS F2 1 F5 1 F5",match="print(3)")
    r.step("02-edit-original-crlf","F1 RIGHT RIGHT RIGHT RIGHT RIGHT RIGHT RIGHT 7",match="print(37)")
    r.step("03-suggested-version",CHOOSE,match="/Run-copy.py")
    r.step("04-empty-disabled","SH BS F5 ENTER",match="/.py")
    assert set(m.volume.files).issuperset(ORIGINAL)
    # Convert names with the physical alpha overlay. "con" is a DOS
    # device basename and cannot produce a portable PC export.
    # Physical ALPHA overlay from KeyChars.h.
    letters={"a":"VARS","c":"ABC","o":"COMMA","n":"SLASH"}
    def spell(word):return " ".join(letters[ch] for ch in word)
    r.step("05-reserved-name","ALPHA "+spell("con")+" F5",match=select(lang,"Choose a different name","请换一个文件名"))
    r.step("06-length-and-no-truncation","SH BS ALPHA ALPHA "+"1 "*25,match="/"+24*"1"+".py")
    r.step("07-user-name","SH BS ALPHA "+spell("ca")+" F2 ALPHA ALPHA 7",match="/ca_7.py")
    r.step("08-nested-save-copy","F5",match=text_done(lang))
    assert m.volume.files["/ca_7.py"]==b"print(37)\n"
    assert m.volume.files[SAMPLE]==SOURCE
    assert not any(p in m.volume.files for p in ("/Run-copy.py","/.py","/con.py"))
    r.step("09-return-original-preview","F6",match="print(3)")
    return r.rows


def lifecycle(elf,lang,out):
    """Naming is never a substitute for saving, including on power off."""
    stages={}
    for mode in ("manual","idle"):
        m=machine(elf,lang,ORIGINAL)
        r=Record(m,out,counter=False)
        r.step(mode+"-naming",ENTRY+" "+EXPR1+" "+CHOOSE+" 9",match="/draft9.py")
        if mode=="manual": data=arm.shutdown(m)
        else:
            m.step_tick(None,advance_ms=3600000)
            if not m.power_off_stopped:arm.send(m,". .")
            assert m.power_off_stopped,m.all_seen_texts
            data=dict(m.volume.files)
        assert "/draft9.py" not in data and "/draft9.py.tmp" not in data
        assert all(data[p]==b for p,b in ORIGINAL.items())
        cold=machine(elf,lang,data,previous=m.volume)
        c=Record(cold,out,counter=False)
        c.step(mode+"-cold-owner","APPS 2",match="print(37)")
        c.step(mode+"-fresh-name",CHOOSE,match="/draft.py")
        c.step(mode+"-cancel","F6",match="print(37)")
        assert set(data)==set(cold.volume.files)
        stages.update(r.rows)
        stages.update(c.rows)
    return stages


def full_length(elf,lang,out):
    src=b"#"+b"x"*1022+b"\n"
    assert len(src)==1024
    m=machine(elf,lang,{"/Cap.py":src})
    r=Record(m,out,counter=False)
    r.step("01-capacity-editor","APPS 2 DOWN ENTER F1",match="1024/1024")
    r.step("02-full-file-name",CHOOSE,match="/Cap-copy.py")
    r.step("03-exact-copy","F5",match=text_done(lang))
    assert m.volume.files["/Cap.py"]==m.volume.files["/Cap-copy.py"]==src
    assert Counter(e[0] for e in m.volume.events if e[0]=="f_read" and e[1]=="/Cap-copy.py.tmp")["f_read"] == 13
    return r.rows


def real_storage(elf,rom,lang,out):
    m,med=native_machine(elf,rom,lang,fixture=ORIGINAL)
    r=Record(m,out,counter=False)
    work=Worker(m)
    r.step("01-save-name",ENTRY+" "+EXPR1+" "+CHOOSE,match="/draft.py")
    refuse=[True]
    fault_addr=m.sym["ff_memalloc"]&~1
    def lowmem(u,*_):
        if refuse[0]:
            u.reg_write(R0,0)
            u.reg_write(PC,u.reg_read(LR))
    m.u.hook_add(UC_HOOK_CODE,lowmem,begin=fault_addr,end=fault_addr)
    m.u.ctl_flush_tb()
    r.step("01x-linked-fat-low-memory","F5",match=select(lang,"Out of memory","内存不足"))
    refuse[0]=False
    assert m.volume.read_file(DEFAULT,True) is None and m.volume.read_file(TEMP,True) is None
    before = Counter(med.counts)
    io = m.volume.io.copy()
    r.step("02-write-and-readback","F5",match=text_done(lang))
    counted = dict(med.counts - before)
    fat = dict(m.volume.io - io)
    assert not work.starts and counted
    assert m.volume.read_file(DEFAULT)==b"print(37)"
    assert m.volume.read_file(TEMP,True) is None
    assert m.volume.read_file(SAMPLE)==SOURCE
    r.step("02x-second-source","F6 SYMB "+EXPR2+" "+CHOOSE+" 2 F5",match=text_done(lang))
    assert m.volume.read_file("/draft2.py")==b"print(42)" and not work.starts
    arm.send(m,"SH ON")
    assert m.power_off_stopped
    cold,new=native_machine(elf,rom,lang,dict(med.disk),fixture=ORIGINAL)
    c=Record(cold,out,counter=False)
    c.step("03-real-fat-cold-file","APPS F2 2 F5",match="print(37)")
    worker=Worker(cold)
    assert "37" in worker.run()
    c.step("04-arm-vm-from-saved-fat",match="37")
    c.step("05-real-fat-cold-second","F6 F6 3 F5",match="print(42)")
    assert "42" in worker.run()
    c.step("06-second-arm-vm-from-fat",match="42")
    assert worker.starts==2 and cold.volume.read_file(SAMPLE)==SOURCE
    return dict(stages={**r.rows,**c.rows}, mode="linked FAT, Loader and synthetic RAM NAND",
        sectors=fat,nand_requests=counted,source_unchanged=True)


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("system",type=Path)
    p.add_argument("out",type=Path)
    p.add_argument("--rom",type=Path)
    p.add_argument("--baseline",type=Path)
    p.add_argument("--lang",type=int,action="append",choices=(0,1))
    p.add_argument("--only",action="append",choices=("baseline","two","faults","names","poweroff","capacity","native"))
    a=p.parse_args()
    a.out.mkdir(parents=True,exist_ok=False)
    result={}
    names=set(a.only or ("baseline","two","faults","names","poweroff","capacity","native"))
    for lang in a.lang or (0,1):
        sub=a.out/("zh" if lang else "en")
        row=result[str(lang)]={}
        for name, fn in (
            ("baseline",lambda d: sealed_old(a.baseline,lang,d) if a.baseline else None),
            ("two",lambda d: good_pair(a.system,lang,d)),
            ("faults",lambda d: faults(a.system,lang,d)),
            ("names",lambda d: nested_and_name(a.system,lang,d)),
            ("poweroff",lambda d: lifecycle(a.system,lang,d)),
            ("capacity",lambda d: full_length(a.system,lang,d)),
            ("native",lambda d: real_storage(a.system,a.rom,lang,d) if a.rom else None),
        ):
            if name in names:
                data=fn(sub/name)
                if data is not None:
                    row[name]=data
                    print("PASS",lang,name,flush=True)
        (a.out/"result.json").write_text(json.dumps(result,ensure_ascii=False,indent=2)+"\n")


if __name__=="__main__":
    main()
