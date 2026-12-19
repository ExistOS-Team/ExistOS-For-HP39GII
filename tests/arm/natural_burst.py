"""Queued presses in one redraw tick vs individually rendered presses; model, not key scan hardware."""
from pathlib import Path
import argparse
from natural_keys import SETUP
from fd import CFG,H,KEYS,FatFs
from keypad import run
def check(elf):
    def replay(tokens,fast):
        fs=FatFs({CFG:SETUP})
        buckets=['|'.join(g.split()) if fast else g for g in tokens]
        run(elf,fs,' . . '.join(buckets)+' . . HOME',settings=True)
        return fs.files[H]
    tokens=['1 ABC 2 RIGHT LEFT BS 4 RIGHT PLUS 2 ABC 4 ENTER',
            'SH X2 1 6 RIGHT PLUS 3 X2 BS PLUS 8 ENTER',
            '2 X PLUS 3 SH DOT 7 ENTER']
    a=replay(tokens,False);b=replay(tokens,True)
    assert a==b and a.count(b'E\t')==3,(a,b)
    # Hold BS after removing a fresh template. Firmware must not erase the
    # preceding digits during the same hold. A new independent BS still works.
    def sequence(key):
        nonlocal clock,held
        clock+=60
        if key=='HOLD':
            held=KEYS['BS'];return (0x10000|held,clock,held)
        if key=='REPEAT':
            clock+=290;return (None,clock,held)
        if key=='RELEASE':
            v=held;held=None;return (v,clock,None)
        return (None if key=='.' else KEYS[key]|0x10000,clock,None)
    fs=FatFs({CFG:SETUP})
    clock=0;held=None
    run(elf,fs,'1 2 3 ABC HOLD REPEAT REPEAT RELEASE BS 4 ENTER . . HOME',
        settings=True,physical=sequence)
    assert b'E\t124\t124' in fs.files[H],fs.files
    print('PASS: queued fraction, correction, immediate target solve, held/fresh backspace')
if __name__=='__main__':
    ap=argparse.ArgumentParser();ap.add_argument('elf',type=Path);check(ap.parse_args().elf)
