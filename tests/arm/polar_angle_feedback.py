#!/usr/bin/env python3
"""Measured angle through physical Calc paths and the existing byte archive."""
import argparse
import json
from pathlib import Path

from calc import TEXT, RESULT
from edition import png
from fd import CFG, H, KEYS, FatFs, frames, session, snapshot
from numeric import Calc, answer

KEYS.update(VARS=24)
ANGLE = "∡"


def normalize(elf):
    c = Calc(elf)
    fn = c.sym["_Z21calcNormalizeMathUtf8PKcPcjPb"]
    for raw in ("1∡2", "12∡345678", '"2∡90"', "1∡2∡345678"):
        encoded = raw.encode()
        c.u.mem_write(TEXT, encoded + b"\0")
        for cap in range(1, len(encoded)+2):
            c.u.mem_write(RESULT, b"\xA5"*48)
            c.call(fn, TEXT, RESULT, cap, RESULT+40)
            buf = bytes(c.u.mem_read(RESULT,48))
            assert buf[cap:40] == b"\xA5"*(40-cap), (raw, cap, buf)
            assert b"\0" in buf[:cap]
            selected = buf[:cap].split(b"\0",1)[0].decode()
            if cap>len(encoded):
                assert selected==raw and not buf[40], (raw, cap, buf)
            else:
                assert buf[40] and len(selected.encode())<cap
                if cap>=4:
                    assert selected.endswith("...") and raw.startswith(selected[:-3]), (raw,cap,selected)


def check(elf, out):
    photos = []
    for natural in (False, True):
        for deg in (False, True):
            cfg = json.dumps(dict(calc_deg=deg,calc_approx=True,calc_natural=natural,calc_auto_solve=False,
                                  power_save="S",language=int(natural))).encode()
            disk = FatFs({CFG:cfg})

            def entry(keys, raw, expected=None, volume=None):
                v = volume if volume is not None else FatFs({CFG:cfg})
                start = len(frames)
                request, _, _ = session(elf,keys+" ENTER . .",v)
                assert [t[0].decode() for t in request] == [raw], (natural,deg,keys,request)
                snapshots = [v.files.get(path,b"") for path in
                             (H,"/calc_history.bak","/history5.txt","/history5.bak")]
                latest = max(snapshots,key=lambda b:int(b.split()[1],16) if b.startswith(b"#Calc1 ") else 0)
                rec = latest.splitlines()[-1].decode().split("\t")
                tag = "A" if json.loads(v.files[CFG])["calc_approx"] else "E"
                assert rec[:2] == [tag,raw], (natural,deg,keys,rec)
                if expected is not None:
                    assert rec[2] == expected, (natural,deg,keys,rec)
                return rec[2], frames[start:]

            suffix = "9 0" if deg else "LP SH 3 SLASH 2 RP"
            raw = "2∡90" if deg else "2∡(pi/2)"
            _, f = entry("2 SH MINUS "+suffix,raw,"2*i",disk)
            photos.extend((f[-4],f[-1]))
            # New ARM app invocation using the same persisted file. Read the
            # previous expression, copy to internal clipboard, clear, paste.
            entry("UP F1 SH LP ON SH RP",raw,"2*i",disk)
            if not deg:
                continue
            open_palette = "2 SH VARS DOWN DOWN"
            _, f = entry(open_palette+" ENTER 9 0",raw,"2*i")
            photos.extend((f[4],f[-4],f[-1]))
            entry("2 SH MINUS BS 3","23","23")
            entry("2 SH MINUS 9 0 LEFT LEFT LEFT 8","28∡90","28*i")
            entry("2 SH MINUS 9 0 LEFT LEFT LEFT RIGHT BS 3","2390","2390")
            out0, _ = entry("2 SH MINUS 0","2∡0")
            assert out0 in ("2","polar_complex(2,0.0)"),out0
            exact_cfg = json.loads(cfg)
            exact_cfg["calc_approx"] = False
            exact = FatFs({CFG:json.dumps(exact_cfg).encode()})
            entry("2 SH MINUS 4 5","2∡45","polar_complex(2,45)",exact)
            entry("1 SH VARS DOWN DOWN RIGHT ENTER 2","1+-2","-1")
            quoted = '"2∡90"'
            qdisk = FatFs({CFG:cfg,H:snapshot(1,f"E\t{quoted}\t0\n".encode())})
            # Giac adds display spacing to this string; the persisted
            # expression and clipboard bytes must nevertheless stay exact.
            entry("UP F1 SH LP ON SH RP",quoted,'"2 ∡ 90"',qdisk)
    normalize(elf)
    c = Calc(elf)
    assert answer(c,"2∡pi/2") == "1/2*polar_complex(2,pi)"
    assert answer(c,"2∡(pi/2)") == "polar_complex(2,pi/2)"
    assert answer(Calc(elf),"2∡0",dec=True,deg=True) in ("2","polar_complex(2,0.0)")
    # Compare a non-axis polar value to an independently expressed Cartesian
    # oracle; no requirement to force the ordinary polar output form.
    for address, deg in (("45",True),("(pi/4)",False)):
        got=answer(Calc(elf),f"evalc(2∡{address})",dec=True,deg=deg)
        expected=answer(Calc(elf),"sqrt(2)+sqrt(2)*i",dec=True,deg=deg)
        assert got==expected, (address,got,expected)
    if out:
        out.parent.mkdir(parents=True,exist_ok=True)
        png(out,photos,1,5)
    print("PASS physical angle key and palette, Linear/Natural, RAD/DEG, atomic motion/delete, quote/copy/legacy archive and UTF-8 caps")


if __name__=="__main__":
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("elf",type=Path)
    ap.add_argument("--out",type=Path)
    a=ap.parse_args()
    check(a.elf,a.out)
