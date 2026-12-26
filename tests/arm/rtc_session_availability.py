"""Replay real linked ARM UI through FIFO/user keys with injected RTC and loader returns.
TIMROT tick, RTC samples, Loader shutdown return and LCD panel are models.
"""
import sys
from desktop_panel import Desktop, Volume, string
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_SP

U32 = 0xffffffff
OFFER, FTL, BUSY = U32-3, U32-4, U32-1

def before(d, name, f, *, stub=False):
    a = d.sym[name]
    if stub:
        d.u.mem_write(a & ~1, bytes.fromhex('7047' if a & 1 else '1eff2fe1'))
    def call(u, *_):
        val = f(u)
        if val is not None:
            u.reg_write(UC_ARM_REG_R0, val)
    d.u.hook_add(UC_HOOK_CODE, call, begin=a & ~1, end=a & ~1)
    d.u.ctl_flush_tb()

def desk(elf, raw=None):
    d = Desktop(elf, Volume())
    # Default desktop fixture runs no system scheduler. Drive its *real*
    # xTaskGetTickCount getter's backing tick counter.
    d.ticks = 0
    d.timed = lambda k='.', ticks=0, **kwargs: timed(d, k, ticks, **kwargs)
    d.drawn, d.ops, d.sets, d.reads = [], [], [], []
    if raw is not None:
        d.sec = raw
    def capture(u, ofs):
        t = string(u, d.c.read32(u.reg_read(UC_ARM_REG_SP) + ofs), 50)
        d.drawn.append(t)
    before(d, '_ZN10UI_Display13draw_text_rawEiihhsPKc', lambda u: capture(u, 8))
    before(d, '_ZN10UI_Display17draw_text_clippedEiiihhsPKc', lambda u: capture(u, 12))
    if '_ZN10UI_Display18draw_text_centeredEiiihhsPKc' in d.sym:
        before(d, '_ZN10UI_Display18draw_text_centeredEiiihhsPKc', lambda u: capture(u, 12))
    before(d, 'll_rtc_get_sec', lambda u: d.reads.append(d.ticks))
    before(d, 'll_rtc_set_sec', lambda u: d.sets.append(u.reg_read(UC_ARM_REG_R0)))
    def ret(label, value):
        d.ops.append(label)
        return value
    d.off, d.quick, d.flash = BUSY, 0, 0
    before(d, 'puts', lambda u: 0, stub=True)
    before(d, 'll_flash_sync', lambda u: d.flash)
    before(d, 'll_power_off', lambda u: ret('off',d.off), stub=True)
    before(d, 'll_power_off_clockless', lambda u: ret('quick',d.quick), stub=True)
    before(d, 'waitModalKey', lambda u: ret('wait',80), stub=True)
    return d

def timed(d,k,ticks,**kwargs):
    d.ticks = (d.ticks+ticks) & U32
    d.u.mem_write(d.sym['xTickCount'],d.ticks.to_bytes(4,'little'))
    d.drawn.clear()
    img = d.verify(k,delta=0,**kwargs)
    return img

def marker(d, s):
    assert any(s == line for line in d.drawn), (s,d.drawn)

def degraded(elf):
    d = desk(elf,U32)
    d.rtc_diag, d.rtc_pre = 0x40000000, 0
    d.timed('F6')
    marker(d,b'~ Session clock')
    assert not any(x.startswith((b'PRE:',b'RTC:')) for x in d.drawn)
    marker(d,b'~00:00')
    d.timed('F5 SH DOWN ENTER')
    assert d.num('clock_edit_mode')
    assert any(b'Session only' in x for x in d.drawn), d.drawn
    d.timed('UP ENTER')
    marker(d,b'~01:00')
    assert not d.sets and d.sec == U32
    for _ in range(12):
        d.timed(ticks=10)
    marker(d,b'~01:00')
    d.timed('HOME',ticks=6000)
    marker(d,b'~01:01')
    # An explicitly set session remains in effect even if the hardware resumes.
    d.rtc_diag, d.sec = 0x121, 11*3600
    d.timed(ticks=100)
    marker(d,b'~01:01')
    assert not d.sets
    print('PASS b21-like BUSY / invalid PRE through F6; editable Set, session tick, no SET SWI, session edit survives RTC recovery')

def recover(elf):
    d = desk(elf,U32)
    d.timed()
    d.reads.clear()
    for _ in range(17):
        d.timed(ticks=3)
    assert len(d.reads) == 1, d.reads
    d.sec = 13*3600
    d.timed(ticks=50)
    marker(d,b'13:00')
    d.timed('F5 SH DOWN ENTER')
    d.timed('RIGHT RIGHT UP ENTER')
    assert d.sec == 13*3600+1 and d.sets == [13*3600+1]
    # A readable-but-frozen counter must also be detected.
    d.timed(ticks=350)
    marker(d,b'~13:00')
    print('PASS no repeated stale poll burst; unedited RTC recovery and real clock SET; stuck numeric seconds fallback')

def wrap(elf):
    # Keep idle shutdown out of this synthetic jump. Model adjacent iterations
    # either side of FreeRTOS's actual 32-bit tick rollover.
    d = desk(elf, 23*3600+59*60+58)
    before(d,'config_get_auto_off_min',lambda _u:0,stub=True)
    d.timed(ticks=U32-99)
    marker(d,b'23:59')
    d.sec = U32
    d.timed(ticks=100)
    marker(d,b'~23:59')
    d.timed(ticks=100)
    marker(d,b'~00:00')
    print('PASS unsigned scheduler tick wrap and displayed day rollover')

def power(elf):
    d = desk(elf,U32)
    d.rtc_diag = 0x40000000
    d.off = OFFER
    d.mv = 850
    for _ in range(14):
        d.timed(ticks=100)
    assert d.ops == []
    d.timed(ticks=100)
    assert d.ops == ['off'], d.ops
    for _ in range(10):
        d.timed(ticks=100)
    assert d.ops == ['off']
    # Failure hasn't trapped the UI, and user's own request can use -4.
    d.timed('F5')
    d.timed('HOME')
    d.timed('SH ON')
    assert d.ops == ['off','off','quick'], d.ops
    d.off = BUSY
    d.timed('SH ON')
    assert d.ops[-1] == 'off' and 'wait' not in d.ops
    d.off = FTL
    d.timed('SH ON')
    assert d.ops[-2:] == ['off','wait'], d.ops
    d.mv = 0
    d.timed(ticks=100)
    d.ops.clear()
    for _ in range(18):
        d.timed(ticks=100)
    assert not d.ops, d.ops
    print('PASS 15 low-voltage samples despite RTC BUSY, no unattended -4 or modal wait; cooldown, desktop responsive, manual QuickOff and FTL branch, USB exempt')

def idle(elf):
    d = desk(elf,U32)
    before(d,'config_get_auto_off_min',lambda _u: 5,stub=True)
    d.flash = 1
    d.timed(ticks=30000)
    assert d.ops == [],d.ops
    d.timed(ticks=100)
    assert d.ops == [],d.ops
    d.flash = 0
    d.timed(ticks=29900)
    assert d.ops == ['off'],d.ops
    d.timed('F6')
    d.timed(ticks=100)
    assert d.ops == ['off'],d.ops
    print('PASS idle auto-off uses monotonic ticks, unattended storage failure avoids shutdown and modal wait, timer restarts')

def apps(elf):
    from fatfs import FatFs
    from keypad import run
    from python_app import PythonKeys
    from surface import Surface

    def install(c):
        ops, text = [], []
        before(c,'ll_rtc_get_sec',lambda _u:U32,stub=True)
        before(c,'ll_get_bat_voltage',lambda _u:850)
        before(c,'config_get_auto_off_min',lambda _u:0,stub=True)
        before(c,'ll_cpu_slowdown_enable',lambda _u:0,stub=True)
        before(c,'ll_flash_sync',lambda _u:0,stub=True)
        before(c,'puts',lambda _u:0,stub=True)
        def off(_):
            ops.append('off')
            return OFFER
        before(c,'ll_power_off',off,stub=True)
        def unwanted(_):
            raise AssertionError('automatic poweroff entered manual/clockless path')
        before(c,'waitModalKey',unwanted,stub=True)
        before(c,'ll_power_off_clockless',unwanted,stub=True)
        def capture(u):
            text.append(string(u,c.read32(u.reg_read(UC_ARM_REG_SP)+8),60))
        before(c,'_ZN10UI_Display13draw_text_rawEiihhsPKc',capture)
        return ops,text

    def tick(c,n):
        c.u.mem_write(c.sym['xTickCount'],(n*100).to_bytes(4,'little'))

    calc_state = {}
    def observe(c,key,_fb):
        if key is None:
            calc_state['ops'],calc_state['drawn'] = install(c)
            # The desktop test covers all 15 samples. For the real Calc
            # exit path, enter the loop just before the final sample.
            c.u.mem_write(c.sym['_ZL15g_low_batt_secs'],bytes([14]))
            before(c,'SystemCheckAutoPowerOff',lambda _:tick(c,1))
    run(elf,FatFs({}),'.',observe=observe)
    assert calc_state['ops'] == ['off'],calc_state
    assert b'~00:00' in calc_state['drawn']
    print('PASS actual Calc UI under cold invalid RTC has ~00:00 and exits on monotonic low-battery check')

    for name, app in (('Python',PythonKeys(elf,{})),('3D',Surface(elf,direct=True))):
        ops,_ = install(app.c)
        for i in range(1,15):
            tick(app.c,i)
            app.tick('.')
            assert not ops
        tick(app.c,15)
        app.tick('.',exit=True)
        assert ops == ['off'], (name,ops)
        print(f'PASS actual {name} UI returns for low-battery auto-off even though RTC is invalid')

def workbench(elf):
    from fatfs import FatFs
    from keypad import run

    for action, name in (('F6',b'Complete / Commands'),('F5',b'Lab   0:Constants')):
        for degraded in (False,True):
            raw = U32 if degraded else 12*3600+34*60+56
            expected = b'~00:00' if degraded else b'12:34'
            drawn, opening = [], []
            def observe(c,key,_fb):
                if key is None:
                    before(c,'ll_rtc_get_sec',lambda _u:raw,stub=True)
                    def capture(u):
                        text = string(u,c.read32(u.reg_read(UC_ARM_REG_SP)+12),50)
                        pos = tuple(u.reg_read(UC_ARM_REG_R0+i) for i in (1,2,3))
                        if pos[1] in (0,3):
                            drawn.append((text,pos))
                    before(c,'_ZN10UI_Display17draw_text_clippedEiiihhsPKc',capture)
                elif key == action:
                    opening.extend(drawn)
                    drawn.clear()
                else:
                    drawn.clear()
            run(elf,FatFs({}),f'SH {action} ON HOME',observe=observe)
            assert any(text == name for text,_ in opening), (name,opening)
            match = [pos for text,pos in opening if text == expected]
            assert match and all(y==3 and w==6*len(expected) and x+w<=256 for x,y,w in match), (name,expected,opening)
        print(f'PASS {name.decode()} draws exact healthy HH:MM and degraded ~HH:MM in width-bounded top bar')

if __name__ == '__main__':
    for f in (degraded, recover, wrap, power, idle, apps, workbench):
        f(sys.argv[1])
