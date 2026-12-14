"""Exercise the linked OSLoader RTC entry points with modeled shadow registers.

Run: python3 -B tests/arm/rtc.py build/OSLoader/rom.elf
This checks register ordering and timeout paths, NOT battery retention, analog
settling, real-time duration, or oscillator operation on the physical board.
"""
import struct
import sys

from elftools.elf.elffile import ELFFile
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_CODE, UC_HOOK_MEM_WRITE
from unicorn.arm_const import UC_CPU_ARM_926, UC_ARM_REG_LR, UC_ARM_REG_R0, UC_ARM_REG_SP, UC_ARM_REG_PC

BASE, RETURN = 0x8005c000, 0x78000
CTRL, STATUS, SEC, P0 = 0, 0x10, 0x30, 0x60
NEW, STALE, HAS_XTAL = 0x100, 0x10000, 0x08000000
SRC, X24, X32, RATE, LOCK, RESTART = 1, 16, 32, 64, 65536, 131072


def check(path):
    u = Uc(UC_ARCH_ARM, UC_MODE_ARM)
    u.ctl_set_cpu_model(UC_CPU_ARM_926)
    u.mem_map(0, 0x80000)
    u.mem_map(BASE, 0x1000)
    with open(path, 'rb') as src:
        elf = ELFFile(src)
        for seg in elf.iter_segments():
            if seg['p_type'] == 'PT_LOAD' and seg['p_filesz']:
                u.mem_write(seg['p_vaddr'], seg.data())
        sym = {s.name: s['st_value'] for s in elf.get_section_by_name('.symtab').iter_symbols()}

    def read(off):
        return struct.unpack('<I', u.mem_read(BASE+off, 4))[0]

    def put(off, v):
        u.mem_write(BASE+off, struct.pack('<I', v & 0xffffffff))

    writes = []
    now = 0
    stall = None

    def timer(uc, pc, size, arg):
        nonlocal now
        now += 10000
        uc.reg_write(UC_ARM_REG_R0, now & 0xffffffff)

    def write(uc, access, addr, size, val, arg):
        off = addr-BASE
        assert off in (CTRL+4, P0+4, P0+8, SEC) and size == 4, (off, size)
        writes.append((off, val))
        if off != SEC:
            reg = off & ~15
            put(reg, read(reg) | val if off-reg == 4 else read(reg) & ~val)
        if len(writes) == stall:
            put(STATUS, read(STATUS) | NEW)

    addr = sym['portBoardGetTime_us']
    u.mem_write(addr & ~1, bytes.fromhex('7047' if addr & 1 else '1eff2fe1'))
    u.hook_add(UC_HOOK_CODE, timer, begin=addr & ~1, end=addr & ~1)
    u.hook_add(UC_HOOK_MEM_WRITE, write, begin=BASE, end=BASE+255)

    def execute(name, status, p0, freeze=None, ctrl=0):
        nonlocal now, stall
        now = 0xffff8000  # exercise unsigned timeout rollover
        stall = freeze
        writes.clear()
        for off, v in ((CTRL, ctrl), (STATUS, status), (SEC, 1234567890), (P0, p0)):
            put(off, v)
        u.reg_write(UC_ARM_REG_SP, 0x70000)
        u.reg_write(UC_ARM_REG_LR, RETURN)
        u.reg_write(UC_ARM_REG_R0, 76543210)
        u.emu_start(sym[name], RETURN, count=5000)
        assert u.reg_read(UC_ARM_REG_PC) == RETURN
        assert u.reg_read(UC_ARM_REG_SP) == 0x70000
        assert read(SEC) == (76543210 if name == 'rtc_set_seconds' and writes else 1234567890)
        return read(P0)

    config = X24 | RATE | RESTART
    init, sync, clock = 'portRTC_init', 'rtc_sync_before_poweroff', 'rtc_set_seconds'
    assert execute(init, 0, config) == X24 | RATE | LOCK
    assert execute(init, HAS_XTAL, config) == SRC | X32 | LOCK
    assert writes.index((P0+4, SRC)) < writes.index((P0+8, X24 | RESTART))
    assert execute(init, HAS_XTAL, X32 | SRC | LOCK) == X32 | SRC | LOCK and not writes
    assert execute(init, HAS_XTAL, X24, 1) == X24 | X32 and len(writes) == 1
    assert execute(sync, 0, config) == X24 | RATE and writes == [(P0+8, RESTART)]
    for name in (init, sync, clock):
        for status, ctrl in ((NEW, 0), (STALE, 0), (NEW | STALE, 0), (0, 1 << 30), (0, 1 << 31)):
            assert execute(name, status, config, ctrl=ctrl) == config
            assert not writes or (name == init and status == STALE and writes == [(4, 32)])
    execute(clock, 0, config)
    assert writes == [(SEC, 76543210)]
    print('PASS RTC boot, crystal fallback, retained seconds, timeouts, power-off and explicit set')


if __name__ == '__main__':
    for path in sys.argv[1:]:
        check(path)
