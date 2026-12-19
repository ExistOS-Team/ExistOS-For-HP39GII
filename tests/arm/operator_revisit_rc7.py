#!/usr/bin/env python3
"""Natural formula re-entry by actual keys: nearest structure, exact bytes."""
import argparse
from pathlib import Path
from edition import png
from fd import KEYS
from template_nav_rc4 import replay

KEYS.update(ALPHA=56)


def check(elf,old=None,out=None):
    photos=[]
    def trial(keys, expected, seed=None):
        requests,history,frames=replay(elf,True,keys,seed)
        assert requests==[expected],(keys,seed,expected,requests,history)
        return frames
    expr="int(12,x,0,1)"
    route="UP F1 LEFT BS ALPHA 2"
    t=trial(route,"int(12,y,0,1)",expr)
    photos.extend(t[i] for i in (1,2,5))
    if old:
        request,_,_=replay(old,True,route,expr)
        assert request!=["int(12,y,0,1)"],request
    t=trial("UP F1 LEFT LEFT LEFT LEFT 3","int(132,x,0,1)",expr)
    photos.extend(t[i] for i in (3,4,5,6))
    trial("UP F1 LEFT LEFT LEFT RIGHT RIGHT BS ALPHA 2","int(12,y,0,1)",expr)
    trial("UP F1 LEFT LEFT LEFT UP BS 2","int(12,x,0,2)",expr)
    trial("UP F1 LEFT LEFT LEFT DOWN BS 1","int(12,x,1,1)",expr)
    trial("UP F1 LEFT LEFT LEFT LEFT LEFT LEFT BS 1","int(12,x,1,1)",expr)
    trial("UP F1 LEFT LEFT LEFT UP DOWN BS 1","int(12,x,1,1)",expr)

    # Existing structure is revisited after real keyed creation as well as
    # through history. An adjacent structure never inherits its entry state.
    trial("F1 2 1 2 LEFT 0 RIGHT 1 RIGHT LEFT LEFT LEFT LEFT 3","int(132,x,0,1)")
    trial("UP F1 LEFT LEFT LEFT LEFT 3","int(7,x,0,1)+int(132,x,0,2)",
          "int(7,x,0,1)+int(12,x,0,2)")
    trial("UP F1 LEFT LEFT LEFT LEFT BS 6","int(sqrt(46),x,0,1)",
          "int(sqrt(49),x,0,1)")
    trial("UP F1 LEFT LEFT 3","sum(x+132,x,1,3)","sum(x+12,x,1,3)")
    trial("UP F1 LEFT LEFT 3","product(x+132,x,1,3)","product(x+12,x,1,3)")
    trial("UP F1 LEFT LEFT 3","limit(x+132,x,0)","limit(x+12,x,0)")
    trial("UP F1 LEFT LEFT 3","diff(x+132,x,2)","diff(x+12,x,2)")
    trial("UP F1 LEFT LEFT 3","sqrt(132)","sqrt(12)")
    trial("UP F1 LEFT LEFT 3","root(132,3)","root(12,3)")
    trial("UP F1 LEFT LEFT LEFT LEFT BS 2","root(12,2)","root(12,3)")
    trial("UP F1 LEFT LEFT 3","surd(132,3)","surd(12,3)")
    trial("UP F1 LEFT LEFT 3","logb(132,3)","logb(12,3)")
    trial("UP F1 LEFT 3","root(12,3)","root(12,)")
    trial("UP F1 LEFT LEFT 3","2^(132)","2^(12)")
    trial("UP F1 LEFT LEFT 3","((2)/(132))","((2)/(12))")
    if out:
        out.parent.mkdir(parents=True,exist_ok=True)
        png(out,photos,1,7)
    print("PASS existing operator body, dx and bounds, nearby/nested expressions remain independently editable")


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("elf",type=Path)
    p.add_argument("--old-elf",type=Path)
    p.add_argument("--out",type=Path)
    a=p.parse_args();check(a.elf,a.old_elf,a.out)
