"""ARM regression: use the linked Files and Set pages, with a byte-level FatFs mock.

python3 -B tests/arm/english.py build/System/sys.elf
No hardware, physical NAND, or on-device display timing is modeled.
"""
import json
import struct
import sys

from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0

from calc import Calc, ENGINE, TEXT, word
from keypad import KEYS

CONFIG = b'/existos_config.json'
ALTERNATE = b'/existos_config.bak'
FILENAME = b'name-\xd6\xd0\xce\xc4.txt'
PREVIEW = b'A\tB\xd6\xd0\r\nC\n'


class Volume:
    def __init__(self, language, data):
        old_config = dict(generation=5, language=language, power_save='S',
                          enable_charge=False, enable_mem_swap=False,
                          auto_start=0, contrast=75, calc_deg=True)
        self.files = {CONFIG: json.dumps(old_config).encode(), b'/' + FILENAME: data}
        self.opened = []
        self.handles = {}
        self.listed = False

    def install(self, calc):
        self.calc = calc
        self.functions = {}
        for name in ('f_open', 'f_read', 'f_write', 'f_sync', 'f_close',
                     'f_opendir', 'f_readdir', 'f_closedir'):
            addr = calc.sym[name]
            calc.u.mem_write(addr & ~1, bytes.fromhex('7047' if addr & 1 else '1eff2fe1'))
            self.functions[addr & ~1] = name
            calc.u.hook_add(UC_HOOK_CODE, self.call, begin=addr & ~1, end=addr & ~1)

    def call(self, u, addr, size, data):
        op = self.functions[addr]
        obj, ptr, count, actual = [u.reg_read(UC_ARM_REG_R0 + i) for i in range(4)]
        result = 0
        if op == 'f_opendir':
            assert bytes(u.mem_read(ptr, 2)) == b'/\0'
            self.listed = False
        elif op == 'f_readdir':
            # ARM FILINFO: DWORD size, WORD date/time, BYTE attr, 13-char altname.
            fname_offset = 22
            name = b'' if self.listed else FILENAME
            u.mem_write(ptr, word(len(self.files[b'/' + FILENAME])) + b'\0' * (fname_offset - 4)
                        + name + b'\0')
            self.listed = True
        elif op == 'f_closedir':
            pass
        elif op == 'f_open':
            name = bytes(u.mem_read(ptr, 64)).split(b'\0')[0]
            self.opened.append((name, count))
            if count == 10:  # FA_WRITE | FA_CREATE_ALWAYS (config save)
                assert name == ALTERNATE
                self.files[name] = b''
            else:
                assert count == 1
            if name not in self.files:
                result = 4  # FR_NO_FILE, the inactive config slot
            else:
                self.handles[obj] = name, 0, count
                u.mem_write(obj + 12, word(len(self.files[name])))
        elif op == 'f_close':
            self.handles.pop(obj)
        elif op == 'f_read':
            name, offset, mode = self.handles[obj]
            assert mode == 1
            chunk = self.files[name][offset:offset + count]
            self.handles[obj] = name, offset + len(chunk), mode
            u.mem_write(ptr, chunk)
            u.mem_write(actual, word(len(chunk)))
        elif op == 'f_write':
            name, offset, mode = self.handles[obj]
            assert name == ALTERNATE and mode == 10
            self.files[name] += bytes(u.mem_read(ptr, count))
            u.mem_write(actual, word(count))
        else:
            assert op == 'f_sync' and self.handles[obj][0] == ALTERNATE
        if obj in self.handles:
            # FIL.fptr used by the config loader after saving.
            u.mem_write(obj + 20, word(self.handles[obj][1]))
        u.reg_write(UC_ARM_REG_R0, result)


def run(path, language, preview):
    volume = Volume(language, preview)
    c = Calc(path, volume=volume, ui=True)
    u, sym = c.u, c.sym
    fb = ENGINE + 0x8000
    u.mem_write(TEXT, struct.pack('<I?3x12iI', fb, False, 256, 127, 128, 0, 256,
                                  127, -1, -1, 0, 0, 255, 126, 0))
    u.mem_write(sym['uidisp'], word(TEXT))

    for name, value in [('xQueueCreateMutexStatic', 1), ('xTaskGetSchedulerState', 0),
                        ('ll_flash_sync', 0), ('ll_disp_set_contrast', 0),
                        ('ll_cpu_slowdown_enable', 0), ('ll_get_bat_voltage', 0),
                        ('ll_disp_set_indicator', 0), ('SystemNotifyUserActivity', 0)]:
        addr = sym[name]
        u.mem_write(addr & ~1, bytes.fromhex('7047' if addr & 1 else '1eff2fe1'))
        u.hook_add(UC_HOOK_CODE, lambda uc, a, size, _, value=value:
                   uc.reg_write(UC_ARM_REG_R0, value), begin=addr & ~1, end=addr & ~1)

    def call(name, *args):
        return c.call(sym[name], *args)

    menu = sym.get('keyMsg') or sym['keyMsg.part.0']

    def key(name):
        c.call(menu, KEYS[name], 0)

    def frame():
        return bytes(u.mem_read(fb, 128 * 127))

    call('config_init')
    assert call('config_get_contrast') == 75 and call('config_get_calc_deg') == 1
    key('F5')  # desktop Set, Power Save is the first row
    settings = frame()
    key('RIGHT')
    assert call('config_get_power_save') == ord('L')
    key('DOWN')
    key('RIGHT')
    assert call('config_get_contrast') == 76
    c.call(menu, KEYS['RIGHT'], 1)  # KEY_LONG_PRESS repeats contrast by +1
    assert call('config_get_contrast') == 77
    c.call(menu, KEYS['LEFT'], 1)   # KEY_LONG_PRESS repeats contrast by -1
    assert call('config_get_contrast') == 76
    call('config_flush_if_dirty')
    saved = json.loads(volume.files[ALTERNATE])
    assert saved['generation'] == 6 and saved['language'] == 0
    assert saved['contrast'] == 76 and saved['calc_deg'] is True

    # Also check the exact presentation encoding, including GBK trail 0x5c.
    raw = ENGINE + 0x6000
    escaped = raw + 256
    u.mem_write(raw, b'/\x81\\' + FILENAME + b'\0')
    assert call('displayFilePath', raw, escaped, 44) == escaped
    assert bytes(u.mem_read(escaped, 48)).split(b'\0')[0] == (
        br'/\x81\x5Cname-\xD6\xD0\xCE\xC4.txt')

    key('F2')  # Files -> select the only filename -> open read-only preview.
    files = frame()
    key('ENTER')
    assert bytes(u.mem_read(sym['_ZL13viewer_active'], 1)) == b'\x01'
    assert volume.opened[-1] == (b'/' + FILENAME, 1)
    assert volume.files[b'/' + FILENAME] == preview and not volume.handles
    assert c.read32(sym['_ZL17viewer_line_count']) == 2
    opened = frame()
    assert opened != files
    key('F6')
    assert bytes(u.mem_read(sym['_ZL13viewer_active'], 1)) == b'\x00'
    return settings, files, opened


if __name__ == '__main__':
    for elf in sys.argv[1:]:
        expected = run(elf, 0, b'A B..\r\nC\n')
        assert run(elf, 1, PREVIEW) == expected
        print('PASS Files: raw CP936 path, read-only preview, same frame as ASCII replacements; '
              'Set: legacy language=1 matches English, preferences retained and legacy schema preserved')

