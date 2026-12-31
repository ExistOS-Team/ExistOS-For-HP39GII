#!/usr/bin/env python3
"""Physical RC range presets, independent RLC frames and cold ABI compatibility."""
import argparse
import importlib.util
import json
import math
from pathlib import Path

from bode_pair_workflow_r2 import capture,get,near,same_panel,sha,texts

RC="VIEWS 1 F5"
CIRCUIT="VIEWS 2 F3 F6 F2 RIGHT RIGHT LEFT F6"
WIDE=(.001,1000.,12.,50.)
DEFAULT=(.01,100.,8.,10.)
AUTO=(5.,50000.,.016,10.)
MANUAL=(20.,50000.,.016,10.)
FIRST=(10.,100000.,.008,10.)
BASE={
    "wide":(.001,50000.,.016,50.),
    "default":(5.,100.,.016,10.),
    "automatic":AUTO,
    "manual":MANUAL,
}
EXPECTED={"wide":WIDE,"default":DEFAULT,"automatic":AUTO,"manual":MANUAL}
JOURNEYS={
    "wide":RC+" F4 F2 F5 F6 2 F5 F4",
    "default":RC+" F4 DOWN F1 F5 F6 2 F5 F4",
    "automatic":RC+" F6 2 F5 F4",
    "manual":RC+" F4 2 0 F5 F6 2 F5 F4",
}
def fields(words,linked=True):
    names=["w min rad/s","w max rad/s","T s","Kf max" if linked else "K max"]
    result=[]
    for k in names:
        pos=words.index(k)+1
        # Complete renders can invoke both clipped and raw text calls.
        while words[pos]==k:pos+=1
        result.append(float(words[pos]))
    return tuple(result)

def current_window(m):
    m.screen_texts()  # force the real complete frame, then retain repetitions
    return fields(m.drawn_texts)

def light(elf,ref,lang,folder):
    out={}
    for name, seq in JOURNEYS.items():
        before,_=capture(ref,lang,seq)
        after,_=capture(elf,lang,seq)
        a,b=fields(texts(before[-1])),fields(texts(after[-1]))
        assert a==BASE[name] and b==EXPECTED[name],(lang,name,a,b)
        if name!="automatic":
            index=next(i for i,f in enumerate(after) if f["key"]=="F4")
            assert fields(texts(after[index]))==FIRST,texts(after[index])
        out[name]={"keys":seq,"r1":a,"r2":b}
    a,_=capture(ref,lang,"1 F4 F2 F5 F6 1 F4");b,_=capture(elf,lang,"1 F4 F2 F5 F6 1 F4")
    assert fields(texts(a[-1]),False)==fields(texts(b[-1]),False)==WIDE
    same_panel(a[-1],b[-1]);out["free_model_wide_unchanged"]=True
    a,_=capture(ref,lang,CIRCUIT)
    b,_=capture(elf,lang,CIRCUIT,save=((2,"rlc-bandwidth"),(6,"rlc-cursor")),folder=folder)
    for old,new in zip(a,b):
        same_panel(old,new)
    w=1/(2*math.pi*math.sqrt(.01*1e-6))
    bandwidth=100/(2*math.pi*.01)
    lower=(math.hypot(bandwidth,2*w)-bandwidth)/2
    upper=lower+bandwidth
    for name,value in (("f0 Hz",w),("fL Hz",lower),("fH Hz",upper),("带宽 Hz" if lang else "BW Hz",bandwidth)):
        near(get(b[2],name),value,exact=True)
    out["rlc_unchanged_frames"]=len(b)
    return out

def cold(J,elf,ref,lang):
    from arm import shutdown,tags
    out={};marker=b"isolated synthetic user record\r\n"
    for k,entry,expected,after_r in (
        ("wide",RC+" F4 F2 F5",WIDE,WIDE),
        ("default",RC+" F4 DOWN F1 F5",DEFAULT,DEFAULT),
        ("auto",RC,FIRST,AUTO),
        ("manual",RC+" F4 2 0 F5",(20.,100000.,.008,10.),MANUAL),
    ):
        m=J.boot(elf,lang,{"/untouched.txt":marker})
        J.send(m,"APPS 7 "+entry)
        saved=shutdown(m)
        assert 5 in tags(saved) and saved["/untouched.txt"]==marker
        out[k]=[]
        for path in (elf,ref):
            c=J.boot(path,lang,saved)
            J.send(c,"APPS 7 F4")
            initial=current_window(c)
            assert initial==expected,(lang,k,str(path),initial,expected)
            J.send(c,"F6 F6 2 F5 F4")
            next=current_window(c)
            assert next==after_r,(lang,k,str(path),next,after_r)
            again=shutdown(c)
            assert 5 in tags(again) and again["/untouched.txt"]==marker
            out[k].append({"reader":J.sha(path),"cold_window":initial,"R_2k_window":next})
    return out

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ("qa_root","baseline","candidate","out"):
        p.add_argument(name,type=Path)
    p.add_argument("--lang",type=int,choices=(0,1),action="append")
    a=p.parse_args()
    a.out.mkdir(parents=True,exist_ok=True)
    spec=importlib.util.spec_from_file_location("range_joint",a.qa_root/"qa-r4/perf-joint.py")
    J=importlib.util.module_from_spec(spec);spec.loader.exec_module(J)
    evidence={"r1":sha(a.baseline.read_bytes()),"candidate":sha(a.candidate.read_bytes())}
    for lang in a.lang or (0,1):
        folder=a.out/str(lang);folder.mkdir(exist_ok=True)
        evidence[str(lang)]={"warm":light(a.candidate,a.baseline,lang,folder),
                            "cold_r1_and_r2":cold(J,a.candidate,a.baseline,lang)}
        (a.out/"summary.json").write_text(json.dumps(evidence,ensure_ascii=False,indent=2)+"\n")
        print("PASS",lang,"RC explicit/derived/manual, unchanged free range/RLC, cold R1 and R2",flush=True)
if __name__=="__main__": main()
