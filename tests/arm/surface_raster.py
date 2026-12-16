"""Compare linked 3D LCD frames, not just the mesh, through real key dispatch.

--full visits 6 demos x wire/shaded x 7 zoom levels x 5 elevations x
24 azimuths. The screen, LCD transfer rectangles and evaluator counts
must match the supplied reference. No new sampling while orbiting.
"""
import argparse
import hashlib
from pathlib import Path
import struct
import time
from surface import Surface


def spin(elf, full=False, verbose=False):
    v = Surface(elf)
    frames = []
    start = time.monotonic()
    for demo in range(6):
        if demo:
            v.tick('F2')
        v.settle()
        assert v.rows == 25*(demo+1), (demo, v.rows)
        calls = v.calls
        for shading in range(2):
            v.tick('BS 2 MINUS MINUS')
            for zoom in range(2, 9):
                if zoom != 2:
                    v.tick('PLUS 2')
                if not full and zoom not in (2, 4, 8):
                    continue
                for elevation in range(1, 6):
                    if elevation != 1:
                        v.tick('UP')
                    if not full and elevation not in (1, 5):
                        continue
                    initial = v.image()
                    for step in range(24):
                        v.transfers.clear()
                        image = v.tick('RIGHT')
                        assert v.calls == calls
                        assert v.rows == 25*(demo+1)
                        assert v.transfers
                        h = hashlib.sha256(image)
                        for box in v.transfers:
                            h.update(struct.pack('<4B', *box))
                        h.update(struct.pack('<I', calls))
                        frames.append(h.digest())
                    assert initial == image, (demo, shading, zoom, elevation)
            v.tick('F3')
        if verbose:
            print('demo', demo+1, 'frames', len(frames),
                  'elapsed', round(time.monotonic()-start, 2), flush=True)
    expected = 6*2*24*(35 if full else 6)
    assert len(frames) == expected
    used = v.finish()
    print('3D cameras', len(frames), 'frames', hashlib.sha256(b''.join(frames)).hexdigest(),
          'stack', used, 'heap', v.request, flush=True)
    return frames


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf', type=Path)
    parser.add_argument('--baseline', type=Path)
    parser.add_argument('--full', action='store_true')
    parser.add_argument('--verbose', action='store_true')
    args = parser.parse_args()
    current = spin(args.elf, args.full, args.verbose)
    if args.baseline:
        control = spin(args.baseline, args.full, args.verbose)
        for number, (a,b) in enumerate(zip(current,control), 1):
            assert a == b, ('3D frame or LCD transfer mismatch', number)
        print('PASS exact baseline')
