"""Check focus, repeats, wrap, reversal and dirty rectangles against complete repaints.
Paired tests compare the actual LCD image, not just internal text or framebuffer.
"""
import argparse
import hashlib
import random
from desktop_panel import Desktop, Volume, listing, action_hint_neutral
MASK_ACTIONS=False


class Evidence:
    def __init__(self, elf, volume):
        self.d = Desktop(elf, volume)
        self.sha = hashlib.sha256()
        self.count = self.pixels = 0
        self.heap = 0

    def record(self, frame, offset):
        d = self.d
        self.sha.update(action_hint_neutral(frame,d) if MASK_ACTIONS else frame)
        self.count += 1
        self.pixels += d.cost[offset][1]
        self.heap = max(self.heap, d.c.read32(d.sym['heap']) - d.sym['__HEAP_START'])

    def step(self, key, **kw):
        self.record(self.d.verify(key, **kw), -2)

    def seq(self, keys):
        for k in keys.split():
            self.step(k)

    def done(self):
        d = self.d
        assert self.heap < 64 * 1024 and not d.volume.handles and not d.volume.dirs
        print('PASS', self.count, self.sha.hexdigest()[:16], 'pixels', self.pixels,
              'UI stack', d.stack, 'sampled break', self.heap, flush=True)
        return self.count, self.sha.digest(), self.pixels, d.stack, self.heap


def focus(elf):
    w = Evidence(elf, Volume())
    d = w.d
    # All 14 directed neighboring edges in the 3 by 2 launcher.
    start = {0: '', 1: 'RIGHT', 2: 'RIGHT RIGHT', 3: 'DOWN',
             4: 'DOWN RIGHT', 5: 'DOWN RIGHT RIGHT'}
    for loc, route in start.items():
        for key, delta in [('LEFT',-1), ('RIGHT',1), ('DOWN',3), ('UP',-3)]:
            w.seq('HOME ' + route)
            assert d.num('home_sel') == loc
            w.step(key)
            allowed = 0 <= loc + delta < 6 and (abs(delta) == 3 or (loc + delta)//3 == loc//3)
            assert d.num('home_sel') == (loc + delta if allowed else loc)
    # Multiple events before the next suspend boundary. Keep softkeys live.
    w.step('HOME RIGHT RIGHT DOWN LEFT LEFT RIGHT UP')
    assert d.num('home_sel') == 1
    w.step('HOME DOWN RIGHT RIGHT ENTER')
    assert d.num('curPage') == 4
    w.seq('RIGHT LEFT DOWN RIGHT RIGHT LEFT LEFT DOWN LEFT LEFT RIGHT RIGHT DOWN DOWN RIGHT LEFT DOWN DOWN')
    assert d.num('set_sel') == 6 and d.num('set_scroll') == 2
    w.step('UP')
    for i in range(9):
        if i in (1, 6):
            d.mv = 1100 if i == 1 else 0
        w.step('.', second=1)
    w.seq('ENTER F1 UP RIGHT PLUS MINUS F4 DOWN F2 F3 LEFT VIEWS')
    assert d.num('set_sel') == 5
    w.step('ENTER RIGHT ENTER')
    w.seq('DOWN UP UP UP UP UP UP HOME VIEWS HOME')
    assert d.num('curPage') == 0
    # Key repeat begins at 260ms; released events never move again.
    w.step('F5')
    for key, delta, hold, target in [('DOWN', 1, 'DOWN', 1), ('.', 259, 'DOWN', 1),
                                     ('.', 1, 'DOWN', 2), ('.', 54, 'DOWN', 2),
                                     ('.', 1, 'DOWN', 3), ('.', 600, None, 3)]:
        w.record(d.tick(key,delta=delta,hold=hold), -1)
        assert d.num('set_sel') == target
    w.step('HOME')
    return w.done()


def lists(elf):
    disk = Volume()
    w = Evidence(elf, disk)
    d = w.d
    rng = random.Random(3902)
    for n in [0, 1, 2, 4, 5, 6, 11, 31, 63, 64, 65, 127, 128, 129, 255, 256]:
        entries = []
        for i in range(n):
            # Collisions exercise stable ties; lengths uniquely identify rows.
            name = (b'n%03d' % (i % 13)) + [b'.TxT', b'.txt', b'.TXT'][i%3]
            if not i%7:
                name = bytes([0x81, 0x80+i%112]) + name
            entries.append((name, i * 16800001, bool(i%4 == 0)))
        rng.shuffle(entries)
        disk.folders[b'/'] = entries
        # Each size starts a fresh Files session. Active F2 deliberately
        # refreshes in place and restores the previously selected filename.
        w.step('HOME')
        w.step('F2')
        assert d.num('fm_sel') == d.num('fm_scroll') == 0
        expected = sorted(entries, key=lambda e:(not e[2], e[0].lower()))
        assert d.rows() == expected
        sel = 0
        for k in 'UP MINUS DOWN PLUS PLUS DOWN UP DOWN UP MINUS UP DOWN MINUS'.split():
            w.step(k)
            sel = max(0, min(n-1, sel + {'UP':-1,'DOWN':1,'PLUS':5,'MINUS':-5}[k]))
            assert d.num('fm_sel') == sel and 0 <= sel-d.num('fm_scroll') < 5
            assert d.rows() == expected
    w.step('HOME')
    assert d.num('fm_entries') == d.num('fm_name_arena') == d.num('fm_path_buf') == 0
    return w.done()


def viewer(elf):
    rng = random.Random(2672)
    disk = Volume()
    w = Evidence(elf, disk)
    d = w.d
    raw = bytes(rng.randrange(256) for _ in range(4160))
    docs = [b'', b'A', b' \n'*11, b'\r\n' * 12, b'\n'*4096,
            b'x'*4096, b'x'*4097, raw[:4095], raw, b'A'*40+b'\r\n'+b'B'*81+b'\n',
            b'\t Hello \x80 \x7f \x00\r\n' * 315,
            b''.join(b'.' * j + b'\n' for j in range(65)),
            b''.join(b'%' * (40+j) + b'\r\n' for j in range(26))]
    for i,doc in enumerate(docs):
        name = b'Letter\xef\xbe' + str(i).encode() + b'.txt'
        disk.folders[b'/'] = [(name,len(doc),False)]
        disk.files[b'/'+name] = doc
        w.step('F2')
        w.step('ENTER')
        assert disk.calls[-1] == ('file',b'/'+name)
        assert d.num('viewer_len') == min(len(doc),4096)
        visible = 10 if len(doc)>4096 else 11
        top, maximum = 0, max(0,d.num('viewer_line_count')-visible)
        for key in 'UP DOWN DOWN UP F3 F3 F2 PLUS MINUS F1 DOWN F3 UP DOWN'.split():
            w.step(key)
            stride = {'UP':-1,'DOWN':1,'F2':1-visible,'MINUS':1-visible,
                      'F3':visible-1,'PLUS':visible-1,'F1':-top}[key]
            top = min(max(0, top+stride),maximum)
            assert d.num('viewer_top') == top
        w.step('DOWN DOWN UP')
        w.step(('F6','LEFT','ON','BS')[i%4])
        assert d.num('viewer_buf') == d.num('viewer_line_ofs') == d.num('viewer_len') == 0
        w.step('HOME')
    return w.done()


def nested(elf):
    disk = Volume({b'/': [(b'\x81\x82 name',0,True)],
                   b'/\x81\x82 name/':[(b'abc.txt',5,False)]},
                  {b'/\x81\x82 name/abc.txt':b'Hello'})
    w = Evidence(elf,disk)
    d = w.d
    w.seq('F2 RIGHT ENTER F6 LEFT')
    assert disk.calls[-3:] == [('file', b'/\x81\x82 name/abc.txt'), ('dir',b'/'), ('end',b'/',2)]
    assert d.text('fm_path_buf') == b'/'
    disk.fail=0
    w.step('F2')
    assert d.text('fm_notice') == b'Unable to read folder'
    disk.fail=None
    w.step('ENTER')
    assert d.rows()==disk.folders[b'/']
    disk.fail='close'
    w.step('ENTER')
    assert d.text('fm_notice') == b'Unable to read folder'
    disk.fail=None
    w.step('VIEWS')
    w.step('HOME')
    return w.done()


def design(elf):
    d = Desktop(elf, Volume())
    def pair(frame,x,y):
        return frame[y*128+x//2]

    apps = d.verify('HOME')
    assert pair(apps,8,19) == 0xdd
    assert pair(apps,12,17) == 0x11
    moved = d.verify('RIGHT')
    assert pair(moved,8,19) == 0xee and pair(moved,136,19) == 0x11
    assert pair(moved,134,17) == pair(apps,134,17) == 0xbb
    shifted = d.verify('SH')
    assert pair(shifted,0,112) == 0xaa
    assert shifted[112*128:] == moved[112*128:]
    unshifted = d.verify('LEFT')
    assert pair(unshifted,0,112) == 0xaa

    settings = d.verify('F5')
    assert pair(settings,4,18) == 0x11 and pair(settings,6,18) == 0xdd
    for _ in range(5):
        settings = d.verify('DOWN')
    y = 16 + 16*(5-d.num('set_scroll'))
    assert pair(settings,4,y+2) == 0x11
    clock = d.verify('ENTER')
    assert pair(clock,4,y+2) == 0xff and pair(clock,184,y) == 0x11
    clock = d.verify('RIGHT')
    assert pair(clock,184,y) == 0xff and pair(clock,206,y) == 0x11
    d.verify('.',second=1)
    clock_pixels = d.cost[-2][1]
    assert 0 < clock_pixels < 256*15
    done = d.verify('F5')
    assert pair(done,4,y+2) == 0x11
    assert pair(done,188,126) == 0xee and pair(done,188,112) == 0x11
    # Identical long prefixes must not conceal different filename suffixes.
    prefix = b'A'*120
    files = Desktop(elf,Volume({b'/':[(prefix+b'one.py',1,False),
                                     (prefix+b'two.py',1,False)]}))
    listing_frame = files.verify('F2 DOWN DOWN') # second DOWN stays on the bottom
    # Focus is on row 1. Compare the ink shape rather than background colour.
    def filename_ink(y):
        return bytes((((b>>4) < 8) << 1) | ((b&15) < 8)
                     for line in range(y,y+12)
                     for b in listing_frame[line*128+14:line*128+115])
    assert filename_ink(30) != filename_ink(46)
    print('PASS design: Apps, Set, Clock, SHIFT geometry; clock tick',clock_pixels,'pixels')


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('elf')
    ap.add_argument('--baseline')
    ap.add_argument('--design',action='store_true')
    ap.add_argument('--preview-bookmarks',action='store_true',
                    help='require the reduced R4 heap on the dense viewer route')
    ap.add_argument('--actions',action='store_true',help='compare with R5; allow only Files action hint and 8 B path allocation')
    args = ap.parse_args()
    MASK_ACTIONS=args.actions
    if args.design:
        design(args.elf)
    for case in (focus, lists, viewer, nested):
        print(case.__name__,flush=True)
        data = case(args.elf)
        if args.baseline:
            before = case(args.baseline)
            if args.actions:
                assert data[:3]==before[:3],(data,before)
                # The path allocation has one additional ARM pointer,
                # malloc rounds to the next 8-byte size class.
                assert before[4] <= data[4] <= before[4]+8,(data,before)
            elif args.preview_bookmarks and case is viewer:
                # Same 247 frames, disk calls and transmitted pixels. The R4
                # sparse source bookmarks intentionally cut the peak heap break.
                assert data[:3] == before[:3] and data[0] == 247, (data,before)
                assert (before[4],data[4]) == (22108,13904), (data,before)
            else:
                assert data[0] == before[0] and data[4] == before[4], (data,before)
            assert data[3] <= before[3]+192
            if not args.design:
                assert data[1] == before[1], (data,before)
            if args.design:
                # Each ELF is independently compared with a complete repaint.
                # The baseline checksum intentionally differs for the new style.
                assert data[2] <= before[2], (data,before)
            elif case != nested:
                assert data[2] < before[2]
