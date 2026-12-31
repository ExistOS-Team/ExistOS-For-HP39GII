#!/usr/bin/env python3
"""Same control task through the real UI_Task, paired System/Loader/LCD
models, and a separate cold save/reopen. Accepts the unpacked R1 QA root."""
import argparse
import cmath
import csv
import importlib.util
import io
import json
import math
from pathlib import Path

MODEL="APPS 7 1 1 6 DOWN LEFT 3 LEFT 3 LEFT 1"
OLD="F3 UP UP RIGHT RIGHT F2 UP UP RIGHT RIGHT F3 7"
NEW="F5 9 UP UP RIGHT RIGHT F3"

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for k in ("qa_root","baseline","candidate","loader","out"):
        p.add_argument(k,type=Path)
    p.add_argument("--lang",type=int,choices=(0,1),action="append")
    a=p.parse_args()
    a.out.mkdir(parents=True,exist_ok=False)
    spec=importlib.util.spec_from_file_location("bode_joint",a.qa_root/"qa-r4/perf-joint.py")
    J=importlib.util.module_from_spec(spec);spec.loader.exec_module(J)
    from arm import shutdown,tags,usage
    result={"r1":J.sha(a.baseline),"r2":J.sha(a.candidate),"loader":J.sha(a.loader),
            "units":"linked ARM emulator instructions, raw model ROM reads, modeled LCD bytes"}
    for lang in a.lang or (0,1):
        before=J.warm_case(a.baseline,a.loader,a.out,lang,"r1-bode-journey",MODEL,OLD)
        after=J.warm_case(a.candidate,a.loader,a.out,lang,"r2-bode-journey",MODEL,NEW)
        for rec in (before,after):
            text=rec["ui_texts"]
            assert all(x in text for x in ("PM","GM","2.312921","-19.85574","1.732051","-6.0206")),text
        assert len(before["keys"])==12 and len(after["keys"])==7
        marker=b"workflow fixture, do not modify\r\n"
        m=J.boot(a.candidate,lang,{"/untouched.txt":marker})
        J.send(m,MODEL+" F4 0 DOT 1 DOWN 1 0 F3 F5 9 UP UP F3")
        words=m.screen_texts()
        assert "PM" in words and "GM" in words,words
        m_usage=usage(m)
        saved=shutdown(m)
        assert saved["/untouched.txt"]==marker and 5 in tags(saved)
        recovery=[]
        for test in (a.candidate,a.baseline):
            c=J.boot(test,lang,saved)
            J.send(c,"APPS 7 F4")
            s=c.screen_texts()
            assert "0.1" in s and "10" in s,s
            J.send(c,"F3 F5 7")
            s=c.screen_texts()
            assert all(x in s for x in ("PM","GM","2.312921","-19.85574","1.732051","-6.0206")),s
            restored=shutdown(c)
            assert restored["/untouched.txt"]==marker and 5 in tags(restored)
            recovery.append({"elf":J.sha(test),"window":[.1,10],"crossings":s})
        # Verified CSV publish needs stat/rename/create-new in the storage
        # model. The lightweight keypad model deliberately has none of them.
        exp=J.boot(a.candidate,lang,{"/BODE1.CSV":marker})
        J.send(exp,"APPS 7 1 LEFT LEFT 1 DOWN 1 RIGHT 2 F5 9 "+"UP "*5+"SH F2")
        assert exp.volume.files["/BODE1.CSV"]==marker and "/BODE2.TMP" not in exp.volume.files
        raw=exp.volume.files["/BODE2.CSV"]
        rows=list(csv.DictReader(io.StringIO(raw.decode())))
        assert len(rows)==61 and rows[30]["gain_dB"]==rows[30]["phase_deg"]==""
        assert math.isclose(float(rows[30]["omega_rad_s"]),1,rel_tol=1e-13)
        for i in (0,15,45,60):
            row=rows[i];w=float(row["omega_rad_s"])
            h=(1-w*w)/(1+1j*w)**2
            assert math.isclose(float(row["gain_dB"]),20*math.log10(abs(h)),rel_tol=2e-11)
            assert math.isclose(float(row["phase_deg"]),math.degrees(cmath.phase(h)),rel_tol=2e-11)
            assert row["model_kind"]=="plant"
        (a.out/f"notch-{lang}-BODE2.CSV").write_bytes(raw)
        result[str(lang)]={"baseline":before,"candidate":after,"new_save_old_and_new_reopen":recovery,
                           "candidate_ui_heap_model":m_usage,
                           "export":{"61_rows":True,"notch_row":rows[30],
                                     "source_existing_csv_preserved":True,"temporary_removed":True}}
        (a.out/"result.json").write_text(json.dumps(result,ensure_ascii=False,indent=2)+"\n")
        ks=("system_arm","system_plus_pager_arm","raw_rom_reads","lcd_payload")
        print(lang,{key:[before[key],after[key]] for key in ks},"cold R1/R2 accepted new save",flush=True)

if __name__=="__main__": main()
