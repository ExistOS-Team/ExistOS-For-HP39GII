"""Run desktop APPS, RunNativeCalc, 4bpp drawing and storage in the ARM ELF.

python3 -B tests/arm/keypad.py build/System/sys.elf
Keys enter the firmware FIFO interface, one per frame. A dot is an idle
frame. The worker runs at task boundaries or pauses in a live sine sum; no interrupts,
wall time, hardware bus, NAND behavior or real scheduler are simulated.
"""
import json
import struct
import sys
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import (UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R3,
                               UC_ARM_REG_SP)
from calc import Calc, ENGINE, TEXT, SP, RETURN, word
from fatfs import FatFs, PRIMARY, snapshot

KEYS = {'F1':0, 'F2':9, 'F3':1, 'F4':2, 'F5':3, 'F6':11, 'UP':4, 'DOWN':28, 'LEFT':20,
        'RIGHT':12, 'SYMB':8, 'PLOT':17, 'NUM':10, 'HOME':16, 'APPS':25, 'VIEWS':18,
        'BS':27, 'SH':64, 'ON':80, 'ENTER':76, '0':72, '1':73, '2':66, '3':67,
        '4':65, '5':58, '6':59, '7':57, '8':50, '9':51, 'PLUS':68, 'X':19,
        'X2':40, 'RP':43, 'MATH':33, 'SLASH':44, 'TIMES':52, 'SIN':32,
        'MINUS':60, 'DOT':74, 'NEG':75, 'COS':41, 'LP':42}


def run(path, volume, names, settings=False, *, hold=0, observe=None, hold_skip=0,
        pause_at=("sin",73), physical=None, desk=False, start_shift=False, revisits=()):
    c = Calc(path, volume=volume, ui=True)
    u, sym = c.u, c.sym
    stack = c.stack = sym['g_cas_stack']
    fb = ENGINE + 0x8000
    # 32-bit UI_Display layout. Real 4bpp RAM; no external LCD transfer.
    u.mem_write(TEXT, struct.pack('<I?3x12iI', fb, False, 256, 127, 128, 0, 256,
                                  127, -1, -1, 0, 0, 255, 126, 0))
    u.mem_write(sym['uidisp'], word(TEXT))

    def hook(name, callback=None, result=0):
        addr = sym[name]
        u.mem_write(addr & ~1, bytes.fromhex('7047' if addr & 1 else '1eff2fe1'))
        def action(uc, a, size, opaque):
            if callback:
                callback()
            else:
                uc.reg_write(UC_ARM_REG_R0, result)
        u.hook_add(UC_HOOK_CODE, action, begin=addr & ~1, end=addr & ~1)

    engine = 0
    peer=None; peer_jobs=[]
    outstanding = False
    press = None
    event = None
    tick_ms, held = 1, None

    def task():
        nonlocal engine
        assert not engine
        if peer is not None:
            assert peer=='PY' and not peer_jobs
            assert c.read32(u.reg_read(UC_ARM_REG_SP)+4)==stack and u.mem_read(sym['g_cas_stack_busy'],1)==b'\1'
            peer_jobs.append((u.reg_read(UC_ARM_REG_R0),u.reg_read(UC_ARM_REG_R3)))
            u.reg_write(UC_ARM_REG_R0,7)
        else:
            engine = u.reg_read(UC_ARM_REG_R3)
            u.reg_write(UC_ARM_REG_R0,1)

    def send():
        nonlocal outstanding
        assert not outstanding
        outstanding = True
        u.reg_write(UC_ARM_REG_R0, 1)

    def pop():
        nonlocal press
        if isinstance(press,list):
            u.reg_write(UC_ARM_REG_R0,0x10000|press.pop(0) if press else 0xffffffff)
            if not press: press=None
        else:
            u.reg_write(UC_ARM_REG_R0, 0xffffffff if press is None else (press if physical else (0x10000 | press)))
            press = None

    def stop(which):
        nonlocal event
        event = which
        u.emu_stop()

    for name in ('ll_vm_is_key_down', 'll_disp_set_indicator', 'll_get_bat_voltage',
                 'SystemNotifyUserActivity', 'config_get_calc_approx',
                 'config_get_calc_pretty', 'config_get_calc_deg',
                 'config_flush_if_dirty', 'config_get_power_save', 'll_get_core_temp', 'll_get_cur_freq',
                 'll_mem_comprate', 'll_mem_phy_info'):
        if physical and name == 'll_vm_is_key_down':
            continue
        if not (settings and name.startswith('config_')):
            hook(name)
    if 'll_rtc_pre' in sym:
        hook('ll_rtc_pre', result=0xffffffff)
    if 'll_rtc_diag' in sym:
        hook('ll_rtc_diag', result=0xffffffff)
    if physical:
        # Test-only FIFO/time schedule. Hook after the constant stand-ins.
        hook('ll_get_time_ms', lambda: u.reg_write(UC_ARM_REG_R0,tick_ms))
        # The ordinary hook above always returns 0; detach it in this mode
        # by skipping that registration, so the raw key argument survives.
        hook('ll_vm_is_key_down',lambda: u.reg_write(UC_ARM_REG_R0,
             int(held is not None and u.reg_read(UC_ARM_REG_R0)==held)))
    if settings:
        # Real SystemConfig, including the legacy JSON parser and two slots.
        # Run it before scheduling; only platform/mutex entry points are stubs.
        hook('xQueueCreateMutexStatic', result=1)
        hook('xTaskGetSchedulerState')
        hook('ll_flash_sync')
        c.call(sym['config_init'])
    else:
        # In stub mode a real getter acquires the config mutex before
        # the worker exists. Its queue send is not a Calc request.
        if 'config_get_calc_alpha_once' in sym:
            hook('config_get_calc_alpha_once')
        if 'config_get_calc_natural' in sym:
            hook('config_get_calc_natural')
        if 'config_get_calc_auto_solve' in sym:
            hook('config_get_calc_auto_solve', result=1)
        hook('config_set_calc_approx')
        hook('config_get_calc_digits')
        hook('config_get_calc_scientific')
    # Measure the task at retirement, before its storage can be leased
    # for the final history serialization. This is not a live task stack
    # once vTaskDelete has returned.
    cas = None
    epochs=iter(revisits)

    def retired():
        nonlocal cas,engine
        if peer is not None:
            assert peer=='PY' and u.reg_read(UC_ARM_REG_R0)==7
            return
        cas=max(cas or 0,len(u.mem_read(stack,28672).lstrip(b'\xa5')))
        engine=0

    hook('vTaskDelete', retired)
    hook('ll_vm_pop_key', pop)
    hook('xTaskCreateStatic', task)
    hook('xQueueGenericSend', send)
    hook('SystemUICheckSuspendPoint', lambda: stop('tick'))
    hook('xQueueSemaphoreTake', lambda: stop('exit'))
    if observe:
        observe(c, None, fb)
    u.ctl_flush_tb()
    menu = sym.get('keyMsg') or sym['keyMsg.part.0']
    page = sym['_ZL7curPage']
    assert c.read32(page) == 0
    c.call(menu, KEYS['VIEWS'], 0)
    assert c.read32(page) == 0  # no recently visited tab yet
    c.call(menu, KEYS['F6'], 0)
    assert c.read32(page) == 5
    c.call(menu, KEYS['APPS'], 0)
    assert c.read32(page) == 0 and not engine  # APPS stays on the launcher
    c.call(menu, KEYS['VIEWS'], 0)
    # Old binaries recall About; R10 deliberately has no desktop capsule.
    # Check each exact ABI contract before using the identical APPS launch.
    has_capsule_contract=any('calcDraftViews' in name for name in sym)
    assert c.read32(page) == (0 if has_capsule_contract else 5)
    # APPS now goes to the launcher. 1 is the visible Calc launch key.
    c.call(menu, KEYS['APPS'], 0)
    assert c.read32(page)==0
    if start_shift:
        assert isinstance(desk,str) and c.read32(page)==0 and not engine
        c.call(menu,KEYS['SH'],0)
    u.mem_write(SP - 128 - 4096, b'\xa5' * 4096)
    u.reg_write(UC_ARM_REG_SP, SP - 128)
    u.reg_write(UC_ARM_REG_LR, RETURN)
    u.reg_write(UC_ARM_REG_R0, KEYS[desk if isinstance(desk,str) else '4' if desk else '1'])
    u.reg_write(UC_ARM_REG_R0 + 1, 0)  # KEY_TRIG
    pc = menu
    def teardown(sequence):
        parts=sequence.split()
        if parts and parts[-1]=='HOME':
            parts[-1]='APPS'  # legacy harness terminator; HOME inside path is physical
        return iter(parts)
    keys = teardown(names)
    started = False
    suspended, frames = None, []
    hits = 0

    def pause(uc, addr, size, data):
        nonlocal hits
        hits += 1
        if hits == pause_at[1]:
            uc.emu_stop()

    for _ in range(2*(len(names)+sum(len(k[2])+len(k[0])+10 for k in revisits))+25):
        event = None
        try:
            u.emu_start(pc, RETURN, timeout=5_000_000)
        except Exception:
            print('event', event, 'PC/LR', hex(u.reg_read(UC_ARM_REG_PC)), hex(u.reg_read(UC_ARM_REG_LR)))
            raise
        if u.reg_read(UC_ARM_REG_PC) == RETURN:
            assert started and not volume.handles and not outstanding
            assert not list(keys) and c.read32(page) == 0  # HOME on exit
            next_visit=next(epochs,None)
            if next_visit:
                assert not engine and not outstanding
                assert u.mem_read(sym['g_cas_stack_busy'],1)==b'\0'
                if observe:observe(c,'LAUNCHER',fb)
                for k in next_visit[0].split():
                    if k.startswith(('PY:','3D:')):
                        peer,inputs=k.split(':',1);event=None
                        u.reg_write(UC_ARM_REG_SP,SP-128);u.reg_write(UC_ARM_REG_LR,RETURN)
                        u.reg_write(UC_ARM_REG_R0,KEYS['2' if peer=='PY' else '3']);u.reg_write(UC_ARM_REG_R0+1,0)
                        peerpc=menu;ins=iter(inputs.split('/'))
                        for frame in range(3*len(inputs)+5):
                            u.emu_start(peerpc,RETURN,timeout=8_000_000)
                            if u.reg_read(UC_ARM_REG_PC)==RETURN:break
                            assert event=='tick', (peer,frame,event)
                            peerpc=u.reg_read(UC_ARM_REG_LR)
                            if observe:observe(c,'PEER:'+peer,fb)
                            if peer_jobs:
                                fjob,ctx=peer_jobs.pop();saved=u.context_save()
                                u.reg_write(UC_ARM_REG_SP,stack+28672);u.reg_write(UC_ARM_REG_LR,RETURN);u.reg_write(UC_ARM_REG_R0,ctx)
                                c.run(fjob,sym['vTaskSuspend']&~1)
                                first,n,chars=struct.unpack('<iii',u.mem_read(ctx+64*41,12))
                                content=b'\n'.join(bytes(u.mem_read(ctx+((first+i)%64)*41,41)).split(b'\0')[0] for i in range(n))
                                assert b'Sum of squares: 385' in content and b'Hello, HP 39gII!' in content,content
                                u.context_restore(saved)
                                if observe:observe(c,'PY_OK',fb)
                            k2=next(ins);press=None if k2=='.' else KEYS[k2]
                        else:raise AssertionError('peer did not return')
                        assert not list(ins) and not peer_jobs and u.mem_read(sym['g_cas_stack_busy'],1)==b'\0'
                        peer=None
                    else:
                        c.call(menu,KEYS[k],0)
                    if observe:observe(c,'DESK:'+k,fb)
                assert c.read32(page)==0
                started=False;keys=teardown(next_visit[2]);key='RESUME'
                u.reg_write(UC_ARM_REG_SP,SP-128);u.reg_write(UC_ARM_REG_LR,RETURN)
                u.reg_write(UC_ARM_REG_R0,KEYS[next_visit[1]])
                u.reg_write(UC_ARM_REG_R0+1,0);pc=menu
                continue
            ui = len(u.mem_read(SP - 128 - 4096, 4096).lstrip(b'\xa5'))
            assert 0 < ui < 4096 and 0 < cas < 28672
            print('stack bytes touched UI/worker', ui, cas)
            assert not hold and suspended is None
            return frames
        assert event and engine, (hex(u.reg_read(UC_ARM_REG_PC)), event, engine)
        if observe and started and event == 'tick':
            observe(c, key, fb)
        ui = u.context_save()
        pc = u.reg_read(UC_ARM_REG_LR)
        # Save the UI task at its stub's BX LR. Run the linked worker
        # to its next semaphore wait, or the teardown path to completion.
        if not started:
            assert event == 'tick' and not outstanding
            u.mem_write(stack, b'\xa5' * 28672)
            u.reg_write(UC_ARM_REG_SP, stack + 28672)
            u.reg_write(UC_ARM_REG_R0, engine)
            u.reg_write(UC_ARM_REG_LR, RETURN)
            c.worker(sym['_ZN10CalcEngine10workerLoopEv'])
            started = True
        elif outstanding:
            if hold and not hold_skip and suspended is None and key == 'ENTER':
                # Preempt a live operation (default: 73rd sin). Keep the
                # same task/mailbox alive while desktop keys are handled.
                assert event == 'tick'
                u.context_restore(c.saved)
                u.reg_write(UC_ARM_REG_R0, 1)
                entry = sym[pause_at[0]] & ~1
                probe = u.hook_add(UC_HOOK_CODE, pause, begin=entry, end=entry)
                u.ctl_flush_tb()
                u.emu_start(u.reg_read(UC_ARM_REG_LR), sym['xQueueSemaphoreTake'] & ~1,
                            timeout=5_000_000)
                assert hits == pause_at[1], (hits, u.reg_read(UC_ARM_REG_PC))
                suspended = u.context_save()
                u.hook_del(probe)
                frames.append(bytes(u.mem_read(fb, 128*127)))
            elif suspended is not None:
                assert event == 'tick'
                frames.append(bytes(u.mem_read(fb, 128*127)))
                hold -= 1
                if not hold:
                    u.context_restore(suspended)
                    c.worker(u.reg_read(UC_ARM_REG_PC) | (sym[pause_at[0]] & 1))
                    suspended = None
            elif event == 'tick':
                if hold_skip and key == 'ENTER':
                    hold_skip -= 1
                c.worker()
            else:
                u.context_restore(c.saved)
                u.reg_write(UC_ARM_REG_R0, 1)
                c.run(u.reg_read(UC_ARM_REG_LR), RETURN)
            outstanding = suspended is not None
        else:
            assert event == 'tick'
        u.context_restore(ui)
        u.reg_write(UC_ARM_REG_R0, 1)
        if event == 'tick':
            key = next(keys)
            if physical:
                press, tick_ms, held = physical(key)
            else:
                press = [KEYS[k] for k in key.split("|")] if "|" in key else KEYS.get(key)
                assert press is not None or key == '.'
    raise AssertionError('UI did not exit')


def numeric_keys(path):
    v = FatFs()
    run(path, v, 'SH PLUS X SH DOWN SH DOWN 1 SH DOWN 1 0 ENTER . . SH PLUS X X2 SH DOWN SH DOWN 1 SH DOWN 1 0 ENTER . . '
        'MATH F2 DOWN DOWN DOWN DOWN ENTER X SH DOWN SH DOWN 1 SH DOWN 1 0 0 1 ENTER . . '
        'SH HOME DOWN RIGHT DOWN RIGHT DOWN RIGHT F6 1 SLASH 7 ENTER . . HOME', settings=True)
    history = (b'E\tsum(x,x,1,10)\t55\nE\tsum(x^2,x,1,10)\t385\n'
               b'E\tsum(x,x,1,1001)\t501501\nA\t1/7\t1.42857e-1\t1/7\n')
    assert v.files['/calc_history.txt'] == snapshot(1, history), v.files
    config = '/existos_config.json'
    saved = json.loads(v.files[config])
    assert saved['language'] == 0
    assert saved['calc_digits'] == 6 and saved['calc_scientific'] and saved['calc_approx']
    w = FatFs(v.files)
    run(path, w, '1 SLASH 3 ENTER . . TIMES 3 ENTER . . HOME', settings=True)
    # Ans uses the value, not the six-digit text. History is not reformatted.
    history += b'A\t1/3\t3.33333e-1\t1/3\nA\tans*3\t1e0\n'
    assert w.files['/calc_history.bak'] == snapshot(2, history), w.files
    assert w.files[config] == v.files[config]
    for digits in [None, 999]:
        old = dict(saved, language=1)  # legacy bilingual config; keep other fields
        del old['calc_digits'], old['calc_scientific']
        if digits is not None:
            old['calc_digits'] = digits
        legacy = FatFs({config: json.dumps(old).encode()})
        run(path, legacy, '1 SLASH 7 ENTER . . HOME', settings=True)
        assert legacy.files['/calc_history.txt'] == snapshot(1, b'A\t1/7\t0.142857142857\t1/7\n')
    print('PASS ARM sum keys, Modes, config reload, legacy defaults and Ans precision')


def running_home(path):
    # Enter a ten-thousand-term real expression using only physical keys.
    expr = 'SH HOME DOWN RIGHT F6 SH PLUS SIN X SH DOWN SH DOWN 1 SH DOWN 1 0 0 0 0 ENTER '
    expected = b'A\tsum(sin(x),x,1,10000)\t1.63389102179\n'
    hp = '/calc_history.txt'
    v = FatFs()
    f = run(path, v, expr + 'HOME DOWN ENTER F3 .', hold=4)
    assert f[0] != f[1] != f[2] == f[3] == f[4]  # tile selection, no other app
    assert v.files[hp].count(expected) == 1 and v.writes == 1, v.files
    v = FatFs()
    f = run(path, v, expr + 'HOME APPS . HOME', hold=2)
    assert f[0] == f[2] != f[1]  # restore the exact Calc frame
    assert v.files[hp].count(expected) == 1 and v.writes == 1
    v = FatFs()
    f = run(path, v, expr + 'HOME ON .', hold=2)
    assert f[2] != f[1] and not v.writes and not v.files
    print('PASS HOME during live sum: menu lock, resume same frame, complete once and cancel')


def keypad(path):
    numeric_keys(path)
    running_home(path)
    # Worker complete; HOME races the very next result poll.
    v = FatFs()
    run(path, v, '4 PLUS 3 ENTER HOME')
    assert v.files['/calc_history.txt'] == snapshot(1, b'E\t4+3\t7\n')
    v = FatFs()
    run(path, v, 'APPS SH 4 9 1 ENTER 2 ENTER 3 ENTER 4 F5 . APPS HOME')
    assert v.committed == b'M9\t[[1,2],[3,4]]\n' and v.writes == 1
    v = FatFs(v.files)
    run(path, v, 'SH 4 9 BS 7 F5 . APPS SH 7 8 3 ENTER 7 ENTER 8 F5 . APPS HOME')
    data = b'L8\t[3,7,8]\nM9\t[[7,2],[3,4]]\n'
    assert v.committed == data and v.writes == 2, v.files
    original = v.files.copy()
    v = FatFs(original)
    run(path, v, 'SH 4 9 BS 2 F6 F5 F2 F6 APPS SH 7 8 F2 F6 F5 APPS HOME')
    assert v.files == original and not v.writes
    v.fail_save = True
    run(path, v, 'SH 4 9 BS 8 F5 . APPS HOME F6 F5 APPS HOME')
    assert v.files == original and v.writes == 1
    v = FatFs(original)
    run(path, v, 'SH 4 9 . F6 F2 ENTER . APPS HOME')
    assert v.writes == 1 and v.committed == b'L8\t[3,7,8]\n'
    v = FatFs(v.files)
    run(path, v, 'SH 7 8 . F3 SH F5 . . APPS HOME')
    history = v.files['/calc_history.txt']
    assert history == snapshot(1, b'E\tmean(L8)\t6\n')
    v = FatFs({PRIMARY: snapshot(2, data)})
    v.read_error = PRIMARY
    run(path, v, 'SH 4 . APPS SH 7 . APPS HOME')
    assert v.files == {PRIMARY: snapshot(2, data)} and v.writes == 0
    # History is streamed before the first frame. A later FAT recovery
    # cannot make this session's incomplete history safe to overwrite.
    hp, ha = '/calc_history.txt', '/calc_history.bak'
    record = b'E\t' + b'7'*191 + b'\t' + b'8'*255 + b'\n'
    prior = record * 20
    assert len(prior) == 9000
    v = FatFs({hp: snapshot(2, prior), ha: snapshot(1, prior)})
    run(path, v, 'HOME')
    assert (v.reads, v.read_bytes, v.writes) == (11, 9050, 0)
    orig = {hp: snapshot(1, prior), ha: snapshot(2, b'E\t41+1\t42\n')}
    class Once(FatFs):
        def call(self, u, addr, size, data):
            super().call(u, addr, size, data)
            if self.functions[addr] == 'f_read':
                self.read_error = None
    v = Once(orig)
    v.read_error = hp
    run(path, v, '7 ENTER . . HOME')
    assert not v.writes and v.files == orig
    # The bad generation already produced one provisional record before
    # failing its CRC. It must not leak into the fallback snapshot.
    v = FatFs({hp: orig[hp], ha: orig[ha][:-2] + b'7\n'})
    run(path, v, '7 ENTER . . HOME')
    assert v.files[ha] == snapshot(2, record * 19 + b'E\t7\t7\n')
    v = FatFs({hp: snapshot(8, b'A\t3/2\t1.5\t3/2\r\nE\t1+1\t2')})
    run(path, v, '7 ENTER . . HOME')
    assert v.files[ha] == snapshot(9, b'A\t3/2\t1.5\t3/2\nE\t1+1\t2\nE\t7\t7\n')
    print('PASS history I/O protection, CRC fallback, 9000 bytes, alternate and final line')
    print('PASS desktop APPS -> native calculator, both direct catalogs, edit, cancel, I/O error, clear, CAS and HOME')


if __name__ == '__main__':
    for path in sys.argv[1:]:
        keypad(path)
