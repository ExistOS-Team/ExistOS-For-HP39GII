"""Run linked FTL and MTD workers against a RAM medium. No device access.

PYTHONPATH=build/arm-sim python3 -B tests/arm/loader_flash.py before.elf after.elf
Optional --trace DIRECTORY uses an io.txt / payload.bin file-level capture.
Queues are serialized and the peripheral and its interrupts are replaced.
Read commands are counted, not timed; this is not a power-loss test.
"""
from collections import Counter
from pathlib import Path
import argparse
import struct

from elftools.elf.elffile import ELFFile
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_CODE
from unicorn.arm_const import (UC_CPU_ARM_926, UC_ARM_REG_R0 as R, UC_ARM_REG_SP as SP,
                              UC_ARM_REG_LR as LR, UC_ARM_REG_PC as PC)

PAGE, SPARE, BUF, TEMP, END = 2048, 0x81000, 0x82000, 0x83000, 0x9fff0
BLANK = b'\xff' * PAGE


def words(*items):
    return struct.pack('<' + 'I' * len(items), *items)


class Medium:
    def __init__(self, path):
        u = self.u = Uc(UC_ARCH_ARM, UC_MODE_ARM)
        u.ctl_set_cpu_model(UC_CPU_ARM_926)
        u.mem_map(0, 0xa0000)
        with path.open('rb') as f:
            elf = ELFFile(f)
            self.sym = {s.name: s['st_value'] for s in elf.get_section_by_name('.symtab').iter_symbols()}
            source = None
            for s in elf.get_section_by_name('.symtab').iter_symbols():
                if s['st_info']['type'] == 'STT_FILE':
                    source = s.name
                if source == 'mtd_up.c' and s.name == 'ECCResult':
                    self.ecc = s['st_value']
            for seg in elf.iter_segments():
                if seg['p_type'] == 'PT_LOAD':
                    u.mem_write(seg['p_vaddr'], seg.data())
        self.disk, self.requests, self.notified = {}, {}, {}
        self.events, self.counts = [], Counter()
        self.fault = self.timeouts = 0
        self.stack = Counter()
        for op in ('xQueueGenericCreate xQueueGenericSend xQueueReceive xQueueSemaphoreTake '
                   'xTaskGetCurrentTaskHandle xTaskGenericNotifyStateClear xTaskGenericNotify '
                   'xTaskGenericNotifyWait pvPortMalloc vPortFree printf iprintf puts portMTDDeviceInit '
                   'portMTDReadPage portMTDGetMetaData portMTDWritePageMeta portMTDWritePage '
                   'portMTDEraseBlock portMTDReset').split():
            if op in ('printf','iprintf','puts') and op not in self.sym:
                continue  # The compact emitter or newlib may use different aliases.
            addr = self.sym[op] & ~1
            u.hook_add(UC_HOOK_CODE, self.handle, op, begin=addr, end=addr)
        self.call('MTD_DeviceInit')
        assert self.call('FTL_init') == 0xffffffff  # actually blank

    def handle(self, u, pc, size, op):
        a, b, c, d = (u.reg_read(R+i) for i in range(4))
        ret = 1
        if op == 'xQueueGenericCreate':
            ret = b or 1  # 36/20 bytes: MTD/FTL; binary completion: 1
        elif op == 'xTaskGetCurrentTaskHandle':
            ret = self.task
        elif op == 'xQueueGenericSend':
            assert a in (36, 20) and a not in self.requests
            self.requests[a] = bytes(u.mem_read(b, a))
        elif op == 'xQueueReceive':
            if a not in self.requests:
                self.pause = 'idle'
                u.emu_stop()
                return
            u.mem_write(b, self.requests.pop(a))
        elif op == 'xTaskGenericNotifyWait':
            self.pause = d
            u.emu_stop()
            return
        elif op == 'xTaskGenericNotify':
            assert a not in self.notified
            self.notified[a] = c
        elif op == 'xQueueSemaphoreTake':
            ret = int(bool(b))
            if b and self.timeouts:
                self.timeouts -= 1
                ret = 0
        elif op == 'pvPortMalloc':
            assert a <= PAGE
            ret = TEMP
        elif op == 'portMTDDeviceInit':
            u.mem_write(a, words(PAGE, 64, 128, 64, 19, 1024))
        elif op == 'portMTDGetMetaData':
            ret = SPARE
        elif op == 'portMTDReset':
            self.counts['reset'] += 1
        elif op == 'portMTDReadPage':
            assert a < 65536
            self.counts['read'] += 1
            data, spare = self.disk.get(a, (BLANK, BLANK[:19]))
            if b:
                u.mem_write(b, data)
            u.mem_write(SPARE, spare)
            status = self.fault or (0 if a in self.disk else 0x0f0f0f0f)
            u.mem_write(self.ecc, words(status))
            self.fault = 0
        elif op in ('portMTDWritePageMeta', 'portMTDWritePage'):
            assert a < 65536 and a not in self.disk
            spare = bytes(u.mem_read(c, 19)) if op.endswith('Meta') else BLANK[:19]
            self.disk[a] = (bytes(u.mem_read(b, PAGE)), spare)
            self.events.append((a, self.disk[a]))
            u.mem_write(self.ecc, words(0))
        elif op == 'portMTDEraseBlock':
            assert a < 1024
            self.events.append((a, None))
            for p in range(a*64, (a+1)*64):
                self.disk.pop(p, None)
            u.mem_write(self.ecc, words(0))
        u.reg_write(R, ret)
        u.reg_write(PC, u.reg_read(LR))

    def call(self, name, *args):
        task = {'MTD_Task': 36, 'FTL_task': 20}.get(name, 2)
        u = self.u
        top = 0x90000 + task * 1024
        u.mem_write(top-2048, b'\xa7' * 2048)
        u.reg_write(SP, top)
        u.reg_write(LR, END)
        for i, x in enumerate(args):
            u.reg_write(R+i, x)
        start = self.sym[name]
        while True:
            self.task, self.pause = task, None
            u.emu_start(start, END)
            if self.pause in (None, 'idle'):
                assert self.pause == 'idle' or u.reg_read(PC) == END
                water = len(bytes(u.mem_read(top-2048, 2048)).lstrip(b'\xa7'))
                self.stack[task] = max(self.stack[task], water)
                return u.reg_read(R)
            ptr = self.pause
            ctx = u.context_save()
            assert len(self.requests) == 1
            self.call('MTD_Task' if 36 in self.requests else 'FTL_task')
            u.context_restore(ctx)
            u.mem_write(ptr, words(self.notified.pop(task)))
            u.reg_write(R, 1)
            start = u.reg_read(LR)

    def sector(self, mode, lba, value, align=0):
        address = BUF + align
        if mode == 'w':
            self.u.mem_write(address, value)
        sector = 4096 + lba  # LLAPI offset
        if mode == 's':
            status = self.call('FTL_Sync')
        elif mode == 't':
            status = self.call('FTL_TrimSector', sector)
        else:
            status = self.call('FTL_ReadSector' if mode == 'r' else 'FTL_WriteSector',
                               sector, 1, address)
        assert status == 0, (mode, lba, status)
        if mode == 'r':
            assert self.u.mem_read(address, PAGE) == value, (mode, lba)


def run(path, trace):
    m, expected, result = Medium(path), {}, {}
    def mark(phase):
        result[phase] = m.counts['read']
        m.counts.clear()
    mark('resume')
    if trace:
        data = (trace/'payload.bin').read_bytes()
        assert len(data) % PAGE == 0
        phase = None
        for line in (trace/'io.txt').read_text().splitlines():
            mode, *args = line.split()
            if mode == 'p':
                if phase:
                    mark(phase)
                phase = args[0]
                if phase.startswith(('restore-', 'python', 'final')):
                    assert m.call('FTL_MapInit') == 0
                continue
            lba, tag, align = (list(map(int, args))+[0, 0, 0])[:3]
            buf = data[tag*PAGE:(tag+1)*PAGE]
            m.sector(mode, lba, buf, align)
            if mode in ('w', 't'):
                expected[lba] = buf if mode == 'w' else BLANK
        mark(phase)
    else:
        for i in range(190):
            lba = (i*43) % 190
            expected[lba] = words(lba) * 512
            m.sector('w', lba, expected[lba])
        m.sector('s', 0, None)
        assert m.call('FTL_MapInit') == 0
        mark('populate')
    for phase, seq in [('scan205', range(205)), ('alternate', [0, 32] * 64)]:
        for lba in seq:
            m.sector('r', lba, expected.get(lba, BLANK))
        mark(phase)
    print(path.name, result, 'writes+erases', len(m.events), 'stack', dict(m.stack), flush=True)
    assert m.stack[20] <= 1296 and m.stack[36] <= 1040
    return m, result


def controls(m):
    """Exercise the worker boundary, including error/empty/timeout paths."""
    page = 32001
    value = bytes(range(256)) * 8
    for n in range(page, page+12):
        m.disk[n] = (value, BLANK[:19])

    def read(n, extra=1, status=0, off=20):
        old = m.counts['read']
        m.u.mem_write(BUF, b'\x5a' * 134)
        assert m.call('MTD_ReadFtlMeta', n, off, BUF+1) == status
        assert m.counts['read'] - old == extra, (n, extra, old, m.counts)
        buf = bytes(m.u.mem_read(BUF, 134))
        assert buf[0] == buf[-1] == 0x5a
        if status == 0:
            assert buf[1:-1] == m.disk[n][0][off:off+132]

    read(page)
    read(page+1)
    read(page, 0)
    read(page, off=152)              # same physical page, different slice
    read(page+1, 0)
    old = m.counts['read']
    assert m.call('MTD_ReadPhyPage', page+1, 20, 132, BUF) == 0
    assert m.counts['read'] == old + 1  # raw callers never consult slice FIFO
    for k, (err, status) in enumerate([(1, 0), (14, 0xffffffff), (0x0f0f0f0f, 1)]):
        m.fault = err
        read(page+5+k, status=status)
        read(page)                  # preceding slice no longer cached
        read(page+5+k)
    m.timeouts = 1
    read(page+3, 2)
    read(page)
    read(page+3)
    m.timeouts = 6
    read(page+4, 6, 0xffffffff)
    assert m.counts['reset'] == 7
    read(page)
    read(page+1)
    assert m.call('MTD_VerifyPhyPage', page, BUF, 0, 0) == 0xffffffff
    read(page)
    assert m.call('MTD_ErasePhyBlock', page//64) == 0
    read(page, status=1)
    m.u.mem_write(BUF, value[::-1])
    assert m.call('MTD_WritePhyPage', page, BUF) == 0
    read(page)
    for n in range(page+1, page+10):
        m.disk[n] = (value, BLANK[:19])
        read(n)
    read(page)                      # FIFO evicted the oldest entry
    assert not m.requests and not m.notified
    print('PASS metadata scope, invalidation, ECC, erased pages, retries, raw replacement')


def remount(path):
    """No timing model. Exercise sync/reload and keep adjacent display/USB bytes live."""
    m = Medium(path)
    sym = m.sym
    assert sym['__HEAP_START'] == 0x76000
    guards = [(sym['_dcd_data'],768), (sym['secondStrip'],520)]
    if 'ftl_meta' in sym:
        tail = sym['ftl_meta'] + 956
        assert sym['_dcd_data'] + 768 == sym['secondStrip']
        assert sym['__HEAP_START'] - tail == 88
        guards.append((tail,88))
    expected = {}
    for i in range(32):
        marker = bytes([i+1])
        for addr, size in guards:
            m.u.mem_write(addr,marker*size)
        for j in range(6):
            lba = (i*5+j)%17
            trim = j==4 and i%3==1
            expected[lba] = BLANK if trim else words(i,lba,j,0xfefdfcfb)*128
            m.sector('t' if trim else 'w',lba,expected[lba],j%4)
        m.sector('s',0,None)
        assert m.call('FTL_MapInit') == 0
        for lba in range(17):
            m.sector('r',lba,expected.get(lba,BLANK),lba%4)
        assert not m.requests and not m.notified
        for addr, size in guards:
            assert bytes(m.u.mem_read(addr,size)) == marker*size,(i,hex(addr))
    assert m.stack[20] <= 1296 and m.stack[36] <= 1040
    print('PASS 32 save/sync/remount cycles, 544 reads, adjacent spans',guards,
          'stack',dict(m.stack),'mutations',len(m.events))
    return m


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('base', type=Path)
    ap.add_argument('candidate', type=Path)
    ap.add_argument('--trace', type=Path)
    ap.add_argument('--remount', action='store_true', help='32 repeated saves and reloads per loader')
    cfg = ap.parse_args()
    if cfg.remount:
        a,b = remount(cfg.base),remount(cfg.candidate)
        assert a.events==b.events and a.disk==b.disk
    a, before = run(cfg.base, cfg.trace)
    b, after = run(cfg.candidate, cfg.trace)
    assert a.events == b.events and a.disk == b.disk
    assert sum(after.values()) < sum(before.values())
    assert after['scan205'] < before['scan205']
    controls(b)
    print('PASS linked flash replay')
