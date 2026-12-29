"""Linked-ARM asynchronous RTC matrix. DIGCTL/RTC clocks and scheduler are models."""
from argparse import ArgumentParser
from pathlib import Path
from rtc import (Board, stub, boot_keys, keys, reboot_chord, BASE, US, GOOD, BAD, XTAL, ALT,
                 ERR, BUSY, PRE_VALID, PRE_ZERO, PRE_LOST, PRE_COLD, CTRL, SEC, P0, MS, STATUS,
                 FORCE, NEW, STALE, SRC, X32, X24, RATE, LOCK, AUTO, GATE, RESET_RTC, U32,
                 INITIAL, POWER_STS, PWD, RESET)

def progress(b, period=100000):
    b.advance(period)
    t=len(b.writes)
    at=b.now
    b.call('rtc_check_seconds')
    assert b.now-at <= 1000, ('blocked main RTC call', b.now-at)
    assert len(b.writes)-t <= 1, ('multiple analog writes in service quantum',b.writes[t:])

def drive(b, n=60, first=True):
    # Real linked MainThread waits 1 s after FTL + DISP joining,
    # then executes exactly one check after each 100 ms wait.
    if first:
        b.advance(1000000)
    for _ in range(n):
        progress(b)

def start(elf, p0=GOOD, stat=0, *, panel=260000, power=0, alter=None, **kwargs):
    b=Board(elf)
    assert 'boot_phase' in b.sym, 'not an async loader ELF'
    b.setup(p0,stat,**kwargs)
    b.put(US,0xffff8000)
    b.put(POWER_STS,power)
    b.call('rtc_boot_sample')
    if alter:
        alter(b)
    b.call('rtc_begin_refresh')
    b.advance(5000) # separately model parallel board initialization once.
    at=b.now
    b.call('portRTC_init')
    assert b.now-at <= 1000, ('blocked portRTC_init',b.now-at)
    b.advance(panel)
    at=b.now
    b.call('rtc_after_panel')
    assert b.now-at <= 1000, ('blocked RTC on display service',b.now-at)
    assert b.now < panel+18000
    assert b.resets == 0
    return b

def writes_ok(b):
    assert b.resets==0
    assert all((a,v)==(CTRL+4,FORCE) or a in (P0+4,P0+8) for a,v in b.ops())
    assert all(v in (SRC,X32) for a,v in b.ops() if a==P0+4)
    assert all(not (v & ~(LOCK | AUTO | RATE | X24 | SRC | 0xc000 | 0x86)) for a,v in b.ops() if a==P0+8)
    pos={ (a,v):t for a,v,t in b.writes }
    if (P0+4,X32) in pos and (P0+4,SRC) in pos:
        assert pos[P0+4,SRC] >= pos[P0+4,X32]+260000
    assert not b.cut
    assert b.ops().count((P0+4,SRC))<=1 and b.ops().count((P0+4,X32))<=1

def matrix(elf):
    preserved=0x12402300
    for dest in (0,XTAL,ALT,XTAL|ALT):
        for p0 in (BAD,GOOD|LOCK,GOOD|X24,GOOD,X24,SRC,X32,0):
            initial=p0|preserved
            b=start(elf,initial,dest)
            assert (b.swi(0xef30) & BUSY) and b.swi(0xef32)&PRE_VALID
            drive(b)
            final=GOOD|preserved
            assert b.analog == b.get(P0) == final,(p0,dest,b.writes)
            assert b.swi(0xef30) == dest | (final & 0x3ffff)
            assert b.swi(0xef2e) == b.seconds == b.get(SEC)
            b.put(b.sym['xTickCount'],0xabc123)
            assert b.swi(0xef07)==0xabc123
            assert b.ops()[0]==(CTRL+4,FORCE)
            writes_ok(b)
    print('PASS async 32 warm/cold/source/strap combinations; unrelated P0 preserved, separate scheduler milliseconds and 1 Hz seconds')

def negative(elf):
    cases=[
      ('missing warm crystal',GOOD,0,dict(start=10**12,sec=0),ERR|X32),
      ('missing cold crystal',0,0,dict(start=10**12,sec=0),ERR|X32),
      ('slow mux',0,0,dict(delay={(P0+4,SRC):425000}),GOOD),
      ('stalled mux',0,0,dict(stall=(P0+4,SRC)),BUSY),
      ('Mux write lost',0,0,dict(ignore=(P0+4,SRC)),ERR|X32),
      ('late 32k enable',0,0,dict(delay={(P0+4,X32):160000}),GOOD),
      ('stalled 32k enable',0,0,dict(stall=(P0+4,X32)),BUSY),
      ('32k enable rejected shadow and master',0,0,dict(ignore=(P0+4,X32),ignore_shadow=True),ERR),
      ('32k enable rejected master, shadow retained',0,0,dict(ignore=(P0+4,X32)),GOOD),
      ('late oscillator',0x100,0,dict(start=2300000,sec=0),GOOD|0x100),
      ('b21-like NEW and STALE',0,NEW|STALE,{},BUSY),
      ('stale-only unresolved',GOOD,STALE,dict(copy_delay=None),BUSY),
      ('stale-only recover',GOOD,STALE,dict(copy_delay=25000),GOOD),
      ('unrelated stale recover',GOOD,1<<16,dict(copy_delay=25000),GOOD),
      ('all stale recover',GOOD,0xff0000,dict(copy_delay=25000),GOOD),
      ('suppressed copy',GOOD,STALE,dict(ctrl=64),BUSY),
      ('long warm master copy',GOOD,0,dict(copy_delay=500000),GOOD),
    ]
    for tag,p0,stat,kw,expect in cases:
        b=start(elf,p0,stat,**kw)
        drive(b,n=80)
        diag=b.swi(0xef30)
        assert diag == expect,(tag,hex(diag),hex(expect),b.writes)
        if tag in ('b21-like NEW and STALE','suppressed copy'):
            assert b.swi(0xef2e)==U32 and not b.ops()
        if tag.startswith('missing'):
            assert not b.analog&SRC and not b.analog&X24 and b.seconds>0
        if tag in ('stale-only recover','unrelated stale recover','all stale recover','long warm master copy'):
            assert b.ops()==[(CTRL+4,FORCE)]
        writes_ok(b)
    print('PASS async 17 delayed/missing/blocked-write/suppress/copy faults, bounded phase service and no hazardous writes')

def snapshots(elf):
    for p, sec, bo, cold in ((0x10121,INITIAL,0,False),(0x100,0,0x10e0,True)):
        b=start(elf,p,sec=sec,ctrl=GATE|RESET_RTC,power=bo)
        expected=p|PRE_VALID|(PRE_ZERO if not sec else 0)|((15<<22) if bo else 0)
        drive(b)
        assert b.swi(0xef32)==expected|(PRE_COLD if cold else 0)
        assert b.get(P0)==GOOD|(p&0x100) and b.swi(0xef2e) >= sec
        writes_ok(b)
    # Shadow echo and true analog master differ before FORCE. Preserve master.
    for p, sec, master, expect in (
        (0x100,0,(0x10121,INITIAL),0x100|PRE_VALID|PRE_ZERO|PRE_LOST),
        (0x10121,INITIAL,(0x100,0),0x10121|PRE_VALID|PRE_LOST|PRE_COLD),
    ):
        b=start(elf,p,sec=sec,master=master)
        drive(b)
        assert b.swi(0xef32)==expect,(p,hex(b.swi(0xef32)))
        assert b.swi(0xef30)==0x121 and b.swi(0xef2e)==b.seconds
        assert b.seconds>=master[1] and b.seconds-master[1]<10
        assert ((P0+4,SRC) in b.ops()) == bool(expect&PRE_COLD)
        writes_ok(b)
    for initial in (0,GOOD):
        b=start(elf,initial,sec=U32-1)
        drive(b)
        assert b.swi(0xef30)==GOOD and b.swi(0xef2e)==b.seconds and b.seconds<8
        writes_ok(b)
    # PRE-invalid stays invalid; never synthesize zero from stale shadow.
    b=start(elf,0x100,STALE,sec=0,master=(GOOD,INITIAL))
    assert not b.swi(0xef32)&(PRE_VALID|PRE_ZERO)
    drive(b)
    assert b.swi(0xef30)==GOOD and b.swi(0xef2e)==b.seconds>=INITIAL
    print('PASS earliest gated-reset PRE, factory/legacy flags, analog-vs-shadow mismatch both directions, real zero and SEC rollover')

def seconds_and_runtime(elf):
    b=Board(elf)
    queued=[]
    stub(b,'enqueue_llapi_from_swi',lambda n:queued.append(n))
    b.u.ctl_flush_tb()
    for status,ctrl,expected in (
        (0,0,INITIAL),(NEW,0,U32),(STALE,0,U32),(NEW|STALE,0,U32),
        (1<<8,0,INITIAL),(1<<16,0,INITIAL),(0,GATE,U32),
        (0,RESET_RTC,U32),(0,64,U32)):
        b.setup(GOOD,status,ctrl=ctrl)
        b.put(US,0xffff8000)
        n=b.now
        assert b.swi(0xef2e)==b.call('rtc_get_seconds')==expected
        assert b.now==n and not queued and not b.ops()
        b.swi(0xef2f)
        assert queued==[0xef2f]
        queued.clear()
    for cfg,out in ((dict(delay=260000),13),(dict(ignore=(SEC,13)),INITIAL)):
        b=Board(elf); b.setup(GOOD,**cfg)
        b.call('rtc_set_seconds',13)
        assert b.get(SEC)==b.seconds==out and b.ops()==[(SEC,13),(CTRL+4,FORCE)]
    b=Board(elf); b.setup(GOOD,stall=(SEC,13))
    b.call('rtc_set_seconds',13)
    assert 310000 <= b.now < 315000 and b.ops()==[(SEC,13)]
    for jump in (1,8,-1):
        b=start(elf,GOOD,start=10**12)
        assert b.get(b.sym['boot_phase'])&0xff == 0
        b.advance(2150000)
        b.put(SEC,INITIAL+jump)
        progress(b)
        if jump==1:
            assert b.swi(0xef30)==BUSY
            for _ in range(19):
                progress(b)
        assert b.swi(0xef30)==ERR|GOOD,(jump,b.now,b.writes)
        writes_ok(b)
    b=start(elf,GOOD,start=10**12)
    b.advance(2100000)
    b.call('rtc_set_seconds',INITIAL+3)
    progress(b)
    assert b.swi(0xef30)==BUSY
    for _ in range(26): progress(b)
    assert b.swi(0xef30)==ERR|X32
    print('PASS fast GET (no queue, wait, write), SET still queued, finite write timeout, invalid 1 Hz jumps and manual edit rebasing')

def runtime_shutoff(elf):
    # Explicitly inject the prerequisite FTL completion and released ON.
    # R3: best-effort RTC preparation never vetoes power-off or reboot.
    for delay in (3000, 95000, 325000):
        b=start(elf,GOOD)
        drive(b)
        stub(b,'board_safe_ftl_sync',lambda _:True)
        stub(b,'portOnKeyPressed',lambda _:0)
        stub(b,'vTaskDelay',lambda n:b.advance(n*1000))
        b.copy_delay=delay
        b.u.ctl_flush_tb()
        prior=len(b.ops())
        t0=b.now
        b.call('portBoardPowerOffUser')
        assert b.cut==PWD and not b.ops()[prior:] and (b.now-t0)<=30000

    # Clean healthy RTC: 0 us fast path, 0 writes.
    b=start(elf,GOOD)
    drive(b)
    prior=len(b.ops())
    t0=b.now
    b.call('rtc_prepare_poweroff',1)
    assert b.now==t0 and b.ops()[prior:]==[]

    # Pending NEW write gets bounded commit wait; unsafe OFFPOL gets cleared.
    b=start(elf,GOOD|AUTO)
    drive(b)
    b.put(P0, GOOD|AUTO|0x06)
    b.analog = GOOD|AUTO|0x06
    prior=len(b.ops())
    b.call('rtc_prepare_poweroff',1)
    assert b.ops()[prior:]==[(P0+8, 0x30096),(CTRL+4,FORCE)] and (b.analog & 0x30096)==0

    # Stuck/gated/suppressed/failed RTC: gated or suppressed skips polling, 0 writes, cuts cleanly.
    for ctrl,flag in ((RESET_RTC,0),(GATE,0),(64,0)):
        b=Board(elf)
        b.setup(BAD,flag,ctrl=ctrl)
        b.u.mem_write(b.sym['state'], b'\x00')
        t0=b.now
        b.call('rtc_prepare_poweroff',1)
        assert b.now==t0 and not b.ops() and not b.resets

    for name in ('portRTC_init','rtc_set_seconds'):
        for ctrl,flag in ((RESET_RTC,0),(GATE,0),(0,NEW)):
            b=Board(elf)
            b.setup(BAD,flag,ctrl=ctrl)
            b.call(name,13)
            assert not b.ops() and b.get(SEC)==INITIAL and not b.resets
    if 'rtc_owned' in b.sym:
        # Simulate the owner paused during RTC SET_SEC/sync. Neither a
        # competing setter nor boot service may modify the RTC meanwhile.
        b=start(elf,0,delay={(P0+4,X32):160000})
        b.u.mem_write(b.sym['rtc_owned'],b'\1')
        before=b.ops()
        b.call('rtc_set_seconds',13)
        b.call('rtc_prepare_poweroff',1)
        drive(b,n=5)
        assert b.ops()==before and b.swi(0xef30)==BUSY
        b.u.mem_write(b.sym['rtc_owned'],b'\0')
        drive(b,n=60,first=False)
        assert b.swi(0xef30)==GOOD
        writes_ok(b)
        print('PASS injected RTC transaction ownership excludes competing setter, prepare_poweroff and async writers')
    print('PASS best-effort RTC power-off cleanup; clean 0 us fast path, stuck skips immediately, never vetoes PWD')


def main(elf):
    matrix(elf)
    negative(elf)
    snapshots(elf)
    seconds_and_runtime(elf)
    runtime_shutoff(elf)
    reboot_chord(elf)
    reboot_chord(elf,1)
    keys(elf)
    boot_keys(elf)

if __name__=='__main__':
    p=ArgumentParser(description=__doc__)
    p.add_argument('loader',type=Path,nargs='+')
    for elf in p.parse_args().loader:
        print(elf,flush=True)
        main(elf)
