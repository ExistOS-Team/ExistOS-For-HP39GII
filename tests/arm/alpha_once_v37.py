"""Replay Alpha preference and both one-shot cases through the linked ARM keypad."""
import json
import sys

from fatfs import FatFs
from keypad import KEYS, run

KEYS['ALPHA'] = 56
PRIMARY = '/existos_config.json'
SET_ALPHA = 'SH HOME F2 DOWN DOWN F5 F6'


def check(elf):
    routes = [
        ('default lock', {}, 'ALPHA 1 2 ALPHA ALPHA ENTER', b'xy'),
        ('Modes upper once', {}, SET_ALPHA+' ALPHA ALPHA 1 PLUS 2 ENTER', b'X+2'),
        ('one lower', {}, SET_ALPHA+' ALPHA 1 PLUS 2 ENTER', b'x+2'),
        ('one upper', {}, SET_ALPHA+' ALPHA ALPHA 1 PLUS 2 ENTER', b'X+2'),
        ('third tap cancels', {}, SET_ALPHA+' ALPHA ALPHA ALPHA 1 ENTER', b'1'),
        ('cancel upper with backspace', {}, SET_ALPHA+' 2 PLUS ALPHA ALPHA BS 1 ENTER', b'2+1'),
        ('continuous', {}, SET_ALPHA+' SH ALPHA 1 2 SH ALPHA PLUS 3 ENTER', b'xy+3'),
        ('quotes', {}, SET_ALPHA+' ALPHA ALPHA 0 1 2 0 ALPHA ALPHA ENTER', b'"xy"'),
        ('saved preference', {PRIMARY: json.dumps({'contrast': 65, 'power_save': 'S', 'calc_alpha_once': True}).encode()},
         'ALPHA ALPHA 1 PLUS 2 ENTER', b'X+2'),
    ]
    for label, files, keys, expected in routes:
        volume = FatFs(files.copy())
        run(elf, volume, keys + ' . . HOME', settings=True)
        body = volume.files.get('/calc_history.txt', b'')[25:]
        assert body.split(b'\t')[:2] == [b'E', expected], (label, body)
        if keys.startswith(SET_ALPHA):
            saved = [json.loads(raw) for path, raw in volume.files.items()
                     if path in (PRIMARY, '/existos_config.bak')]
            assert any(c.get('calc_alpha_once') is True for c in saved), saved
        print('PASS', label, flush=True)

    def symb_frame(keys, files=None, opening='SYMB ENTER'):
        frames = []
        def watch(c, key, fb):
            if key == '.':
                frames.append(bytes(c.u.mem_read(fb, 128*127)))
        volume = FatFs((routes[-1][1] if files is None else files).copy())
        run(elf, volume, opening + ' ' + keys + ' . HOME', settings=True, observe=watch)
        if files == {}:
            saved = [json.loads(raw) for path, raw in volume.files.items()
                     if path in (PRIMARY, '/existos_config.bak')]
            assert any(c.get('calc_alpha_once') is True for c in saved), saved
        return frames[-1]

    # The final numeric key is not a second upper-case letter. Compare against
    # the exact same text entered with explicit continuous-lock transitions.
    assert symb_frame('ALPHA ALPHA 1 PLUS 2') == symb_frame('SH ALPHA ALPHA 1 ALPHA PLUS 2')
    assert symb_frame('ALPHA ALPHA 1 PLUS 2') != symb_frame('SH ALPHA ALPHA 1 2 ALPHA')
    assert symb_frame('ALPHA ALPHA 1 PLUS 2', {}, 'SYMB '+SET_ALPHA+' ENTER') == symb_frame('ALPHA ALPHA 1 PLUS 2')
    print('PASS SYMB upper once matches explicit lock transitions and the Modes setting', flush=True)


if __name__ == '__main__':
    check(sys.argv[1])
