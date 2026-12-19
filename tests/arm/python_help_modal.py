"""Python Help stays on screen for unrelated keys in Library, Source and Result."""
import argparse

from python_app import PythonKeys


def check(elf):
    files = {'/script.py': b'print(12)\n'}
    w = PythonKeys(elf, files.copy())
    library = w.tick('DOWN')
    help_frame = w.tick('F4')
    assert help_frame != library
    for key in ('DOWN', 'UP', 'RIGHT', '1', 'ENTER', 'F5', 'F2'):
        assert w.tick(key) == help_frame, f'Help dismissed or changed by {key}'
    assert w.started == 0
    assert w.tick('F6') == library
    source = w.tick('ENTER')
    assert w.tick('SH VIEWS') == help_frame
    assert w.tick('F5 ENTER') == help_frame and w.started == 0
    assert w.tick('SH VIEWS') == source
    w.tick('F5')
    assert w.execute() == b'12'
    result = w.tick('.')
    assert w.tick('MATH') == help_frame
    assert w.tick('ENTER F5 F2') == help_frame and w.started == 1
    assert w.tick('ON') == result
    assert w.disk.files == files
    w.finish()
    print('PASS: modal Help, exact Library/Source/Result restoration and no background action')


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('elf')
    check(p.parse_args().elf)
