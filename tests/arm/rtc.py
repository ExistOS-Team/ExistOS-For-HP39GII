"""Linked ARM926 RTC, fast SWI and optional desktop replay, no device I/O.

PYTHONPATH=build/arm-sim python3 -B tests/arm/rtc.py build/OSLoader/rom.elf \
    --system build/System/sys.elf

STMP3770 1.04 §19.1: separate 24 MHz ms and selectable 1 Hz counter.
DIGCTL advances by a synthetic 250 us per read; this cannot prove retention,
real oscillator startup, interrupt timing, or power consumption.
"""
import argparse
from pathlib import Path

from elftools.elf.elffile import ELFFile
from unicorn import (Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_CODE,
                     UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE)
from unicorn.arm_const import (UC_CPU_ARM_926, UC_ARM_REG_LR, UC_ARM_REG_R0,
                               UC_ARM_REG_SP, UC_ARM_REG_PC, UC_ARM_REG_CPSR)

BASE, US = 0x8005c000, 0x8001c0c0
POWER_STS = 0x800440b0
PRE_VALID, PRE_ZERO, PRE_LOST, PRE_COLD = (1 << i for i in range(18,22))
CTRL, STATUS, MS, SEC, P0 = (BASE+i for i in (0, 0x10, 0x20, 0x30, 0x60))
CHARGE, PWD, RESET = 0x80044034, 0x800440e0, 0x800400f0
NEW, STALE, XTAL, ALT = 0x8000, 0x800000, 1 << 27, 1 << 28
SRC, X24, X32, RATE, BIAS, LOCK, AUTO = 1, 16, 32, 64, 0xc000, 65536, 131072
GATE, RESET_RTC = 1 << 30, 1 << 31
FORCE, ERR, BUSY = 32, 1 << 29, 1 << 30
GOOD, BAD = SRC | X32, LOCK | AUTO | RATE | BIAS
U32, RETURN, FRAME = 0xffffffff, 0x78000, 0x79000
INITIAL = 1234567890


def word(n):
    return (n & U32).to_bytes(4, 'little')


class Board:
    def __init__(self, loader):
        u = self.u = Uc(UC_ARCH_ARM, UC_MODE_ARM)
        u.ctl_set_cpu_model(UC_CPU_ARM_926)
        u.mem_map(0, 0x80000)
        u.mem_map(0x80000000, 0x60000)
        u.mem_map(0x8007c000, 0x1000)
        with loader.open('rb') as src:
            elf = ELFFile(src)
            for seg in elf.iter_segments():
                if seg['p_type'] == 'PT_LOAD' and seg['p_filesz']:
                    u.mem_write(seg['p_vaddr'], seg.data())
            self.sym = {s.name: s['st_value'] for s in elf.get_section_by_name('.symtab').iter_symbols()}
        u.hook_add(UC_HOOK_MEM_READ, self.read, begin=US, end=US)
        u.hook_add(UC_HOOK_MEM_READ, self.read, begin=BASE, end=BASE+255)
        u.hook_add(UC_HOOK_MEM_WRITE, self.write, begin=0x80040000, end=BASE+255)
        u.hook_add(UC_HOOK_MEM_WRITE, self.write, begin=0x8007c000, end=0x8007c0ff)

    def get(self, addr):
        return int.from_bytes(self.u.mem_read(addr, 4), 'little')

    def put(self, addr, value):
        self.u.mem_write(addr, word(value))

    def setup(self, p0=0, stat=0, *, ctrl=0, start=0, stall=None, delay=500,
              copy_delay=3000, ignore=None, ignore_shadow=False, sec=INITIAL, master=None):
        self.now = self.msec = self.fraction = 0
        self.start, self.stall, self.delay = start, stall, delay
        self.copy_delay, self.ignore, self.ignore_shadow = copy_delay, ignore, ignore_shadow
        self.writes, self.samples = [], []
        self.resets = 0
        self.reset_ack = True
        self.reset_copy_delay = None
        self.pending = self.release = self.cut = None
        self.analog, self.seconds = master or (p0, sec)
        for reg, val in ((CTRL, ctrl), (STATUS, stat), (SEC, sec), (P0, p0)):
            self.put(reg, val)
        if self.get(0x80040020) == 0:
            self.put(0x80040020, 1 | (1 << 16))
        if 'g_pwr_shutting_down' in self.sym:
            self.u.mem_write(self.sym['g_pwr_shutting_down'], b'\x00')

    def advance(self, us):
        old = self.now
        self.now += us
        self.msec += us  # digital counter always runs off 24 MHz, NOT the mux
        self.put(US, 0xffff8000 + self.now)
        if self.analog & SRC:
            us = max(0, self.now - max(old, self.start)) if self.analog & X32 else 0
        ticks, self.fraction = divmod(self.fraction + us, 1000000)
        self.seconds = (self.seconds + ticks) & U32
        self.put(SEC, self.get(SEC) + ticks)
        st = self.get(STATUS)
        if self.pending and self.now >= self.pending[0]:
            _, reg, value = self.pending
            if reg == SEC:
                self.seconds = value
            else:
                self.analog = value
                if self.ignore_shadow:
                    self.put(P0,value)
            self.pending = None
            st &= ~NEW
        if self.release and self.now >= self.release:
            self.put(P0, self.analog)
            self.put(SEC, self.seconds)
            st &= ~0xff0000
            self.release = None
        self.put(STATUS, st)

    def read(self, u, access, addr, size, val, data):
        if addr == US:
            self.advance(250)
        elif addr == MS:
            self.put(MS, 0xfffffffe + self.msec // 1000)
            self.samples.append((self.now, self.get(MS), self.get(P0)))
        elif addr == SEC:
            assert not self.get(STATUS) & (NEW | STALE) and not self.get(CTRL) & (GATE | RESET_RTC), (
                'busy seconds read', hex(addr), self.now)
        elif addr == P0:
            assert not self.get(STATUS) & 0x01ff00 and not self.get(CTRL) & (GATE | RESET_RTC), (
                'busy P0 read', hex(addr), self.now)

    def write(self, u, access, addr, size, val, data):
        assert size == 4
        if 0x8007c000 <= addr < 0x8007c100:
            reg, alias = addr & ~15, addr & 15
            cur = self.get(reg)
            nxt = val if alias == 0 else cur | val if alias == 4 else cur & ~val if alias == 8 else cur ^ val
            self.put(reg, nxt)
            return
        if addr in (0x80040000, 0x80040004, 0x80040008, 0x8004000c):
            cur = self.get(0x80040000)
            nxt = val if addr == 0x80040000 else cur | val if addr == 0x80040004 else cur & ~val if addr == 0x80040008 else cur ^ val
            self.put(0x80040000, nxt)
            return
        if addr in (0x80044030, 0x80044034, 0x80044038, 0x8004403c):
            cur = self.get(0x80044030)
            nxt = val if addr == 0x80044030 else cur | val if addr == 0x80044034 else cur & ~val if addr == 0x80044038 else cur ^ val
            self.put(0x80044030, nxt)
            return
        if addr in (0x80044000, 0x80044004, 0x80044008, 0x8004400c):
            cur = self.get(0x80044000)
            nxt = val if addr == 0x80044000 else cur | val if addr == 0x80044004 else cur & ~val if addr == 0x80044008 else cur ^ val
            self.put(0x80044000, nxt)
            return
        if addr in (0x80044010, 0x80044014, 0x80044018, 0x8004401c):
            cur = self.get(0x80044010)
            nxt = val if addr == 0x80044010 else cur | val if addr == 0x80044014 else cur & ~val if addr == 0x80044018 else cur ^ val
            self.put(0x80044010, nxt)
            return
        if addr in (0x80044040, 0x80044050, 0x80044060):
            self.put(addr, val)
            return
        if addr in (0x80040020, 0x80040024, 0x80040028, 0x8004002c):
            assert addr != 0x80040020, ('non-atomic write to HW_CLKCTRL_CPU', hex(addr), hex(val))
            cur = self.get(0x80040020)
            nxt = (cur | val) if addr == 0x80040024 else (cur & ~val) if addr == 0x80040028 else (cur ^ val)
            self.put(0x80040020, nxt)
            return
        if addr in (PWD, RESET):
            assert val == (0x3e770001 if addr == PWD else 2)
            assert not self.get(STATUS) & (NEW | STALE)
            self.cut = addr
            u.emu_stop()
            return
        if addr == CTRL+4 and val == RESET_RTC:
            assert not self.get(CTRL) & (GATE | RESET_RTC | 0x53)
            assert not self.get(STATUS) & 0xff00 and self.pending is None
            assert self.get(STATUS) & 0xff0000
            self.resets += 1
            self.put(CTRL, RESET_RTC | (GATE if self.reset_ack else 0))
            self.release = None
            self.msec = 0
            return
        if addr == CTRL+8:
            assert not (val & ~((1 << 30) | (1 << 31) | 0x1F))
            if val == GATE and self.resets and self.reset_ack:
                self.put(STATUS, self.get(STATUS) | 0xff0000)
                if self.reset_copy_delay:
                    self.release = self.now + self.reset_copy_delay
            self.put(CTRL, self.get(CTRL) & ~val)
            return
        assert not self.get(STATUS) & 0xff00, ('write over NEW', hex(addr), self.now)
        self.writes.append((addr, val, self.now))
        if addr == CTRL+4:
            assert val == FORCE
            self.put(STATUS, self.get(STATUS) | 0xff0000)
            if self.copy_delay:
                self.release = self.now + self.copy_delay
            return
        assert not self.get(STATUS) & 0xff0000
        assert addr in (P0+4, P0+8, SEC), ('unexpected write', hex(addr))
        reg, value = SEC, val
        if addr != SEC:
            reg = P0
            value = self.get(P0) | val if addr == P0+4 else self.get(P0) & ~val
            self.put(P0, value)
        if (addr,val) == self.ignore:
            value = self.analog if reg == P0 else self.seconds
        self.put(STATUS, self.get(STATUS) | NEW)
        if self.stall != (addr, val):
            delay = self.delay.get((addr, val), 500) if isinstance(self.delay, dict) else self.delay
            self.pending = (self.now + delay, reg, value)

    def call(self, name, arg=0, count=500000, cpsr=0xd3):
        u = self.u
        u.reg_write(UC_ARM_REG_CPSR, cpsr)  # SVC, IRQ masked: no live FTL task
        u.reg_write(UC_ARM_REG_SP, 0x70000)
        u.reg_write(UC_ARM_REG_LR, RETURN)
        u.reg_write(UC_ARM_REG_R0, arg)
        u.emu_start(self.sym[name], RETURN, count=count)
        if self.cut is None:
            assert u.reg_read(UC_ARM_REG_PC) == RETURN, (name, self.now)
            assert u.reg_read(UC_ARM_REG_SP) == 0x70000
        return u.reg_read(UC_ARM_REG_R0)

    def swi(self, number):
        self.put(FRAME+4, 0x10)
        self.put(FRAME+8, 0x1234)
        self.put(FRAME+68, FRAME+88)
        self.put(FRAME+80, 0xef000000 | number)
        before = self.now, len(self.writes)
        self.call('arm_do_swi', FRAME)
        assert before == (self.now, len(self.writes)), 'fast SWI waited or wrote'
        return self.get(FRAME+8)

    def boot(self, *args, panel=260000, **kwargs):
        self.setup(*args, **kwargs)
        self.call('rtc_boot_sample')
        if 'rtc_begin_refresh' in self.sym:
            self.call('rtc_begin_refresh')
        self.call('portRTC_init')
        self.serial = self.now
        self.advance(panel)
        self.call('rtc_after_panel')
        self.serial = self.now - panel

    def ops(self):
        return [(a, v) for a, v, _ in self.writes]


def negatives(loader):
    """Run the PREVIOUS linked firmware, not a translation of its decisions."""
    b = Board(loader)
    for initial in (0x10121, 0x100):
        b.setup(initial, sec=0, start=10**12)
        b.call('rtc_boot_sample')
        b.call('portRTC_init')
        elapsed = b.now
        b.advance(3000000)
        assert b.swi(0xef30) == 0x10121 and b.swi(0xef2e) == 0
        print('OLD false positive: P0=%05x init %d us + 3s elapsed; SEC=0, diag=32K'
              % (initial,elapsed))
    b.setup(0x100, sec=0, master=(0x10121, INITIAL))
    b.call('rtc_boot_sample')
    b.call('portRTC_init')
    assert b.seconds == INITIAL and b.swi(0xef2e) == 0
    print('OLD injected shadow mismatch: analog retained, shadow remained zero at handoff')
    b.setup(0x121)
    b.call('rtc_sync_before_poweroff')
    assert b.analog == 0x10121
    print('OLD forced DISABLE_PSWITCH=1 at poweroff')


def check(loader):
    b = Board(loader)
    other = 0x12402386  # preserve unrelated P0 fields
    switch = P0+4, SRC
    for stat in (0, XTAL, ALT, XTAL | ALT):
        for initial in (BAD, GOOD | LOCK, GOOD | X24, GOOD, X24, SRC, X32, 0):
            b.boot(initial | other, stat)
            assert b.get(P0) == b.analog == GOOD | other
            assert b.serial < 14000 and not any(a == SEC for a,v in b.ops())
            assert b.ops()[0] == (CTRL+4, FORCE)
            assert all(not v & X24 for a,v in b.ops() if a == P0+4)
            if initial & GOOD != GOOD:
                assert b.writes[b.ops().index(switch)][2] >= 260000
            assert b.swi(0xef30) == stat | BUSY
            b.advance(3000000)
            b.call('rtc_check_seconds')
            assert b.swi(0xef30) == stat | GOOD | (other & 0x3ffff)
            assert b.swi(0xef2e) == INITIAL + 3
            assert b.swi(0xef07) == (0xfffffffe + b.msec//1000) & U32
    print('PASS 32 warm/cold/source/strap combinations; independent clock model, DIGCTL/MS wrap')

    # Stale seconds and writes queue; MS is not part of the copy controller.
    queued = []
    pc = b.sym['enqueue_llapi_from_swi']
    b.u.mem_write(pc & ~1, bytes.fromhex('7047' if pc & 1 else '1eff2fe1'))
    b.u.hook_add(UC_HOOK_CODE, lambda u, *args: queued.append(u.reg_read(UC_ARM_REG_R0)),
                 begin=pc & ~1, end=pc & ~1)
    b.u.ctl_flush_tb()
    for status in (STALE, NEW, NEW | STALE):
        queued.clear()
        b.put(STATUS, status)
        for num in (0xef2e, 0xef07, 0xef2f):
            b.swi(num)
        assert queued == [0xef2e, 0xef2f]
        assert b.call('rtc_get_seconds') == U32
    b.put(CTRL, 1 << 30)
    b.put(b.sym['xTickCount'], 4242)
    assert b.swi(0xef07) == 4242
    assert len({b.call('portBoardGetTime_ms') for _ in range(8)}) >= 2
    for old in (0,GOOD,X24):
        b.boot(old, start=10**12, sec=0)
        assert b.swi(0xef30) == BUSY
        b.advance(2100000)
        b.call('rtc_check_seconds')
        assert b.swi(0xef30) == BUSY and b.get(SEC) == 0
        b.advance(900000)
        b.call('rtc_check_seconds')
        assert b.swi(0xef30) == ERR | X32 and b.get(SEC) == 0
        b.advance(1000000)
        assert b.swi(0xef2e) == 1 and not b.analog & X24
        assert b.call('rtc_sync_before_poweroff') == 1 and b.analog == X32
    b.boot(0x100, sec=0, start=756000)
    b.advance(3000000)
    b.call('rtc_check_seconds')
    assert b.swi(0xef30) == 0x121 and b.get(SEC) == 2
    b.boot(GOOD, sec=U32-1)
    b.advance(3000000)
    b.call('rtc_check_seconds')
    assert b.swi(0xef30) == GOOD and b.get(SEC)==1
    for jump in (1, 8, -1):
        b.boot(GOOD, start=10**12)
        b.advance(3000000)
        b.put(SEC, INITIAL + jump)
        b.call('rtc_check_seconds')
        if jump == 1:
            assert b.swi(0xef30) == BUSY
            b.advance(1000000)
            b.call('rtc_check_seconds')
        assert b.swi(0xef30) == ERR | GOOD
    b.boot(GOOD, start=10**12)
    b.advance(2999000)
    b.call('rtc_set_seconds', INITIAL+3)
    b.call('rtc_check_seconds')
    assert b.swi(0xef30) == BUSY
    b.advance(3000000)
    b.call('rtc_check_seconds')
    assert b.swi(0xef30) == ERR | X32
    print('PASS missing/late quartz, forward/backward/glitch/set, seconds wrap, 24M awake only')

    # A digital echo can disagree with the master. Reload before trusting it.
    b.boot(0x100, sec=0, master=(0x10121,INITIAL))
    assert b.get(P0) == 0x121 and b.get(SEC) == INITIAL and b.seconds == INITIAL
    assert b.swi(0xef32) == 0x100 | PRE_VALID | PRE_ZERO | PRE_LOST
    assert switch not in b.ops() and all(a != SEC for a,v in b.ops())
    b.boot(0x100, sec=0)
    assert b.get(SEC) == b.seconds == 0 and not any(a == SEC for a,v in b.ops())
    b.boot(0, ignore=switch)
    assert b.swi(0xef30) == ERR | X32
    b.boot(0, delay={switch:425000})
    assert b.get(P0) == GOOD and 425000 < b.serial < 445000
    b.boot(0, stall=switch)
    assert b.swi(0xef30) == BUSY and 700000 <= b.serial < 715000
    assert b.ops()[-1] == switch
    b.boot(BAD, STALE, copy_delay=None)
    assert b.swi(0xef30) == BUSY and b.ops() == [(CTRL+4, FORCE)]
    b.boot(BAD, NEW | STALE)
    assert b.swi(0xef30) == BUSY and not b.writes and b.serial >= 300000
    b.setup(0x100,STALE,master=(0x121,INITIAL))
    b.release=3050
    b.call('rtc_boot_sample')
    assert b.swi(0xef32)==PRE_VALID|0x121
    b.setup(0x121,ctrl=64)
    b.call('portRTC_init')
    assert not b.writes and b.swi(0xef30) == (BUSY if 'rtc_seconds_available' in b.sym else ERR | 0x121)

    for name in ('portRTC_init', 'rtc_sync_before_poweroff', 'rtc_set_seconds'):
        for ctrl, st in ((1 << 31, 0), (1 << 30, 0), (0, NEW)):
            b.setup(BAD, st, ctrl=ctrl)
            b.call(name, 13)
            assert not b.writes and b.get(SEC) == INITIAL
    b.setup(GOOD, delay=260000)
    b.call('rtc_set_seconds', 13)
    assert b.get(SEC) == b.seconds == 13 and b.ops() == [(SEC, 13), (CTRL+4, FORCE)]
    b.setup(GOOD, stall=(SEC, 17))
    b.call('rtc_set_seconds', 17)
    assert b.now >= 300000 and b.ops() == [(SEC, 17)]
    b.setup(GOOD, ignore=(SEC,17))
    b.call('rtc_set_seconds', 17)
    assert b.get(SEC) == b.seconds == INITIAL
    for name, cut in (('rtc_sync_before_poweroff',None),('portBoardPowerOff',PWD),
                      ('portBoardReset',RESET)):
        b.setup(AUTO | LOCK | SRC | X32, NEW)
        b.pending = (270000, P0, b.get(P0))
        b.call(name)
        assert b.get(P0) == b.analog == GOOD and b.cut == cut
        assert b.writes[0][2] >= 270000 and b.pending is None
    stub(b, "board_safe_ftl_sync", lambda _: True)
    b.u.ctl_flush_tb()
    for fn in ('portBoardPowerOffUser','portBoardResetUser'):
        for cfg in (dict(master=(GOOD,0)),dict(copy_delay=None)):
            b.setup(GOOD,**cfg)
            offered = fn == "portBoardPowerOffUser" and "master" in cfg
            actual = b.call(fn)
            assert actual == U32 - (3 if offered else 1) and b.cut is None, (fn, cfg, actual)
    print('PASS forced master recovery vs true zero; copy faults, set readback, pre-cut barrier and SWIs')


def recovery(loader):
    """Verify non-resetting LATE_COPY recovery, fail-closed guards, and per-register seconds read."""
    b = Board(loader)
    no_reset = 'rtc_seconds_available' in b.sym
    fixed = 'rtc_begin_refresh' in b.sym
    for mask in (STALE, 0xff0000, 1 << 16):
        b.setup(0, mask, sec=0, master=(GOOD, INITIAL), copy_delay=25000 if no_reset else None)
        b.reset_copy_delay = 3000
        b.call('rtc_boot_sample')
        assert b.swi(0xef32) == 0
        if fixed:
            assert b.get(STATUS) == mask
            b.call('rtc_begin_refresh')
        b.call('portRTC_init')
        assert b.now < 50000
        b.advance(260000)
        b.call('rtc_after_panel')
        b.advance(3000000)
        b.call('rtc_check_seconds')
        if not fixed:
            assert b.swi(0xef30) == BUSY and b.call('rtc_get_seconds') == U32
            stub(b, "board_safe_ftl_sync", lambda _: True)
            b.u.ctl_flush_tb()
            assert b.call('portBoardPowerOffUser') == U32-1 and not b.cut
            continue
        expected_resets = 0 if no_reset else 1
        assert b.resets == expected_resets and b.swi(0xef30) == GOOD
        assert b.swi(0xef2e) == b.seconds == INITIAL+3
        assert b.ops()[0] == (CTRL+4, FORCE) and b.swi(0xef32) == 0
        b.copy_delay = 3000
        stub(b, 'portOnKeyPressed', lambda _: 0)
        stub(b, 'vTaskDelay', lambda n: b.advance(n*1000))
        stub(b, "board_safe_ftl_sync", lambda _: True)
        b.u.ctl_flush_tb()
        b.call('portBoardPowerOffUser')
        assert b.cut == PWD and b.analog == GOOD and not b.analog & X24
    if not fixed:
        print('BASE reproduced missing PRE, BUSY, failed seconds and cancelled off')
        return
    print('PASS slow/stale boot preserves master seconds without spurious reset; off without standby 24M')

    cases = ((STALE, 0, False), (STALE, 0, True),
             (STALE, 16, True), (STALE, 64, True), (0, 64, True),
             (STALE, 1, True), (STALE, 2, True),
             (STALE | NEW, 0, True), (STALE | 0x100, 0, True))
    for status, ctrl, ack in cases:
        b = Board(loader)
        b.setup(GOOD, status, ctrl=ctrl, copy_delay=None)
        b.reset_ack = ack
        b.call('rtc_boot_sample')
        b.call('rtc_begin_refresh')
        b.call('portRTC_init')
        expected_resets = 0 if (no_reset or ctrl or (status & 0xff00) or (status & 0xff0000 != status)) else 1
        assert b.resets == expected_resets and b.now < 350000 and b.get(CTRL) == ctrl
        assert b.swi(0xef30) == BUSY
        before = b.now
        for _ in range(10):
            assert b.call('rtc_get_seconds') == U32
        assert b.now == before
        stub(b, "board_safe_ftl_sync", lambda _: True)
        b.u.ctl_flush_tb()
        assert b.call('portBoardPowerOffUser') == U32 - 1 and not b.cut
        assert b.call('portBoardResetUser') == U32-1 and not b.cut
        assert b.resets == expected_resets and b.seconds == INITIAL + b.now // 1000000 and b.analog == GOOD
        if status & 0xff00:
            assert not b.ops()
    print('PASS stuck reload, gate, irq, suppress_copy2analog and pending writes fail closed')

    if no_reset:
        # Unrelated P0 NEW/STALE still allows seconds reads via bit 7, while power barrier waits.
        for m in (0x100, 0x10000, 0x10100):
            b = Board(loader)
            b.setup(GOOD, m, copy_delay=None)
            queued = []
            stub(b, 'enqueue_llapi_from_swi', lambda n: queued.append(n) or 0)
            b.u.ctl_flush_tb()
            assert b.swi(0xef2e) == INITIAL and not queued
            assert b.call('rtc_get_seconds') == INITIAL
            assert b.swi(0xef30) == BUSY and not b.ops()
            stub(b, "board_safe_ftl_sync", lambda _: True)
            b.u.ctl_flush_tb()
            assert b.call('portBoardPowerOffUser') == U32-1 and not b.cut
        # Late completion after first display and bounded 300ms user shutdown copy wait.
        for good in (True, False):
            b = Board(loader)
            b.setup(GOOD if good else X24, STALE, copy_delay=500000)
            b.call('rtc_boot_sample'); b.call('rtc_begin_refresh'); b.call('portRTC_init')
            b.advance(260000); b.call('rtc_after_panel')
            assert b.swi(0xef30) == BUSY and b.call('rtc_get_seconds') == U32
            b.advance(1000000); b.call('rtc_check_seconds')
            b.advance(3000000); b.call('rtc_check_seconds')
            assert b.swi(0xef30) == (GOOD if good else ERR | X24) and not b.resets
        for delay, passed in ((3000, True), (95000, True), (325000, False)):
            b = Board(loader)
            b.boot(GOOD); b.advance(3000000); b.call('rtc_check_seconds')
            b.copy_delay = delay
            stub(b, 'portOnKeyPressed', lambda _: 0)
            stub(b, 'vTaskDelay', lambda n: b.advance(n*1000))
            stub(b, "board_safe_ftl_sync", lambda _: True)
            b.u.ctl_flush_tb()
            b.call('portBoardPowerOffUser')
            assert (b.cut == PWD) == passed and not b.resets
        print('PASS per-register seconds read, late post-panel arrival, and 300ms user shutdown budget')

    b = Board(loader)
    b.boot(GOOD)
    b.advance(3000000)
    b.call('rtc_check_seconds')
    b.put(STATUS, STALE)
    before = len(b.ops())
    assert b.call('rtc_sync_before_poweroff', 1) == 1
    assert b.ops()[before:] == [(CTRL+4, FORCE)] * 2 and not b.resets
    b.put(STATUS, STALE)
    before = len(b.ops())
    assert b.call('rtc_sync_before_poweroff', 0) == 0
    assert len(b.ops()) == before
    print('PASS manual stale recovery and independent readback, no emergency retry or live reset')


def stub(b, name, action):
    a = b.sym[name]
    b.u.mem_write(a & ~1, bytes.fromhex('7047' if a & 1 else '1eff2fe1'))
    def f(u, pc, sz, arg):
        u.reg_write(UC_ARM_REG_R0, action(u.reg_read(UC_ARM_REG_R0)) or 0)
    b.u.hook_add(UC_HOOK_CODE, f, begin=a & ~1, end=a & ~1)


def overlap(loader):
    """Inject peripheral work, not a measurement of board or NAND timing."""
    fixed = 'rtc_begin_refresh' in Board(loader).sym
    for work in (0, 1000, 3000, 5000):
        b = Board(loader)
        b.setup(GOOD)
        b.call('rtc_boot_sample')
        for name in ('IRQInit', 'portLRADC_init', 'portPowerInit', 'CLKCtrlInit',
                     'uartInit', 'MTD_InterfaceInit', 'Display_InterfaceInit',
                     'portKeyboardGPIOInit', 'printf', 'iprintf', 'puts'):
            if name in b.sym:
                stub(b, name, lambda _: 0)

        def peripheral(_):
            assert bool(b.ops()) == fixed
            b.advance(work)

        stub(b, 'portBoardInit', peripheral)
        b.call('boardInit')
        assert b.ops() == [(CTRL+4, FORCE)] and not b.resets
        assert b.swi(0xef2e) == INITIAL and not b.get(STATUS) & 0xffff00
        print('boardInit', loader, 'synthetic work', work, 'us, elapsed', b.now, 'us')
        b.advance(260000)
        b.call('rtc_after_panel')
        b.advance(3000000)
        b.call('rtc_check_seconds')
        assert b.swi(0xef30) == GOOD


def snapshots(loader):
    b = Board(loader)
    for p, sec, bo, cold in ((0x10121,INITIAL,0,False),(0x100,0,0x10e0,True)):
        b.setup(p, sec=sec, ctrl=0xc0000000)
        b.put(POWER_STS, bo)
        b.call('rtc_boot_sample')
        expected = p | PRE_VALID | (PRE_ZERO if sec == 0 else 0) | ((15<<22) if bo else 0)
        assert b.swi(0xef32) == expected and not b.writes and not b.get(CTRL)
        b.call('portRTC_init')
        b.advance(260000)
        b.call('rtc_after_panel')
        assert b.swi(0xef32) == expected | (PRE_COLD if cold else 0)
        assert b.get(SEC) == sec and b.get(P0) == 0x121
    b.setup(0x10121)
    b.put(POWER_STS,0)
    b.call('rtc_boot_sample')
    b.analog, b.seconds = 0x100, 0
    b.put(P0,0x100)
    b.put(SEC,0)
    b.call('portRTC_init')
    assert b.swi(0xef32) == (PRE_VALID|PRE_LOST|PRE_COLD|0x10121)
    b.setup(0x100, STALE, sec=0)
    b.put(POWER_STS,0)
    b.call('rtc_boot_sample')
    assert b.swi(0xef32) == 0 and not b.writes
    stub(b, "board_safe_ftl_sync", lambda _: True)
    b.u.ctl_flush_tb()
    for fn in ('portBoardPowerOffUser','portBoardResetUser'):
        b.setup(GOOD, NEW)
        assert b.call(fn) == U32 - 1 and b.cut is None and not b.writes
    print('PASS earliest snapshot after digital gate release, late change, stale not zero; manual reset/off cancel on RTC busy')


def reboot_chord(loader, key=11):
    b = Board(loader)
    b.setup(GOOD)
    # Distinguish an F6 release, ON held, and both up for two scans (F6) or 15 scans (F3).
    # A separate F3 hold stays in place for maintenance on the next boot.
    seq = [(True, False, [(80,True)]),
           (True, True, [(key,True)]),
           (True, False, [(key,False)]),
           (True, False, []),
           (False, False, [(80,False)])] + [(False, False, [])] * (1 if key == 11 else 14)
    want_pos = len(seq) - 1
    pos, events = -1, []
    def scan(_):
        nonlocal pos
        pos += 1
        assert pos < len(seq) and not events
        events.extend(ck for ck,_ in seq[pos][2])
    def down(k):
        return int(seq[pos][0] if k==80 else seq[pos][1] if k==key else k==1)
    def stop(_):
        assert pos == want_pos and down(1) == (key==11) and not down(80) and not down(key)
        b.cut = 'chord'
        b.u.emu_stop()
    stub(b,'vTaskDelay',lambda t: None)
    stub(b,'portKeyScan',scan)
    stub(b,'portGetChangedKey',lambda _: events.pop(0) if events else 255)
    stub(b,'portIsKeyDown',down)
    stub(b,'portOnKeyPressed',lambda _: down(80))
    stub(b,'portBoardResetUser' if key == 11 else 'portBoardPowerOffForce',stop)
    b.call('key_task')
    assert b.cut == 'chord'
    print('PASS linked power chord',key,'waits for both releases; F6 allows F3 hold')


def keys(loader):
    b = Board(loader)
    waited, observed = [], []
    keys = []
    def on_key(_):
        assert b.get(P0) == GOOD and not b.get(STATUS) & NEW
        observed.append(1)
        return keys.pop(0) if keys else 1
    stub(b, "board_safe_ftl_sync", lambda _: True)
    b.u.ctl_flush_tb()
    stub(b, 'portOnKeyPressed', on_key)
    stub(b, 'vTaskDelay', lambda t: waited.append(t))
    for seq, expected, n in (((0,0,0,0,0,0,0), PWD, 5),
                             ((1,0,1) + (0,)*31, PWD, 32),
                             ((0,0,0,0,0,0,1), None, 5),
                             ((), None, 100)):
        waited.clear()
        keys[:] = seq
        b.setup(AUTO | X32 | SRC)
        ret = b.call('portBoardPowerOffUser')
        assert b.cut == expected and waited == [5] * n
        if expected is None:
            assert ret == U32
    observed.clear()
    b.setup(GOOD)
    b.call('portBoardPowerOff')
    assert b.cut == PWD and not observed
    b.setup(GOOD)
    assert b.call('portBoardResetUser', cpsr=0x13) == U32 and b.cut is None
    assert not b.u.reg_read(UC_ARM_REG_CPSR) & 0xc0
    late = Board(loader)
    late.setup(GOOD)
    stub(late,"board_safe_ftl_sync",lambda _:True)
    late.u.ctl_flush_tb()
    stub(late,'portOnKeyPressed',lambda _:0)
    stub(late,'vTaskDelay',lambda _:late.put(STATUS, 0x100))
    late.call('portBoardPowerOffUser',cpsr=0x13)
    assert late.cut == PWD
    print('PASS late RTC busy still cuts power cleanly; debounce, last-moment re-press, held timeout, emergency bypass')


def boot_keys(loader):
    # Stop at service boundaries, but execute the real boot mode dispatch
    # and, on normal boot, the real ARM privilege/stack handoff.
    for key,usb,prof,at_ms in (
        (None,False,2,0),(None,False,1,0),(None,False,0,0),(None,True,0,0),
        (9,False,2,0),(9,False,2,65),(9,False,2,240),(1,False,2,0),
        (None,True,2,0),(9,True,2,0),(9,True,2,65),(1,True,2,0),
    ):
        b = Board(loader)
        b.setup(GOOD)
        events = []
        waits = []
        def stop(tag):
            events.append(tag)
            b.cut = tag
            b.u.emu_stop()
        for name in ('setvbuf','printf','iprintf','puts','putchar', 'slowDownEnable',
                     'tud_disconnect','DisplayFillBox','DisplayPutStr','DisplayQueueInit',
                     'setCPUDivider','portDelayus','msc_start_data_io'):
            if name in b.sym:
                stub(b,name,lambda r,n=name: events.append(n))
        def board(_):
            events.append('boardInit')
        stub(b,'boardInit',board)
        stub(b,'portKeyScan',lambda _: events.append('scan'))
        stub(b,'portIsKeyDown',lambda k: int(k == key and sum(waits) >= at_ms))
        stub(b,'xEventGroupCreate',lambda _: stop('start-services'))
        b.call('_startup')
        assert b.cut == 'start-services' and 'boardInit' in events
        assert events.count('scan') == (2 if key == 1 else 1)
        assert b.u.mem_read(b.sym['usb_maintenance'],1)[0] == int(key == 1)
        b.cut = None
        b.put(0x800440b0, 0x210 if usb else 0)
        b.put(0x800440d0, ((1400 // 8) << 16) if prof == 2 else ((1150 // 8) << 16))
        b.put(b.sym['g_pwr_profile'], prof)
        stub(b,'vTaskDelay',lambda n: waits.append(n))
        b.u.mem_map(0x100000,0x1000)
        b.put(0x100000,0xef5ae0ef)
        b.put(0x100004,0xfecdafde)
        stub(b,'usb_service_notify_5v',lambda _: stop('f2-msc'))
        stub(b,'vTaskSuspend',lambda _: stop('f3-edb'))
        def system(u, pc, size, arg):
            assert u.reg_read(UC_ARM_REG_CPSR) & 31 == 0x10
            assert u.reg_read(UC_ARM_REG_R0 + 2) == 0x100000 + 2250 * 2048
            assert u.reg_read(UC_ARM_REG_SP) == 0x0203ffc0
            stop('normal-vm')
        b.u.hook_add(UC_HOOK_CODE, system, begin=0x100010, end=0x100010)
        waited_bits = []
        def prereq(bits):
            waited_bits.append(bits)
            if not waited_bits[:-1]:
                assert waits == [100]
                events.append('joined-llapi')
            return bits
        b.put(b.sym['g_boot_events'], 1)
        def wait_bits_hook(u, pc, sz, opaque):
            from unicorn.arm_const import UC_ARM_REG_R1, UC_ARM_REG_R0, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_CPSR
            bits = u.reg_read(UC_ARM_REG_R1)
            ret = prereq(bits)
            lr = u.reg_read(UC_ARM_REG_LR)
            u.reg_write(UC_ARM_REG_R0, ret)
            u.reg_write(UC_ARM_REG_PC, lr)
            u.reg_write(UC_ARM_REG_CPSR, (u.reg_read(UC_ARM_REG_CPSR) & ~32) | ((lr & 1) << 5))
        addr = b.sym['xEventGroupWaitBits'] & ~1
        b.u.hook_add(UC_HOOK_CODE, wait_bits_hook, begin=addr, end=addr)
        b.u.ctl_flush_tb()
        b.call('System')
        assert 'joined-llapi' in events
        # On strong-batt (>=1300mV) / stable USB (LINREG_OK) normal boot, System no longer waits for EVT_DISP_READY,
        # so a late F2 press at 240 ms correctly boots System instead of entering MSC.
        if key == 9 and at_ms == 240 and (prof == 2 or usb):
            assert b.cut == 'normal-vm' and waited_bits == [16], (key, usb, prof, at_ms, b.cut, waited_bits)
            continue
        assert b.cut == {None:'normal-vm',9:'f2-msc',1:'f3-edb'}[key], (key, usb, prof, at_ms, b.cut)
        assert waits[0] == 100
        # EVT_LLAPI_READY=16, EVT_DISP_READY=1
        if key == 9 or key == 1:
            assert waited_bits == [16, 1], (key, usb, prof, at_ms, waited_bits)
        elif prof != 2 and not usb:
            assert waited_bits == [16, 1], (prof, usb, waited_bits)
        else:
            assert waited_bits == [16], (prof, usb, waited_bits)
        if key == 9:
            assert b.get(b.sym['g_MSC_Configuration']) == 1
    print('PASS normal ARM handoff, strong-batt/USB LCD overlap, weak-batt DISP wait, held/late F2 and F3 routing')


def desktop(path):
    from desktop_panel import Desktop, Volume, string
    d = Desktop(path, Volume())
    lines, tips = [], []

    def shortcut(u, addr, size, arg):
        line = string(u, d.c.read32(u.reg_read(UC_ARM_REG_SP) + 8), 40)
        if line == b'0 Keys':
            tips.append((u.reg_read(UC_ARM_REG_R0+1), u.reg_read(UC_ARM_REG_R0+2)))

    raw = d.sym['_ZN10UI_Display13draw_text_rawEiihhsPKc'] & ~1
    d.u.hook_add(UC_HOOK_CODE, shortcut, begin=raw, end=raw)

    def capture(u, addr, size, arg):
        line = string(u, d.c.read32(u.reg_read(UC_ARM_REG_SP) + 12), 32)
        if line.startswith((b'RTC:',b'PRE:')):
            assert u.reg_read(UC_ARM_REG_R0+1) == 56 and u.reg_read(UC_ARM_REG_R0+2) in (36,45)
            assert len(line) * 6 <= u.reg_read(UC_ARM_REG_R0+3)
            lines.append(line)

    fn = d.sym['_ZN10UI_Display17draw_text_clippedEiiihhsPKc'] & ~1
    d.u.hook_add(UC_HOOK_CODE, capture, begin=fn, end=fn)
    d.u.ctl_flush_tb()
    home = d.verify('.')
    assert tips and all(30 <= x < 52 and y == 3 for x,y in tips), tips
    assert d.verify('VIEWS') == home and d.num('curPage') == 0
    blank = d.verify('F6')  # a v3.5 loader returns -1
    assert not lines and d.num('curPage') == 5
    assert d.verify('HOME') == home
    assert d.verify('VIEWS') == blank
    d.verify('F5')
    assert d.power_modes == [1]
    for k in ('RIGHT','RIGHT','RIGHT','LEFT'):
        d.verify(k)
    assert d.power_modes == [1,2,0,1,0]
    d.verify('HOME')
    reopened = Desktop(path, d.volume)
    assert reopened.power_modes == [0]
    blank = d.verify('F6')
    # Old loaders can publish any diagnostic code. It must not affect
    # the clock shown by the UI, nor overwrite the localized Info label.
    for value in (GOOD, X24 | X32 | LOCK | XTAL, ERR | ALT, BUSY | ALT | XTAL):
        d.rtc_diag = value
        d.rtc_pre = PRE_VALID | PRE_ZERO | (8 << 22) | PRE_COLD | 0x100
        lines.clear()
        assert d.verify(refresh=True) == blank
        assert not lines
    d.tick('F5 SH DOWN ENTER')
    assert d.num('clock_edit_mode')
    old = d.sec
    d.tick('RIGHT RIGHT UP ENTER')
    assert d.sec == old + 1 and not d.num('clock_edit_mode')
    # Stub the System-to-Loader boundary: an actual power-off never returns.
    calls = []
    for name in ('puts', 'll_power_off'):
        a = d.sym[name]
        d.u.mem_write(a & ~1, bytes.fromhex('7047' if a & 1 else '1eff2fe1'))
        def at(u, pc, sz, arg, name=name):
            calls.append(name)
            u.reg_write(UC_ARM_REG_R0, U32 if name == 'll_power_off' else 0)
        d.u.hook_add(UC_HOOK_CODE, at, begin=a & ~1, end=a & ~1)
    # Handle the cancellation prompt without driving a real dialog wait.
    wd = next(k for k in d.sym if 'waitModalKey' in k)
    a = d.sym[wd] & ~1
    d.u.mem_write(a, bytes.fromhex('7047' if d.sym[wd] & 1 else '1eff2fe1'))
    d.u.hook_add(UC_HOOK_CODE, lambda u,*args: calls.append('cancel-prompt'),
                 begin=a, end=a)
    d.u.ctl_flush_tb()
    d.tick('SH ON')
    assert calls.count('ll_power_off') == 1 and 'cancel-prompt' in calls
    print('PASS VIEWS recent-only, Power setting persistence, F6 RTC Info, F5 Clock, SHIFT+ON cancel')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('loader', type=Path, nargs='+')
    p.add_argument('--system', type=Path)
    p.add_argument('--baseline',type=Path)
    args = p.parse_args()
    if args.baseline:
        negatives(args.baseline)
    for path in args.loader:
        if 'boot_phase' in Board(path).sym:
            from rtc_async import main as check_async
            check_async(path)
            continue
        check(path)
        recovery(path)
        overlap(path)
        snapshots(path)
        reboot_chord(path)
        reboot_chord(path,1)
        keys(path)
        boot_keys(path)
    if args.system:
        desktop(args.system)
