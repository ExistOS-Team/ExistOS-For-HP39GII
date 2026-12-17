"""Phase 2: native ARM926 keypad, actual Calc and 4bpp UI, FatFs byte model.

No private state offsets, expression injection or test-only firmware.
Run: PYTHONPATH=build/arm-sim python3 -B tests/arm/phase2.py path/to/sys.elf
"""
import argparse
import hashlib
import math
import ast
from pathlib import Path
from calc import Calc, READ
from fatfs import FatFs, PRIMARY, snapshot
from keypad import run, KEYS
from editor import replay

PAIR = b'L1\t[1,2,3]\nL2\t[5,7,9]\n'
STATS = 'SH 7 . NUM . '
BACK = ' F6 F6 SH RP ENTER . .'
PASTE = ' APPS SH RP ENTER . .'
SQUARE = 'SYMB X X2 ENTER . . NUM . F3 '
GRID = ' VIEWS 6 . SH F1 '
HX = b'L1\t[0.0,0.5,1.0,1.5,2.0,2.5]\n'
HY = b'L2\t[0.0,0.25,1.0,2.25,4.0,6.25]\n'


def check(elf):
    KEYS.update(COMMA=48)
    digest = hashlib.sha256()
    frames = cases = 0

    def route(tag, keys, want=None, data=None, stored=None, retry=False):
        nonlocal frames, cases
        print('BEGIN', tag, flush=True)
        initial = {PRIMARY:snapshot(19,data)} if data else {}
        v = FatFs(initial)
        v.fail_save = retry
        ticks = 1
        seen = []
        def watch(c, key, fb):
            if key is None:
                return
            raw = bytes(c.u.mem_read(fb,128*127))
            digest.update(raw)
            seen.append((key, v.writes, raw[112*128:]))
            if retry and v.writes == 1:
                assert not v.committed and v.files == initial
                v.fail_save = False
        def physical(key):
            nonlocal ticks
            ticks += 35
            if key == 'CANCEL':
                return KEYS['F5'] | 0x10000, ticks, KEYS['ON']
            return (KEYS[key] | 0x10000 if key != '.' else None), ticks, None
        run(elf,v,keys+' HOME',observe=watch,physical=physical if 'CANCEL' in keys else None)
        assert [s[0] for s in seen] == keys.split()
        frames += len(seen)
        cases += 1
        hist = v.files.get('/calc_history.txt',b'')[25:].splitlines()
        if want is None:
            assert not hist, (tag,hist)
        else:
            last = hist[-1].decode().split('\t')
            assert last[0] == 'E' and len(last) >= 3 and last[2], hist
            if isinstance(want,str):
                assert last[1] == want,(tag,last,want)
            else:
                got = ast.literal_eval(last[1])
                got,want = ([got],[want]) if isinstance(want,float) else (got,want)
                assert len(got)==len(want) and all(math.isclose(a,b,rel_tol=1e-12,abs_tol=1e-14)
                                                    for a,b in zip(got,want)),(tag,last,want)
        if stored is None:
            assert v.committed is None and v.writes==int(bool(hist)), (tag,v.files)
            assert all(v.files.get(k)==value for k,value in initial.items())
        else:
            assert v.committed==stored, (tag,v.committed,stored)
            # Read back through a new engine session.
            new = Calc(elf, volume=FatFs(v.files))
            for row in stored.decode().splitlines():
                name,value = row.split('\t')
                # Compare exact cell text, including canonical exponent spelling.
                if name.startswith('L'):
                    cells = [[i] for i in value[1:-1].split(',')]
                else:
                    cells = [r.split(',') for r in value[2:-2].split('],[')]
                assert new.grid(READ,name)==cells
            assert new.shutdown() is None
        print('PASS',tag,len(seen),'frames',v.writes,'writes')
        return seen

    # NUM copies the current anchor, NOT the rounded text on LCD. A late
    # invalid cell must not leave a five-element list on the clipboard.
    bottom = route('table-negative',SQUARE+'UP SH F1 APPS SH RP X2 ENTER . .','(-0.5)^2')
    at = next(i for i,v in enumerate(bottom) if v[0]=='SH')
    assert bottom[at-1][2]!=bottom[at][2] and bottom[at+1][2]==bottom[at-1][2]
    route('table-detail',SQUARE+'DOWN NUM SH F2'+PASTE,'0.25')
    route('page-error','SYMB 1 SLASH X ENTER . NUM . '+'UP '*5+'SH F1 SH F5'+PASTE,'(-2.5)')
    high = '8 SH LP ON NUM . SH NUM SH BS 1 '+'0 '*14
    route('compressed',high+'DOWN SH BS 0 DOT 1 F5 . SH F4'+PASTE,'8')
    route('offsets',high+'F5 . SH F4'+GRID+'F5 . F6 APPS',
          stored=b'L1\t[1e14,100000000000000.5,100000000000001.0,100000000000001.5,100000000000002.0,100000000000002.5]\n')
    route('invalid-implicit','8 SH LP ON SYMB X X2 PLUS F3 X2 F4 1 ENTER . NUM . SH F2'+PASTE,'8')
    route('discard', SQUARE+'SH F4'+GRID+'F6 F5 . F6 APPS')
    route('occupied', SQUARE+'SH F4'+GRID+'F6 APPS',data=PAIR)
    stored = route('retry',SQUARE+'SH F4'+GRID+'F5 . F5 . F6 APPS',stored=HX,retry=True)
    assert [v[1] for v in stored if v[0]=='F5']==[0,1]
    route('both-columns',SQUARE+'SH F4'+GRID+'F5 . F6 SH F5 VIEWS 6 . RIGHT SH RP F5 . '
          'LEFT NUM . 2 . SH F4 F6 F6'+PASTE,'(2.5*x-0.83333333333333337)',stored=HX+HY)
    route('matrix-last','SH 5 SH 5 1 COMMA 2 SH 6 COMMA SH 5 3 COMMA 4 SH 6 SH 6 '
          'ENTER . . SH 4 . SH F2 F5 . F6','[[1,2],[3,4]]',stored=b'M1\t[[1,2],[3,4]]\n')
    route('fraction-last','SH 5 1 SLASH 2 COMMA NEG 3 SH 6 ENTER . . SH 7 . SH F2 F5 . F6',
          '[1/2,-3]',stored=b'L1\t[1/2,-3]\n')
    route('cell','4 SH LP ON SH 7 . ENTER SH RP F5 . F6',stored=b'L1\t[4]\n')
    route('cell-reject','4 SH LP ON SH 7 . ENTER 6 SH RP F5 F6 F5 . F6',stored=b'L1\t[6]\n')

    # The fitted equation is just text until the user pastes and confirms.
    fit = STATS+'2 . SH F4 F6 F6 '
    route('fit-symb',fit+'SYMB DOWN ENTER SH RP ENTER . . NUM . 2 DOWN SH F3'+PASTE,
          '[0.5,4.0]',PAIR)
    route('fit-solver',fit+'SH F5 7 F1 F1 SH F3 F5 F5 ENTER . .','(-1.5)',PAIR)
    route('raw-point',STATS+'2 . F4 RIGHT SH F5'+BACK,'[2.0,7.0]',PAIR)
    route('five-number',STATS+'2 . F2 SH F4'+BACK,'[5.0,5.0,7.0,9.0,9.0]',PAIR)
    route('sample',STATS+'SH F3'+BACK,'1.0',PAIR)
    route('no-sd','7 SH LP ON '+STATS+'SH F3'+BACK,'7',b'L1\t[1]\n')
    route('no-line','7 SH LP ON '+STATS+'2 . SH F4'+BACK,'7',b'L1\t[1,1,1]\nL2\t[1,2,3]\n')
    route('no-write',STATS+'SH F1 SH F2 SH F3 SH F4 SH F5 0 F5 F2 F2 F6 F6 F6',data=PAIR)

    # Student df=2: CDF(t)=1/2 + t/(2 sqrt(t^2+2)).
    test = STATS+'SH F5 1 ENTER '
    p = 1-math.sqrt(3/5)
    r = math.sqrt(2*.95**2/(1-.95**2)/3)
    for tag,op,want in [('t','F3',math.sqrt(3)),('two','F4',p),('left','F2 F4',1-p/2),
                        ('right','F2 F2 F4',p/2),('ci','F5',[2-r,2+r])]:
        route(tag,test+op+' F6'+BACK,want,PAIR)
    route('t-y',STATS+'2 . F2 SH F5 5 ENTER F4 F6'+BACK,p,PAIR)
    route('t-last','1 2 ENTER . . '+STATS+'SH F5 F4 F5 F3 F6'+BACK,-10*math.sqrt(3),PAIR)
    route('t-stop',STATS+'SH F5 1 CANCEL 2 F5 F4 F6'+BACK,1.0,PAIR)
    route('t-constant','7 SH LP ON '+STATS+'SH F5'+BACK,'7',b'L1\t[2,2]\n')

    route('last-units','1 SLASH 2 ENTER . . SH F5 1 F2 SH F4 F5 ENTER . .','32.9')
    route('constant-units','SH F5 2 DOWN SH F4 F6 1 SH F3 F5 ENTER . .','32.17404855643')
    route('constant-unit-copy','SH F5 2 DOWN SH F5 APPS SH RP ENTER . .','(9.80665_(m/s^2))')
    route('last-probability','1 SLASH 2 ENTER . . SH F5 8 SH F4 F5 F5 ENTER . .','0.6914624613')
    route('chance-complex','SH F5 8 0 F5 F4 F6 F6 9 SH RP F5 F5 ENTER . .','(0.5+4*i)')
    route('last-linear','2 ENTER . . SH F5 7 F1 SH F4 F5 F5 ENTER . .','1.3333333333333')
    route('unit-clipboard','SH F5 1 F2 0 SH F5'+PASTE,'32')
    route('bad-field','X SH LP ON SH F5 1 F2 2 0 SH F3 ENTER ENTER . .','68')
    route('draft-retained','3 PLUS '+STATS+'SH F1 F6 F6 SH RP ENTER . .','3+2.0',PAIR)
    route('ans-retained','3 ENTER . . '+STATS+'SH F5 1 ENTER F3 F6 F6 F6 TIMES 2 ENTER . .',
          'ans*2',PAIR)
    # Replay partial flushes: panel must match the framebuffer at EVERY tick.
    panel = 0
    for seq in [
        SQUARE+'SH F4'+GRID+'F5 . F6 SH F5 VIEWS 6 . RIGHT SH RP F5 . LEFT NUM . 2 . SH F4 F6 F6'+PASTE,
        'SH 7 . ENTER 1 ENTER 2 ENTER 3 F5 . NUM . SH F5 1 ENTER F2 F2 F4 F6 F6 F6',
        'SH F5 2 DOWN SH F4 F6 1 SH F3 F5 ENTER . .',
        'NUM . . SH SH NUM SH SH F6 APPS']:
        shots,_ = replay(elf,seq)
        panel += len(shots)
    print('PASS LCD dirty regions',panel,'frames')
    print('PASS Phase 2',cases,'routes',frames,'frames',digest.hexdigest())


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf',type=Path)
    check(parser.parse_args().elf)
