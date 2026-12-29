"""Replay the linked UI_Task, desktop FIFO and redraws with in-memory FatFs.
Only the device services are modeled. No USB, DMA, flash or time estimates.
"""
import random
import struct

from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_R0, UC_ARM_REG_SP
from calc import Calc, SP, RETURN, word
from keypad import KEYS
from fatfs import FatFs, filinfo_bytes


def string(u, p, limit=766):
    # A valid NUL-terminated path may live near a mapped page boundary.
    # Stop fetching after the terminator instead of reading max bytes
    # irrespective of the linked object's actual placement.
    out=bytearray()
    while len(out)<limit:
        at=p+len(out); n=min(limit-len(out),64,4096-(at&4095))
        block=bytes(u.mem_read(at,n)); end=block.find(b'\0')
        if end>=0: return bytes(out)+block[:end]
        out+=block
    return bytes(out)



class Volume(FatFs):
    def __init__(self, folders=None, files=None):
        super().__init__(files)
        self.folders = folders or {b'/': []}
        self.dirs = {}
        self.calls = []
        self.fail = None
        self.short = None

    def install(self, c):
        super().install(c)
        for op in ('f_opendir', 'f_readdir', 'f_closedir', 'f_stat'):
            a = c.sym[op]
            c.u.mem_write(a & ~1, bytes.fromhex('7047' if a & 1 else '1eff2fe1'))
            self.functions[a & ~1] = op
            c.u.hook_add(UC_HOOK_CODE, self.call, begin=a & ~1, end=a & ~1)

    def call(self, u, addr, size, data):
        op = self.functions[addr]
        handle, ptr, count, actual = (u.reg_read(UC_ARM_REG_R0 + i) for i in range(4))
        err = 0
        if op == 'f_opendir':
            path = string(u, ptr, 2048)
            self.calls.append(('dir', path))
            assert handle not in self.dirs
            if path not in self.folders:
                err = 5
            else:
                self.dirs[handle] = [path, 0]
        elif op == 'f_readdir':
            path, pos = self.dirs[handle]
            items = self.folders[path]
            if self.fail == pos:
                err = 1
            else:
                name, length, folder = items[pos] if pos < len(items) else (b'', 0, False)
                u.mem_write(ptr, filinfo_bytes(self.calc, name, length, 16 if folder else 0))
                self.dirs[handle][1] += 1
        elif op == 'f_closedir':
            path, pos = self.dirs.pop(handle)
            self.calls.append(('end', path, pos))
            if self.fail == 'close':
                err = 1
        elif op == 'f_stat':
            path = string(u, handle, 2048)
            parent, name = path.rsplit(b'/',1)
            rows = self.folders.get(parent+b'/', [])
            self.calls.append(('stat', path))
            hit = next((r for r in rows if r[0]==name), None)
            if hit is None:
                err = 4
            elif ptr:
                name,length,folder = hit
                u.mem_write(ptr,filinfo_bytes(self.calc,name,length,16 if folder else 0))
        elif op == 'f_open' and count == 1 and not string(u, ptr).startswith(b'/existos_config.'):
            path = string(u, ptr, 2048)
            self.calls.append(('file', path))
            assert handle not in self.handles
            if path in self.files:
                self.handles[handle] = [path, 0, count]
                u.mem_write(handle + 12, word(len(self.files[path])))
            else:
                err = 4
        else:
            if op == 'f_read' and self.short is not None and isinstance(self.handles[handle][0], bytes):
                u.reg_write(UC_ARM_REG_R0 + 2, min(count, self.short))
            return super().call(u, addr, size, data)
        u.reg_write(UC_ARM_REG_R0, err)


class Desktop:
    def __init__(self, elf, volume, counter=None):
        self.volume = volume
        c = self.c = Calc(elf, volume=volume, ui=True)
        self.u, self.sym = u, sym = c.u, c.sym
        self.framebuffer = sym['g_ui_framebuffer']
        self.panel = bytearray([0x5a]) * (128 * 127)
        self.boxes, self.events = [], []
        self.ms = 1
        self.sec = 6 * 3600 + 59 * 60 + 55
        self.boot = True
        self.mv = 1380
        self.held = None

        def stub(name, fun=lambda: 0):
            a = sym[name]
            u.mem_write(a & ~1, bytes.fromhex('7047' if a & 1 else '1eff2fe1'))
            def call(cpu, address, size, data):
                value = fun()
                if value is not None:
                    cpu.reg_write(UC_ARM_REG_R0, int(value))
            u.hook_add(UC_HOOK_CODE, call, begin=a & ~1, end=a & ~1)

        for n in ('xTaskGetSchedulerState', 'll_flash_sync', 'll_disp_set_contrast',
                  'll_charge_enable', 'll_disp_set_indicator',
                  'll_get_core_temp', 'll_get_cur_freq', 'll_mem_comprate', 'll_mem_phy_info'):
            stub(n)
        self.power_modes = []
        stub('ll_cpu_slowdown_enable', lambda: self.power_modes.append(u.reg_read(UC_ARM_REG_R0)))
        stub('xQueueCreateMutexStatic', lambda: 1)
        stub('ll_get_time_ms', lambda: self.ms)
        stub('ll_rtc_get_sec', lambda: self.sec)
        self.rtc_diag = 0xffffffff
        self.rtc_pre = 0xffffffff
        if 'll_rtc_pre' in sym:
            stub('ll_rtc_pre', lambda: self.rtc_pre)
        if 'll_rtc_diag' in sym:
            stub('ll_rtc_diag', lambda: self.rtc_diag)
        stub('ll_rtc_set_sec', lambda: setattr(self, 'sec', u.reg_read(UC_ARM_REG_R0)))
        stub('ll_get_bat_voltage', lambda: self.mv)
        stub('ll_disp_put_area_4bpp', self.transfer)
        stub('ll_vm_is_key_down', lambda: self.boot or self.held == u.reg_read(UC_ARM_REG_R0))
        stub('ll_vm_pop_key', lambda: self.events.pop(0) if self.events else 0xffffffff)
        stub('SystemUICheckSuspendPoint', self.boundary)
        self.counter = counter(c) if counter else None
        u.ctl_flush_tb()
        u.mem_write(SP - 128 - 4096, b'\xa5' * 4096)
        u.reg_write(UC_ARM_REG_SP, SP - 128)
        u.reg_write(UC_ARM_REG_LR, RETURN)
        u.reg_write(UC_ARM_REG_R0, 0)
        self.wait(sym['UI_Task'])
        assert self.num('curPage') == 0 and self.boxes and not volume.handles
        self.boot = False
        self.cost = []

    def num(self, name):
        if name=='viewer_line_ofs' and '_ZL12viewer_marks' in self.sym:
            name='viewer_marks' # legacy tests of the released index pointer
        addr = self.sym['_ZL' + str(len(name)) + name]
        if name == 'fm_count' and '_ZL8fm_extra' in self.sym:
            return int.from_bytes(self.u.mem_read(addr, 2), 'little')
        if name in ('fm_extra', 'viewer_active', 'clock_edit_mode'):
            return self.u.mem_read(addr, 1)[0]
        return self.c.read32(addr)

    def text(self, name):
        p = self.num(name)
        return string(self.u, p) if p else b''

    def rows(self):
        entries = self.num('fm_entries')
        rows = []
        for i in range(self.num('fm_count')):
            p, length, folder = struct.unpack('<II?3x', self.u.mem_read(entries + 12 * i, 12))
            rows.append((string(self.u, p), length, folder))
        return rows

    def boundary(self):
        self.stopped = True
        self.u.emu_stop()

    def transfer(self):
        u = self.u
        buf, x0, y0, x1 = [u.reg_read(UC_ARM_REG_R0 + i) for i in range(4)]
        y1 = self.c.read32(u.reg_read(UC_ARM_REG_SP))
        assert buf == self.framebuffer and 0 <= x0 <= x1 < 256 and 0 <= y0 <= y1 < 127
        self.boxes.append((x0, y0, x1, y1))
        raw = u.mem_read(buf, len(self.panel))
        for row in range(y0, y1 + 1):
            a, b = 128 * row + (x0 >> 1), 128 * row + (x1 >> 1) + 1
            if x0 & 1:
                self.panel[a] = (self.panel[a] & 240) | (raw[a] & 15)
                a += 1
            if not x1 & 1:
                b -= 1
                self.panel[b] = (self.panel[b] & 15) | (raw[b] & 240)
            self.panel[a:b] = raw[a:b]

    def wait(self, pc):
        self.stopped = False
        self.u.emu_start(pc, RETURN, timeout=15_000_000)
        assert self.stopped and not self.events
        assert not self.volume.handles
        if self.volume.dirs:
            # Only cooperative full-directory Finder may own a live DIR
            # across ticks; the ordinary cached list and every other legacy
            # route retain the original no-open-handles invariant.
            assert getattr(self.volume,'allow_stream',False)
            assert self.num('curPage')==1 and self.u.mem_read(self.sym['_ZL11viewer_name'],1)==b'\1'
            path=self.num('fm_path_buf')
            stream=self.c.read32(path-8) # ARM FilePath: actions, stream, finderFocus, path
            assert stream and self.u.mem_read(stream,1)==b'\1' and self.u.mem_read(stream+2,1)==b'\1'
            assert set(self.volume.dirs)=={stream+4} # live DIR member (short enums in production ARM ABI)
        assert self.panel == self.u.mem_read(self.framebuffer, len(self.panel)), self.boxes
        self.stack = len(self.u.mem_read(SP - 128 - 4096, 4096).lstrip(b'\xa5'))
        assert 0 < self.stack < 3500, self.stack

    def tick(self, key='.', *, delta=10, second=0, refresh=False, hold=None):
        self.ms = (self.ms + delta) & 0xffffffff
        self.sec = (self.sec + second) & 0xffffffff
        self.boxes.clear()
        if refresh:
            self.u.mem_write(self.sym['UIForceRefresh'], b'\1')
        self.held = None if hold is None else KEYS[hold]
        for k in key.split():
            if k != '.':
                self.events.append(KEYS[k] | 0x10000)
                if k != hold:
                    self.events.append(KEYS[k])
        if self.counter:
            t0 = self.counter.marker()
        self.wait(self.u.reg_read(UC_ARM_REG_LR))
        pixels = sum((x1 - x0 + 1) * (y1 - y0 + 1) for x0, y0, x1, y1 in self.boxes)
        self.cost.append((key, pixels, self.counter.since(t0) if self.counter else None))
        return bytes(self.panel)

    def verify(self, key='.', **kw):
        before = self.tick(key, **kw)
        state = (self.num('curPage'), self.num('fm_sel'), self.num('fm_scroll'), self.num('viewer_top'))
        after = self.tick(refresh=True, delta=0)
        assert state == (self.num('curPage'), self.num('fm_sel'), self.num('fm_scroll'), self.num('viewer_top'))
        if before != after:
            diff = [(i % 128, i // 128) for i, (a, b) in enumerate(zip(before, after)) if a != b]
            raise AssertionError((key, state, len(diff), diff[:10], diff[-10:]))
        return before


def action_hint_neutral(panel,d):
    """Mask only the reserved right part of a normal Files breadcrumb."""
    if d.num('curPage')!=1 or d.num('viewer_active') or (d.num('fm_count') and d.text('fm_notice')):
        return bytes(panel)
    count=str(d.num('fm_count'))+('+' if d.num('fm_extra') else '')+' items'
    right=247-6*len(count)
    left=right-126
    result=bytearray(panel)
    for y in range(17,25):
        a,b=y*128+left//2,y*128+(right+1)//2
        result[a:b]=b'\0'*(b-a)
    return bytes(result)


def listing(size=64, order='shuffled'):
    items = [(b'File%03d.txt' % i, i**3, False) for i in range(size)]
    if order == 'shuffled':
        random.Random(39).shuffle(items)
    elif order == 'reverse':
        items.reverse()
    return items
