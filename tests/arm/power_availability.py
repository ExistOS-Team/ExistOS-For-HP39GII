"""Exercise linked Loader power code with simulated ADC, USB and RTC inputs.

Run with the same PYTHONPATH as rtc.py. A PWD write is not a measurement
of actual power loss, battery wake or leakage.
"""
from argparse import ArgumentParser
from pathlib import Path

from unicorn import UC_HOOK_CODE
from rtc import Board, GOOD, INITIAL, NEW, P0, PWD, POWER_STS, STALE, U32, X32, stub
from rtc_async import start, drive

LRADC = 0x80050000
CH5 = LRADC + 0xA0
PSWITCH = 1 << 18
VBUS, ANALOG, GT = 2, 0x8000, 16
USB_ERROR = U32 - 5


class Device(Board):
    def __init__(self, elf, flags=0, samples=(0,), synced=True):
        super().__init__(elf)
        self.setup(GOOD)
        self.samples = samples
        self.conversions = 0
        self.put(POWER_STS, flags)
        self.put(LRADC + 0x140, 15 << 20)
        stub(self, 'board_safe_ftl_sync', lambda _: synced)
        stub(self, 'portOnKeyPressed', lambda _: 0)
        stub(self, 'vTaskDelay', lambda ticks: self.advance(ticks * 1000))
        self.u.ctl_flush_tb()

    def write(self, u, access, addr, size, val, data):
        if addr == CH5 + 8:
            self.put(CH5, self.get(CH5) & ~val)
        elif addr == LRADC + 0x18:
            assert val == 32
        elif addr == LRADC + 4:
            assert val == 32
            sample = self.samples[min(self.conversions, len(self.samples) - 1)]
            self.conversions += 1
            if sample is not None:
                self.put(CH5, 0x80000000 | sample)
        else:
            super().write(u, access, addr, size, val, data)

    def enable(self, name):
        self.u.mem_write(self.sym[name], b'\x01')

    def off(self, error=None):
        code = self.call('portBoardPowerOffUser', cpsr=0x1f)
        if error is None:
            assert self.cut == PWD
        else:
            assert not self.cut and code == error, (self.cut, hex(code))
            assert not self.call('portPowerIsShuttingDown')


def shutdown(elf):
    clean = Device(elf)
    clean.off()
    assert not clean.conversions
    for flags in (VBUS, ANALOG, GT, GT | ANALOG, GT | ANALOG | VBUS):
        for sample in (0, 511, 512, 2750, None):
            d = Device(elf, flags, (sample,))
            d.put(0x800440d0,150<<16)
            d.off()
            assert 0 < d.conversions <= 75
        Device(elf,flags).off(USB_ERROR)
    print('PASS R16 battery-only application tolerates ambiguous/stuck 5V; USB-only protected')
    for symbol in ('msc_data_accepting', 'msc_data_active', '_usbd_dev'):
        d = Device(elf)
        d.enable(symbol)
        d.off(USB_ERROR)
    for state in (b'\x00\x01', b'\x05\x01'):  # configured, suspended
        d = Device(elf)
        d.u.mem_write(d.sym['_usbd_dev'], state)
        d.off(USB_ERROR)
    d = Device(elf)
    d.enable('s_usb_active')
    d.enable('usb_maintenance')
    d.off(USB_ERROR)
    Device(elf, PSWITCH).off(U32)
    Device(elf, synced=False).off(U32 - 4)
    print('PASS connected/configured/suspended, disk export, maintenance, PSWITCH and FTL guards')

    for samples in ((0, 0, None), (0, 0, 0, 0, 2500)):
        Device(elf, VBUS, samples).off(USB_ERROR)
    d = Device(elf, VBUS)
    d.put(LRADC + 0x140, 0)
    d.off(USB_ERROR)
    d = Device(elf, VBUS)
    d.put(d.sym['g_lradc_mutex'], 0x1000)
    stub(d, 'xTaskGetSchedulerState', lambda _: 2)
    stub(d, 'xTaskGetCurrentTaskHandle', lambda _: 0x7770)
    stub(d, 'xQueueSemaphoreTake', lambda _: 0)
    d.u.ctl_flush_tb()
    d.off(USB_ERROR)
    assert not d.conversions
    for name, initially, late in (('board_safe_ftl_sync', 0, VBUS),
                                  ('power_try_cut', 0, VBUS),
                                  ('power_try_cut', GT, GT | ANALOG),
                                  ('power_try_cut', VBUS, VBUS | PSWITCH)):
        d = Device(elf, initially)
        if late & PSWITCH: d.put(0x800440d0,150<<16)  # test late ON on battery, not a USB-only boot
        address = d.sym[name] & ~1
        d.u.hook_add(UC_HOOK_CODE, lambda *_: d.put(POWER_STS, late),
                     begin=address, end=address)
        d.off(U32 if late & PSWITCH else USB_ERROR)
    print('PASS ADC faults, late cable and ON before the final cut')


def missed_detach(elf):
    def run(samples, busy=False):
        d = Device(elf, samples=samples)
        d.enable('s_usb_active')
        if busy:
            d.enable('msc_data_active')
        d.put(d.sym['g_pwr_profile'], 2)
        calls = []
        stub(d, 'usb_service_notify_5v', lambda v: calls.append(v))
        d.u.ctl_flush_tb()
        for _ in samples:
            d.call('portPowerService100ms')
        return calls
    assert run([0, 0]) == [] and run([0, 0, 0]) == [0]
    assert not run([0, 0, None, 0, 0]) and not run([0, 0, 2400, 0])
    assert not run([0, 0, 0], busy=True)
    print('PASS missed unplug requires three low samples outside disk I/O')


def clock(elf, baseline):
    for flags in (0, STALE, NEW | STALE):
        times = []
        for image in ([baseline, elf] if baseline else [elf]):
            d = Board(image)
            d.setup(GOOD, flags)
            d.call('rtc_boot_sample')
            times.append(d.now)
            assert not d.ops()
        assert times[-1] == 0
        print('early sampling, synthetic DIGCTL us', hex(flags), times)
    d = start(elf, 0x100, sec=INITIAL, stall=(P0 + 4, X32))
    assert d.swi(0xef2e) == U32
    drive(d)
    assert d.swi(0xef2e) == U32
    d = start(elf, GOOD, sec=INITIAL, start=10**12)
    drive(d)
    assert d.seconds > INITIAL and d.swi(0xef2e) == U32  # awake 24 MHz fallback
    d = start(elf, GOOD, NEW | STALE)
    drive(d)
    assert d.swi(0xef2e) == U32
    before = d.now
    d.call('rtc_prepare_poweroff', 1)
    assert d.now == before and not d.ops()
    d = start(elf, GOOD, STALE, master=(GOOD, INITIAL), copy_delay=25000)
    drive(d)
    assert d.swi(0xef2e) == d.seconds >= INITIAL
    print('PASS no PRE wait, frozen quartz, blocked write and late healthy recovery')


def false_5v_battery_protection(elf):
    BAT = 0x800440D0
    CTRL_5V = 0x80044010
    VDDD = 0x80044040
    VDDA = 0x80044050
    USBPHY_PWD = 0x8007C000
    LINREG_OK = 1 << 9
    DC_OK = 1 << 8

    # Case A: False 07H (VDD5V_GT_VDDIO|VBUS|ANALOG, LINREG_OK=0) on battery must NOT
    # clear g_pwr_bo_locked_on_batt, force HIGH, or disable DC-DC in portPowerService100ms.
    d = Device(elf, VBUS | ANALOG | GT)
    d.put(BAT, (1200 // 8) << 16)
    d.put(CTRL_5V, 1)
    d.put(VDDD, 0)
    d.u.mem_write(d.sym['g_pwr_5v_change_pending'], b'\x01')
    d.u.mem_write(d.sym['g_pwr_bo_locked_on_batt'], b'\x01')
    d.put(d.sym['g_pwr_profile'], 0)
    d.u.mem_write(d.sym['g_pwr_bo_cooldown_100ms'], bytes([20]))
    stub(d, 'portLRADCConvCh', lambda _: 1)
    d.u.ctl_flush_tb()
    for _ in range(3):
        d.call('portPowerService100ms')
    assert d.cut is None
    assert d.u.mem_read(d.sym['g_pwr_bo_locked_on_batt'], 1)[0] == 1
    assert d.get(d.sym['g_pwr_profile']) == 0
    assert d.u.mem_read(d.sym['g_pwr_bo_cooldown_100ms'], 1)[0] == 17
    assert (d.get(VDDD) & (1 << 20)) == 0
    assert (d.get(CTRL_5V) & 1) != 0
    assert d.call('portPowerOn5VSupply') == 0

    # Case B: False 07H on dying battery (<900 mV) still triggers PWD after 3 ticks.
    d = Device(elf, VBUS | ANALOG | GT)
    d.put(BAT, (848 // 8) << 16)
    d.put(CTRL_5V, 1)
    d.put(d.sym['g_pwr_profile'], 0)
    d.u.mem_write(d.sym['g_pwr_5v_change_pending'], b'\x01')
    stub(d, 'portLRADCConvCh', lambda _: 1)
    d.u.ctl_flush_tb()
    for _ in range(4):
        d.call('portPowerService100ms')
        if d.cut is not None:
            break
    assert d.cut == PWD, d.cut

    # Case C: Cold-boot <860 mV dead battery on false 07H triggers R17 quiesce + PWD.
    d = Device(elf, VBUS | ANALOG | GT | DC_OK)
    d.put(BAT, (832 // 8) << 16)
    d.put(CTRL_5V, (1 << 0) | (1 << 1))
    d.put(VDDD, 1 << 21)
    d.put(VDDA, 1 << 17)
    d.put(USBPHY_PWD, 0)
    stub(d, 'portLRADCConvCh', lambda _: 1)
    d.u.ctl_flush_tb()
    d.call('portPowerInit')
    assert d.cut == PWD
    assert d.get(USBPHY_PWD) == 0xFFFFFFFF
    assert (d.get(VDDD) & (1 << 21)) == 0
    assert (d.get(VDDA) & (1 << 17)) == 0
    assert (d.get(CTRL_5V) & (1 << 1)) == 0
    assert (d.get(CTRL_5V) & (1 << 2)) != 0

    # Case D: portPowerOn5VSupply truth table.
    d = Device(elf, VBUS | ANALOG | GT)
    d.put(BAT, (1200 // 8) << 16)
    assert d.call('portPowerOn5VSupply') == 0
    d.put(POWER_STS, GT | LINREG_OK)
    assert d.call('portPowerOn5VSupply') == 1
    d.put(POWER_STS, GT)
    d.put(BAT, 0)
    assert d.call('portPowerOn5VSupply') == 1
    print('PASS false-07H battery protection: BO lock preserved, <900mV & cold-boot <860mV quiesce+PWD, 5V truth table')


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('loader', type=Path)
    parser.add_argument('--baseline', type=Path)
    args = parser.parse_args()
    shutdown(args.loader)
    missed_detach(args.loader)
    false_5v_battery_protection(args.loader)
    clock(args.loader, args.baseline)
