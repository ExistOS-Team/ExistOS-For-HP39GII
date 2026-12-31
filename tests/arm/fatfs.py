"""RAM files at the linked firmware's FatFs boundary, not an FTL simulation."""
import struct
import zlib

from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0

def filinfo_bytes(calc, name, length=0, attr=0):
    """The exact linked FILINFO primary-name layout (R6 and R7)."""
    # FatFs' internal get_fileinfo routine is retained in the linked ELF.
    # The UTF-8-specific name distinguishes the enlarged API structure.
    utf8 = any(n.startswith('get_fileinfo_utf8') for n in calc.sym)
    off, cap = (46, 766) if utf8 else (22, 256)
    if isinstance(name, str): name = name.encode('utf8')
    assert len(name) < cap, ('FILINFO name exceeds linked capacity', len(name), cap)
    return struct.pack('<I4xB', length, attr) + bytes(off-9) + name + b'\0'


PRIMARY, ALTERNATE, TEMP = ('/calc_vars.' + ext for ext in ('txt', 'bak', 'tmp'))


def snapshot(generation, payload):
    prefix = b'#Calc1 %08x ' % generation
    return prefix + b'%08x\n' % zlib.crc32(prefix + payload) + payload


class FatFs:
    def __init__(self, files=None):
        self.files = dict(files or {})
        self.handles = {}
        self.read_error = None
        self.short_write = None
        self.reads = self.read_bytes = 0
        self.writes = 0
        self.fail_save = False
        self.committed = None

    def install(self, calc):
        self.calc = calc
        u = calc.u
        self.functions = {}
        for name in ('f_open', 'f_read', 'f_write', 'f_lseek', 'f_sync', 'f_close'):
            addr = calc.sym[name]
            # BX LR keeps the FRESULT in R0 as set by the hook.
            u.mem_write(addr & ~1, bytes.fromhex('7047' if addr & 1 else '1eff2fe1'))
            self.functions[addr & ~1] = name
            u.hook_add(UC_HOOK_CODE, self.call, begin=addr & ~1, end=addr & ~1)

    def call(self, u, addr, size, data):
        op = self.functions[addr]
        file, ptr, count, actual = [u.reg_read(UC_ARM_REG_R0 + i) for i in range(4)]
        result = 0
        if op == 'f_open':
            assert file not in self.handles
            name = bytes(u.mem_read(ptr, 32)).split(b'\0')[0].decode()
            assert name in (PRIMARY, ALTERNATE, TEMP, '/labdata1.dat', '/labdata2.dat', '/labmodel.dat', '/labfit1.dat', '/labfit2.dat', '/formula1.dat', '/formula2.dat', '/labxy1.dat', '/labxy2.dat', '/history5.txt', '/history5.bak', '/history5.tmp', '/calc_history.txt',
                            '/calc_history.bak', '/calc_history.tmp',
                            '/existos_config.json', '/existos_config.tmp', '/existos_config.bak')
            tag=name in ('/labmodel.dat','/labfit1.dat','/labfit2.dat')
            formula=name in ('/formula1.dat','/formula2.dat')
            guarded=tag or formula
            # Tag never uses truncating create-always. Formula old firmware
            # still uses mode10; newer guarded paths may use modes3/6.
            assert count in ((1,3,6) if tag else (1,3,6,10) if formula else (1,10))
            if guarded and count in (3,6):
                self.writes += 1
                assert not self.handles
                if self.fail_save:
                    result=1
                elif count==6:
                    if name in self.files:result=8 # FR_EXIST, never truncate
                    else:self.files[name]=b''
                elif name not in self.files:result=4
            elif count == 10:
                self.writes += 1
                assert not self.handles
                if self.fail_save:
                    result = 1
                else:
                    self.files[name] = b''
            elif name not in self.files:
                result = 4
            if not result:
                self.handles[file] = [name, 0, count]
                # ARM FFOBJID.objsize (FF_FS_EXFAT=0, f_size is a macro).
                u.mem_write(file + 12, struct.pack('<I', len(self.files[name])))
        else:
            name, offset, mode = self.handles[file]
            if op == 'f_close':
                del self.handles[file]
                if mode == 10 and name in (PRIMARY, ALTERNATE):
                    raw = self.files[name]
                    if len(raw) >= 25 and raw == snapshot(int(raw[7:15], 16), raw[25:]):
                        self.committed = raw[25:]
            elif op == 'f_lseek':
                assert ptr <= len(self.files[name])
                self.handles[file][1] = ptr
            elif op == 'f_read':
                assert mode == 1 or (name in ('/labmodel.dat','/labfit1.dat','/labfit2.dat','/formula1.dat','/formula2.dat') and mode==3)
                self.reads += 1
                if self.read_error == name:
                    result = 1
                    count = 0
                else:
                    chunk = self.files[name][offset:offset+count]
                    count = len(chunk)
                    self.read_bytes += count
                    if count:
                        u.mem_write(ptr, chunk)
                self.handles[file][1] += count
                u.mem_write(actual, struct.pack('<I', count))
            elif op == 'f_write':
                assert mode == 10 or (name in ('/labmodel.dat','/labfit1.dat','/labfit2.dat','/formula1.dat','/formula2.dat') and mode in (3,6))
                if self.short_write is not None:
                    count = min(count, self.short_write)
                    self.short_write -= count
                chunk=bytes(u.mem_read(ptr,count))
                self.files[name]=self.files[name][:offset]+chunk+self.files[name][offset+count:]
                self.handles[file][1] += count
                u.mem_write(actual, struct.pack('<I', count))
            else:
                assert op=='f_sync' and (mode==10 or (name in ('/labmodel.dat','/labfit1.dat','/labfit2.dat','/formula1.dat','/formula2.dat') and mode in (3,6)))
        if file in self.handles:
            # FF_FS_LOCK=FF_FS_EXFAT=0. f_tell reads FIL.fptr directly.
            u.mem_write(file + 20, struct.pack('<I', self.handles[file][1]))
        u.reg_write(UC_ARM_REG_R0, result)
