"""Linked ARM926 CPU/PMU/LCD policy replay (no physical timing or current claims)."""
import argparse
from pathlib import Path
from unicorn import UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE
from rtc import Board, stub, GOOD, BASE, CHARGE, PWD, RESET, SEC, P0, INITIAL, LOCK, AUTO

CPU, FRAC, SEQ = 0x80040020, 0x800400d0, 0x800400e0
VDDD, STS, BAT = 0x80044040, 0x800440b0, 0x800440d0
LCD1 = 0x80030010


class SoC(Board):
    def __init__(self,path):
        super().__init__(path)
        self.frac_pending = self.stall_frac = self.drop_cpu_set = False
        self.frac_stable = 0
        self.u.hook_add(UC_HOOK_MEM_WRITE, self.write, begin=0x80030000, end=0x80030fff)
        self.u.hook_add(UC_HOOK_MEM_READ, self.frac_latch, begin=FRAC, end=FRAC)
    def frac_latch(self,*args):
        if self.frac_pending:
            self.frac_pending = False
            self.frac_stable ^= 0x40
        self.put(FRAC,(self.get(FRAC)&~0x40)|self.frac_stable)

    def write(self, u, access, addr, size, val, opaque):
        if BASE <= addr < BASE+256 or addr in (CHARGE, PWD, RESET):
            return super().write(u, access, addr, size, val, opaque)
        if (addr & ~15) == FRAC:
            assert size == 1, ('HW_CLKCTRL_FRAC must be byte-accessed', hex(addr), size)
            lane = addr & 3
            alias = addr & 12
            v = self.get(FRAC)
            shift = lane * 8
            cur = (v >> shift) & 0xff
            nxt = val if alias == 0 else cur | val if alias == 4 else cur & ~val if alias == 8 else cur ^ val
            # Bit 6 (*_STABLE) is read-only hardware status on STMP3770
            nxt = (nxt & ~0x40) | (cur & 0x40)
            value = (v & ~(0xff << shift)) | ((nxt & 0xff) << shift)
            if lane == 0 and alias == 0:
                self.frac_pending = not self.stall_frac
            self.put(FRAC, value)
            self.trace.append((FRAC, value))
            return
        assert size == 4, (hex(addr), size)
        reg, alias = addr & ~15, addr & 15
        v = self.get(reg)
        value = val if alias == 0 else v | val if alias == 4 else v & ~val if alias == 8 else v ^ val
        if reg == CPU and alias == 4 and self.drop_cpu_set:
            value = v  # write rejected or lost while the reference stalls
        if reg == CPU:
            assert value & 1023, 'CPU divider reached zero'
        self.put(reg, value)
        self.trace.append((reg, value))


def high_board(path):
    b = SoC(path)
    b.setup(GOOD)
    b.trace = []
    b.put(b.sym['g_pwr_profile'], 2)
    b.put(b.sym['g_pwr_vddd_target_mv'], 1475)
    b.put(CPU, 1 | (1<<16))
    b.put(FRAC, 20)
    b.put(VDDD, 27)
    b.call('clkctrl_set_boot_floor', 1)
    return b


def state(b):
    return b.get(CPU)&1023, b.get(FRAC)&63, b.get(VDDD)&31


def policy(path):
    for mode in range(3):
        b = high_board(path)
        b.call('slowDownEnable', mode)
        b.trace.clear()
        assert b.call('portPowerUpdateForBattery', 1440) == 0
        assert state(b) == (mode+1,20,27)
        assert not [a for a,v in b.trace if a in (VDDD,CPU,FRAC)]
        b.call('setCPUDivider', 1)
        assert state(b) == (mode+1,20,27)  # direct request cannot undo the user limit
        b.call('clkctrl_set_brownout_floor_isr', 4)
        assert state(b) == (4,20,27)
        b.call('clkctrl_clear_brownout_floor')
        b.trace.clear()
        assert b.call('portPowerUpdateForBattery', 1080) == 1
        assert state(b) == (mode+1,30,23)
        clk = next(i for i,(a,v) in enumerate(b.trace) if a == FRAC and v&63 == 30)
        drop = next(i for i,(a,v) in enumerate(b.trace) if a == VDDD and v&31 < 27)
        assert clk < drop
        b.trace.clear()
        assert b.call('portPowerUpdateForBattery', 1024) == 1
        assert state(b) == (max(2,mode+1),30,20)
        b.call('clkctrl_set_boot_floor', 2)
        assert b.get(CPU)&1023 >= 2
        b.call('clkctrl_set_boot_floor', 1)
        b.put(STS, 0x10)  # restore high adaptive rail on USB, keep same user divider
        b.trace.clear()
        assert b.call('portPowerUpdateForBattery', 0) == 1
        assert state(b) == (mode+1,20,27)
        rise = next(i for i,(a,v) in enumerate(b.trace) if a == VDDD and v&31 == 27)
        boost = next(i for i,(a,v) in enumerate(b.trace) if a == FRAC and v&63 == 20)
        assert rise < boost

    # On weak battery the governor must never lower VDDD until clock
    # changes are confirmed; inject a busy source, a lost SET and no PLL latch.
    for fault in ('busy','drop','unstable'):
        b = high_board(path)
        if fault == 'busy':
            b.put(CPU,b.get(CPU)|0x20000000)
        if fault == 'drop':
            b.drop_cpu_set = True
        if fault == 'unstable':
            b.stall_frac = True
        b.trace.clear()
        assert b.call('portPowerUpdateForBattery', 1000, count=2000000) == 0
        assert b.get(VDDD)&31 == 27
        assert not [x for x in b.trace if x[0] == VDDD]
        if fault in ('drop','busy'):
            assert b.get(CPU)&1023 == 1
        else:
            assert b.get(SEQ)&128
    b = high_board(path)
    b.call('portPowerUpdateForBattery',1080)
    b.stall_frac = True
    assert b.call('portPowerUpdateForBattery',1440,count=2000000) == 0
    assert b.get(SEQ)&128 and b.get(VDDD)&31 == 27
    b.stall_frac = False
    assert b.call('portPowerUpdateForBattery',1200,count=2000000) == 1
    assert not b.get(SEQ)&128 and state(b) == (1,30,23)

    # False-07H (VDD5V_GT_VDDIO=1, LINREG_OK=0) on battery must still step down DVFS,
    # while real USB (LINREG_OK=1) restores HIGH and LINREG_OK 1->0 hands back to battery.
    b = high_board(path)
    b.put(STS, 0x10)
    assert b.call('portPowerUpdateForBattery', 1080) == 1
    assert state(b) == (1, 30, 23)
    assert b.call('portPowerUpdateForBattery', 1024) == 1
    assert state(b) == (2, 30, 20)
    b.put(STS, 0x210)
    assert b.call('portPowerUpdateForBattery', 1200) == 1
    assert state(b) == (1, 20, 27)

    b = high_board(path)
    b.put(b.sym['g_pwr_profile'], 0)
    b.put(b.sym['g_pwr_vddd_target_mv'], 1300)
    b.put(VDDD, 20)
    b.put(FRAC, 30)
    b.put(CPU, 2 | (1 << 16))
    b.put(BAT, (1080 // 8) << 16)
    b.put(0x80044010, 1)  # ENABLE_DCDC=1
    b.u.mem_write(b.sym['g_pwr_bo_locked_on_batt'], b'\x01')
    b.u.mem_write(b.sym['g_pwr_5v_change_pending'], b'\x01')
    usb_notifies = []
    stub(b, 'portLRADCConvCh', lambda _: 1)
    stub(b, 'usb_service_notify_5v', lambda v: usb_notifies.append(v))
    b.u.ctl_flush_tb()
    b.put(STS, 0x210)  # Real USB plug-in (LINREG_OK=1)
    b.call('portPowerService100ms')
    assert (b.get(VDDD) & (1 << 20)) != 0 and (b.get(0x80044010) & 1) == 0
    assert b.u.mem_read(b.sym['g_pwr_using_5v_rail'], 1)[0] == 1
    assert b.u.mem_read(b.sym['g_pwr_bo_locked_on_batt'], 1)[0] == 0
    assert state(b) == (1, 20, 27) and usb_notifies == [1]
    b.put(STS, 0x10)  # Unplug with stuck VDD5V_GT_VDDIO=1, LINREG_OK=0
    b.call('portPowerService100ms')
    assert (b.get(VDDD) & (1 << 20)) == 0 and (b.get(0x80044010) & 1) != 0
    assert b.u.mem_read(b.sym['g_pwr_using_5v_rail'], 1)[0] == 0
    assert state(b) == (1, 30, 23) and usb_notifies == [1, 0]
    print('PASS frequency-only modes, adaptive VDDD ordering, clock fault aborts, false-07H DVFS & LINREG_OK handover')


def same_shutdown(path):
    for fn, marker, elapsed in (('portBoardPowerOffUser', PWD, 15), ('portBoardResetUser', RESET, 0)):
        reference = None
        for mode in range(3):
            b = high_board(path)
            b.call('slowDownEnable',mode)
            stub(b,"board_safe_ftl_sync",lambda _:True)
            b.u.ctl_flush_tb()
            stub(b,'vTaskDelay',lambda _: None)
            stub(b,'portOnKeyPressed',lambda _: False)
            b.setup((0x10121 & ~LOCK) | AUTO)
            b.call(fn)
            assert b.cut == marker and b.get(SEC) == INITIAL and b.get(P0) == 0x121
            ops = b.ops()
            if reference is None:
                reference = ops
            assert reference == ops
            # Model a still-powered analog domain; don't fabricate retention.
            b.setup(b.get(P0),sec=b.get(SEC)+elapsed)
            b.call('rtc_boot_sample')
            if 'boot_phase' in b.sym:
                b.call('rtc_begin_refresh')
                b.advance(5000)
            b.call('portRTC_init')
            assert b.swi(0xef2e) == INITIAL+elapsed and all(a==BASE+4 for a,v in b.ops()) and b.now <= 20000
    print('PASS identical controlled input and RTC writes across all three modes, software reset and off/wake')


def lcd_test(path, mv, power=0, *, sag=None, profile=2, seq=0, early=0, adc_ok=True, poll=False):
    b = SoC(path)
    obs = []
    def note(tag,arg):
        obs.append((tag,arg))
        if sag and (tag,arg) == ('cmd',0x11):
            if sag == 'irq':
                b.put(b.sym['g_pwr_bo_seq'],1)
            elif sag == 'irq-clear':
                b.put(STS,0x20)
                b.put(b.sym['g_pwr_bo_seq'],1)
                b.put(STS,0)
            elif sag == 'usb':
                b.put(STS,0x10)
            elif sag == 'weak':
                b.put(BAT,120<<16)
            elif sag == 'medium':
                b.put(BAT,155<<16)
            else:
                b.put(STS,0x20)
    for n,tag in (('LCDIF_CMD8','cmd'),('LCDIF_DAT8','dat'),('vTaskDelay','wait')):
        stub(b,n,lambda arg,t=tag: note(t,arg))
    for name in b.sym:
        if name.startswith('LCDIF_ReadDAT') or name in ('portEnableIRQ', 'printf', 'iprintf',
                                                       'portDispClean'):
            stub(b,name,lambda _: 0)
    calls=[]
    def adc(channel):
        calls.append(channel)
        return 1 if adc_ok else 0
    stub(b,'portLRADCConvCh',adc)
    b.trace = []
    b.setup(GOOD)
    b.put(BAT,(mv//8)<<16)
    b.put(STS,power)
    b.put(b.sym['g_pwr_profile'],profile)
    b.put(b.sym['g_pwr_bo_seq'],seq)
    b.put(b.sym['rtc_boot_diag'],early<<22)
    b.call('portDispDeviceInit')
    waits = [v for k,v in obs if k=='wait']
    writes = [(k,v) for k,v in obs if k!='wait']
    assert all(('cmd',x) in writes for x in (0xd7,0xe0,0xe3,0xe1,0x11,0x28,0x29))
    assert obs[0:2] == [('wait',2),('wait',130)]
    reset_edges = [v&1 for a,v in b.trace if a == LCD1]
    assert reset_edges[-2:] == [0,1]
    if poll:
        assert calls == [7,7]
    return waits, writes


def lcd(path, old=None):
    fast, medium, slow = [2,130,17,27,40,44], [2,130,25,35,175], [2,130,100,100,500]
    ref = lcd_test(path,1424,poll=True)[1]
    # At the PMU's 8 mV resolution, NO code below 1300 can take
    # the accelerated path, even with a forced high initial profile.
    for code in range(163):
        assert lcd_test(path,code*8)==(slow,ref)
    for mv,power,expected in ((1424,0,fast),(1304,0,fast),(1296,0,slow),(1224,0,slow),
                              (1216,0,slow),(900,0,slow),(0,0x10,slow),(1400,0x10,slow),
                              (1400,0x1000,slow),(1400,0x20,slow),(1400,0x40,slow),(1400,0x80,slow)):
        waits,writes=lcd_test(path,mv,power)
        assert waits==expected and writes==ref,(mv,power,waits)
        if old:
            earlier,old_writes=lcd_test(old,mv,power)
            assert earlier == (medium if mv>=1300 and not power else slow)
            assert old_writes==writes
            if mv in (1424,1296,900,0):
                print('panel + serial F2 wait:', mv, 'mV', hex(power), sum(earlier)+100, '->',
                      sum(waits),'nominal ticks; identical panel bytes')
    print('PASS conservative timing for all 163 battery codes 0..1296 mV')
    for changes in (dict(profile=0), dict(profile=1), dict(seq=1),dict(early=8),dict(adc_ok=False)):
        assert lcd_test(path,1424,**changes)==(slow,ref)
    for sag in ('irq','irq-clear','bo','weak','usb','medium'):
        waits,writes=lcd_test(path,1424,sag=sag)
        assert waits==fast[:-1]+[461] and writes==ref
    print('PASS fresh load, earlier & transient BO, sag, ADC timeout, <=1296 mV and USB guards')


def integrated(path,old=None):
    """Exercise startup/display/seconds as connected service phases.
    Emulate the scheduler waits, not NAND, bus physics, or CPU time.
    """
    from rtc import X24, BUSY
    for initial, sec, tag in ((0x121,INITIAL,'warm'),(0x100,0,'cold'),(0x10121,INITIAL,'legacy')):
        for mv,power in ((1424,0),(1296,0),(900,0),(0,0x10)):
            results=[]
            for image in ((old,path) if old else (path,)):
                b=SoC(image)
                b.trace=[]
                b.setup(initial,sec=sec)
                b.put(BAT,(mv//8)<<16)
                b.put(STS,power)
                b.put(b.sym['g_pwr_profile'],2 if mv>=1220 or power else 0)
                b.call('rtc_boot_sample')
                async_boot = 'boot_phase' in b.sym
                if async_boot:
                    b.call('rtc_begin_refresh')
                    b.advance(5000)
                b.call('portRTC_init')
                waits=[]
                for name in b.sym:
                    if name.startswith('LCDIF_ReadDAT') or name in ('portEnableIRQ', 'printf','iprintf',
                            'portDispClean','portDispSetIndicate','DisplaySetIndicate',
                            'vTaskPrioritySet','LCDIF_CMD8','LCDIF_DAT8'):
                        stub(b,name,lambda _: 0)
                stub(b,'portLRADCConvCh',lambda _:1)
                stub(b,'xQueueGenericCreate',lambda _:1)
                def delay(n):
                    if b.phase=='main':
                        if sum(waits)>=(5000 if async_boot else 3000):
                            b.cut='done'
                            b.u.emu_stop()
                            return
                        fast_unlock = 'portPowerFastUnlockOK' in b.sym and (mv >= 1300 or ((power & 0x10) and (power & 0x200)))
                        if fast_unlock:
                            assert n == 100, (mv, power, waits, n)
                        else:
                            assert n==(1000 if not waits else 100), (mv, power, waits, n)
                    waits.append(n)
                    b.advance(n*1000)
                b.phase='panel'
                stub(b,'vTaskDelay',delay)
                b.put(b.sym['g_boot_events'],1)
                def ready(_):
                    if not async_boot:
                        assert b.analog == (0x10121 if image==old else 0x121)
                    assert b.resets == 0
                    b.cut='ready'
                    b.u.emu_stop()
                stub(b,'xEventGroupSetBits',ready)
                b.call('vDispSvc')
                assert b.cut=='ready'
                assert not b.analog & X24 and b.get(SEC)==sec
                assert not any(a == SEC for a,v in b.ops())
                # F2 delay budget is independently checked in rtc.boot_keys.
                results.append(b.now + (100000 if image==old else 0))
                if image == old:
                    continue
                b.cut=None
                assert b.swi(0xef30)==BUSY
                stub(b,'xEventGroupWaitBits',lambda _:1)
                for name in ('setHCLKDivider','portChargeEnable','portPowerCompleteBoot',
                             'battery_mon_step','update_cpu_freq', 'usb_service_is_active',
                             'portPowerService100ms','flush_usb_log_once'):
                    if name in b.sym:
                        stub(b,name,lambda _:0)
                b.phase='main'
                waits.clear()
                b.u.ctl_flush_tb()
                b.call('vMainThread')
                assert b.cut=='done'
                if async_boot:
                    assert b.analog == b.get(P0) == 0x121
                    assert b.swi(0xef30)==0x121 and b.get(SEC)==b.seconds==sec+b.msec//1000000
                    assert b.resets==0 and not any(a==SEC or a==P0+4 and v&X24 for a,v in b.ops())
                else:
                    assert b.swi(0xef30)==0x121 and b.get(SEC)==sec+3
            print('RTC + LCD + F2 wait model',tag,mv,'mV:',*results,'us')
            assert len(results)==1 or results[-1] < results[0]
    print('PASS linked vDispSvc -> DISP_READY, then vMainThread fast unlock (>=1300mV/USB) or 1000ms floor (<=1296mV)')


if __name__ == '__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('loader',type=Path,nargs='+')
    p.add_argument('--baseline',type=Path)
    args=p.parse_args()
    for l in args.loader:
        policy(l)
        same_shutdown(l)
        lcd(l,args.baseline)
        integrated(l,args.baseline)
