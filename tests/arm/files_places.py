"""Exercise Files Places with linked ARM, real FatFs, and a RAM sector disk.

No FTL, USB, physical key timing or real disk. The source/user files are
synthetic; a second VM remounts the sector image to prove persistence.
"""
import argparse
from pathlib import Path
import struct
import zlib

from files_delete_preflight import Disk, call, put, pathstr, INFO, FILE, WORK, BLOCK
from calc import Calc
from desktop_panel import Desktop, KEYS

KEYS.update(VARS=24)
SLOTS = tuple(f'/DBMARK{i}.DAT'.encode() for i in range(3))
COURSE = '/课程'.encode()
NOTES = '实验.txt'.encode()
NOTE_PATH = COURSE + b'/' + NOTES
BIG_TEXT = b''.join(f'row {i:04d}  AbCdEfGhIjKlMnOpQrSt\r\n'.encode() for i in range(530))
CSV = b'x,y\n0,12\n1,18\n'
RUNTIME_NAMES = (NOTE_PATH, COURSE+b'/lab.csv', COURSE+b'/run.py', b'/box')


def contents(c, path):
    opened = c.call(c.sym['f_open'], FILE, pathstr(c,path), 1)
    if opened in (4, 5):
        return None
    assert opened == 0, (opened, path)
    assert c.call(c.sym['f_read'], FILE, WORK, 30000, INFO) == 0
    n = c.read32(INFO)
    raw = bytes(c.u.mem_read(WORK, n)) if n else b''
    assert c.call(c.sym['f_close'], FILE) == 0
    return raw


def copies(elf, volume):
    # Independent read-only inspection through firmware FatFs, not the
    # live UI task or direct memory field injection for a Places record.
    c = Calc(elf, volume=Disk(volume.blocks), ui=True)
    return tuple(contents(c, slot) for slot in SLOTS)


def journal(elf, volume):
    valid = []
    for s in copies(elf,volume):
        if s is None or len(s)<16 or s[:5] != b'DPBK\x01':
            continue
        if zlib.crc32(s[:-4]) != struct.unpack_from('<I',s,len(s)-4)[0]:
            continue
        result = []
        off = 12
        for _ in range(s[5]):
            kind, reserved, length, at, *_ = struct.unpack_from('<BBHIIIII',s,off)
            assert not reserved
            off += 24
            result.append((kind,s[off:off+length],at))
            off += length
        assert off+4 == len(s)
        valid.append((struct.unpack_from('<I',s,8)[0],result))
    return max(valid) if valid else (0, [])


def seed(elf, extra=()):
    v = Disk()
    c = Calc(elf,volume=v,ui=True)
    c.u.mem_write(INFO, struct.pack('<BB2xIII',9,1,1,0,BLOCK))
    assert call(c,'f_mkfs',b'',INFO,WORK,BLOCK)==0
    for path in (COURSE,b'/box'):
        assert call(c,'f_mkdir',path)==0, path
    for path, data in ((NOTE_PATH,BIG_TEXT),(COURSE+b'/lab.csv',CSV),
                       (COURSE+b'/run.py',b'raise RuntimeError("must not run")\n'),
                       *extra):
        put(c,path,data)
    return v


def boot(elf, volume, zh):
    d = Desktop(elf, volume)
    d.u.mem_write(d.sym['ui_language_zh'], bytes([zh]))
    d.tick(refresh=True, delta=0)
    return d


def keys(d, seq):
    for k in seq.split():
        d.verify(k)


def select(d, name):
    rows = [b.lower() for b, *_ in d.rows()]
    i = rows.index(name.lower())
    keys(d, '0' + ' DOWN'*i)
    assert d.rows()[d.num('fm_sel')][0].lower() == name.lower()


def scenario(elf,zh):
    v = seed(elf)
    d = boot(elf,v,zh)
    assert copies(elf,v) == (None,None,None)
    keys(d,'F2');select(d,COURSE[1:]);keys(d,'ENTER F3 7 F1 F6')
    assert journal(elf,v) == (1,[(0,COURSE,0)])

    select(d,NOTES);keys(d,'ENTER F4 UP UP')
    before = bytes(d.panel)
    keys(d,'F5 F2 F6')
    assert d.num('viewer_active') and before == bytes(d.panel)
    gen, marks = journal(elf,v)
    assert gen == 2 and marks[0] == (0,COURSE,0) and marks[1][:2] == (2,NOTE_PATH)
    pos = marks[1][2]
    assert 4096 < pos < len(BIG_TEXT)
    # Updating the same document edits the existing reading mark, never
    # consumes another row; returning from Places keeps the exact viewport.
    keys(d,'UP F5 F2 F6')
    updated = bytes(d.panel)
    gen, marks = journal(elf,v)
    assert gen==3 and len(marks)==2 and marks[1][2]<pos

    # No session, heap, or reader object is copied into the cold VM.
    v = Disk(v.blocks)
    d = boot(elf,v,zh)
    keys(d,'F2 F3 7 2 ENTER')
    assert d.num('viewer_active') and bytes(d.panel)==updated
    keys(d,'F6 F6')
    select(d,COURSE[1:]);keys(d,'F3 1 VARS ENTER')
    renamed = COURSE+b'a'
    gen, marks = journal(elf,v)
    assert gen==4 and marks[0][1]==renamed and marks[1][1]==renamed+b'/'+NOTES

    # Jumping into the marked folder is a single action from the Places list.
    keys(d,'F3 7 1 F5')
    assert d.text('fm_path_buf')==renamed+b'/'
    # Moving the marked file across folders retargets the bookmark but
    # leaves the data and position intact.
    select(d,NOTES);keys(d,'F3 3 F6')
    select(d,b'box');keys(d,'ENTER F3 4')
    moved=b'/box/'+NOTES
    gen, marks = journal(elf,v)
    assert gen==5 and marks[1][1]==moved and marks[1][2]<pos
    assert contents(Calc(elf,volume=Disk(v.blocks),ui=True),moved)==BIG_TEXT
    keys(d,'F3 7 2 ENTER')
    assert d.num('viewer_active') and d.text('fm_path_buf')==b'/box/'
    keys(d,'F6 F4 ENTER')
    assert journal(elf,v)==(6,[(0,renamed,0)])
    assert contents(Calc(elf,volume=Disk(v.blocks),ui=True),moved) is None

    # An unrelated later edit/USB rename doesn't redirect the original
    # bookmark to the same name elsewhere or create extra writes.
    c = Calc(elf,volume=Disk(v.blocks),ui=True)
    c.u.mem_write(WORK,b'/elsewhere\x00')
    assert call(c,'f_rename',renamed,WORK)==0
    v = Disk(c.volume.blocks)
    d = boot(elf,v,zh)
    keys(d,'F2 F3 7')
    pane=bytes(d.panel)
    writes=v.writes
    keys(d,'F5')
    assert bytes(d.panel)!=pane and v.writes==writes and d.text('fm_path_buf')==b'/'
    keys(d,'F4 F6')
    assert journal(elf,v)==(7,[])
    print('PASS', 'ZH' if zh else 'EN', 'pin folder; large exact resume; update; cold remount; rename; cut; checked delete; stale removal')


def faults(elf):
    extras=((SLOTS[0],b'unrelated name collision'),
            (SLOTS[2],b'DPBK\x02future format'))
    v = seed(elf,extras)
    d = boot(elf,v,0)
    keys(d,'F2 F3 7 F1 F2 F4 F6')
    assert copies(elf,v)==(extras[0][1],None,extras[1][1])
    c = Calc(elf,volume=Disk(v.blocks),ui=True)
    assert call(c,'f_unlink',SLOTS[2])==0
    v = Disk(c.volume.blocks)
    d = boot(elf,v,0)
    keys(d,'F2 F3 7 F1 F6')
    assert journal(elf,v)==(1,[(0,b'/',0)])
    assert copies(elf,v)[0]==extras[0][1]
    for path in RUNTIME_NAMES:
        parent, leaf = path.rsplit(b'/',1)
        if d.text('fm_path_buf') != parent+b'/':
            if d.text('fm_path_buf') != b'/':
                keys(d,'F6')
            if parent:
                select(d,parent[1:]);keys(d,'ENTER')
        select(d,leaf);keys(d,'F3 7 F2 F6')
    version, values=journal(elf,v)
    assert version==5 and len(values)==5, values
    # A nonexistent sixth digit cannot open anything or free a place;
    # trying to add a new folder when full must leave all five records.
    if d.text('fm_path_buf') != b'/':keys(d,'F6')
    select(d,COURSE[1:]);keys(d,'F3 7 6 F2 F6')
    assert journal(elf,v)==(version,values)
    print('PASS future version and unrelated name preserved; five places full without eviction')


def main():
    a=argparse.ArgumentParser(description=__doc__)
    a.add_argument('elf',type=Path)
    args=a.parse_args()
    for zh in (0,1):
        scenario(args.elf,zh)
    faults(args.elf)

if __name__=='__main__':main()
