"""Exercise four clipboard workflows through the actual Lab/Calc key routing."""
import argparse
from pathlib import Path
from editor import replay
from fatfs import snapshot

CASES = [
    ('solver-expression-paste',
     '. 2 TIMES X PLUS 3 SH LP ON SH F5 7 F1 F1 SH RP F5 F5 ENTER . .',
     b'(-1.5)\t-1.5'),
    ('probability-field-copy',
     '. SH F5 8 5 SH LP F6 F6 SH RP ENTER . .', b'5\t5'),
    ('algebra-field-copy',
     '. SH F5 9 7 SH LP F6 F6 SH RP ENTER . .', b'7\t7'),
    ('probability-result-paste-preserves-clipboard',
     '. 7 SH LP ON SH F5 8 0 F5 SH RP F6 F6 APPS SH RP ENTER . .', b'7\t7'),
]

def verify(path):
    for name, keys, payload in CASES:
        frames, history = replay(path, keys, True)
        assert frames and history == snapshot(1, b'E\t' + payload + b'\n'), (name, history)
        print('PASS', name, len(frames), payload)

if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf', type=Path)
    verify(p.parse_args().elf)
