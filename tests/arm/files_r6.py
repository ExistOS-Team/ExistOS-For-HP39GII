"""Run Files actions by the firmware keypad against an in-memory FAT model."""
from fatfs import filinfo_bytes
import argparse
from pathlib import Path
import struct

from desktop_panel import Desktop, Volume, KEYS, string
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0


class ManagedVolume(Volume):
    def __init__(self, files=None, dirs=()):
        super().__init__({b'/': []}, files or {})
        self.names = {b'/'} | set(d.rstrip(b'/') for d in dirs)
        self.written = []
        self.refresh()

    def refresh(self):
        self.folders = {d.rstrip(b'/')+b'/': [] for d in sorted(self.names)}
        for path in sorted((self.names - {b'/'}) | self.files.keys()):
            parent, leaf = path.rsplit(b'/', 1)
            directory = path in self.names
            self.folders[parent+b'/'].append((leaf, len(self.files.get(path, b'')), directory))

    def install(self, c):
        super().install(c)
        # Volume already installs f_stat; a second Unicorn callback would
        # treat the first callback's FRESULT in R0 as a null path.
        for name in ('f_rename', 'f_mkdir', 'f_unlink'):
            p = c.sym[name]
            c.u.mem_write(p & ~1, bytes.fromhex('7047' if p & 1 else '1eff2fe1'))
            self.functions[p & ~1] = name
            c.u.hook_add(UC_HOOK_CODE, self.call, begin=p & ~1, end=p & ~1)

    def resolve(self, p):
        return next((x for x in self.names | self.files.keys() if x.lower()==p.lower()), None)

    def call(self,u,addr,size,data):
        op=self.functions[addr]
        a,b,n,r=[u.reg_read(UC_ARM_REG_R0+i) for i in range(4)]
        path=lambda reg:string(u,reg,2048)
        result=0
        if op in ('f_stat','f_rename','f_mkdir','f_unlink'):
            p=path(a); old=self.resolve(p)
            if op=='f_stat':
                if old is None: result=4
                elif b:
                    u.mem_write(b,filinfo_bytes(self.calc,old.rsplit(b'/',1)[-1],len(self.files.get(old,b'')),16 if old in self.names else 0))
            elif op=='f_mkdir':
                if old is not None: result=8
                elif p.rsplit(b'/',1)[0]+b'/' not in self.folders: result=5
                else: self.names.add(p)
            elif op=='f_rename':
                target=path(b)
                if old is None: result=4
                elif self.resolve(target) is not None: result=8
                elif target.rsplit(b'/',1)[0]+b'/' not in self.folders: result=5
                else:
                    for f in list(self.files):
                        if f==old or f.startswith(old+b'/'):
                            self.files[target+f[len(old):]]=self.files.pop(f)
                    for d in list(self.names):
                        if d==old or d.startswith(old+b'/'):
                            self.names.remove(d);self.names.add(target+d[len(old):])
            elif old in self.files: del self.files[old]
            else: result=4
            self.refresh()
        elif op=='f_open' and n != 1 and not path(b).startswith(b'/existos_config.'):
            p=path(b)
            assert n==6, (p,n)  # FA_WRITE | FA_CREATE_NEW
            if self.resolve(p) is not None: result=8
            elif p.rsplit(b'/',1)[0]+b'/' not in self.folders: result=5
            else:
                self.files[p]=b'';self.handles[a]=[p,0,n]
                self.writes+=1;self.written.append(p)
                u.mem_write(a+12,b'\0'*4);u.mem_write(a+20,b'\0'*4)
        elif op=='f_sync' and isinstance(self.handles[a][0],bytes):
            assert self.handles[a][2]==6
        elif op=='f_write' and isinstance(self.handles[a][0],bytes):
            p,offset,_=self.handles[a]; assert offset==len(self.files[p])
            if self.short_write is not None: n=min(n,self.short_write);self.short_write-=n
            self.files[p]+=bytes(u.mem_read(b,n));self.handles[a][1]+=n
            u.mem_write(a+12,struct.pack('<I',len(self.files[p])))
            u.mem_write(a+20,struct.pack('<I',offset+n));u.mem_write(r,struct.pack('<I',n))
        else:
            if op=='f_close': self.refresh()
            if op=='f_open' and n==1 and not path(b).startswith(b'/existos_config.'):
                existing=self.resolve(path(b))
                if existing in self.files and existing!=path(b):
                    self.handles[a]=[existing,0,n]
                    u.mem_write(a+12,struct.pack('<I',len(self.files[existing])))
                    u.mem_write(a+20,b'\0'*4)
                    u.reg_write(UC_ARM_REG_R0,0)
                    return
            return super().call(u,addr,size,data)
        u.reg_write(UC_ARM_REG_R0,result)


def check(elf):
    KEYS.update(VARS=24, ALPHA=56)
    content=bytes(range(256))*13
    disk=ManagedVolume({b'/x.txt':content},[b'/box',b'/box/nest'])
    d=Desktop(elf,disk)
    def keys(seq):
        for k in seq.split(): d.verify(k)
    keys('F2 VARS 5 VARS ENTER')
    assert b'/a' in disk.names
    keys('VARS 6 VARS DOT 4 1 4 ENTER')
    assert disk.files[b'/a.txt']==b''
    keys('VARS 6 VARS F6')
    assert b'/a' not in disk.files
    keys('VARS 6 ENTER F6')  # Empty name cannot create or reinterpret a path.
    assert b'/a.txt' in disk.files and len(disk.files)==2
    keys('9 VARS 2 0 DOWN ENTER VARS 4')
    assert disk.files[b'/box/x.txt']==disk.files[b'/x.txt']==content
    # Destination byte payload differs on purpose: a clobber cannot
    # accidentally satisfy the test. FAT case-folding applies to collisions.
    del disk.files[b'/box/x.txt']
    disk.files[b'/box/X.TXT']=b'keep distinct bytes'
    disk.refresh()
    keys('VARS 4')
    assert disk.files[b'/box/X.TXT']==b'keep distinct bytes'
    assert b'/box/x.txt' not in disk.files and disk.files[b'/x.txt']==content
    disk.files[b'/a/X.TXT']=b'keep me too'
    disk.refresh()
    keys('F6 9 VARS 3 0 ENTER VARS 4')
    assert disk.files[b'/a/X.TXT']==b'keep me too' and disk.files[b'/x.txt']==content
    del disk.files[b'/a/X.TXT']
    disk.refresh()
    keys('VARS 4')
    assert b'/x.txt' not in disk.files and disk.files[b'/a/x.txt']==content
    keys('9 VARS 1 RIGHT RIGHT RIGHT RIGHT RIGHT VARS ENTER')
    assert disk.files[b'/a/x.txta']==content
    keys('VARS 2 F6 0 DOWN ENTER')
    disk.short_write=3
    keys('VARS 4')
    assert b'/box/x.txta' not in disk.files and disk.files[b'/a/x.txta']==content
    disk.short_write=None
    del disk.files[b'/a/x.txta'];disk.refresh()
    keys('VARS 4')
    assert b'/box/x.txta' not in disk.files
    disk.files[b'/a/child.txt']=b'kept by directory rename'
    disk.refresh()
    keys('F6 0 VARS 1 RIGHT VARS ENTER')
    assert b'/aa' in disk.names and b'/a' not in disk.names
    assert disk.files[b'/aa/child.txt']==b'kept by directory rename' and b'/a/child.txt' not in disk.files
    keys('0 DOWN ENTER 9 ENTER')
    assert d.num('viewer_active')
    keys('F6 HOME')
    assert not disk.handles and not disk.dirs
    # Recreating the exact same pathname after rename/delete is not a
    # license to move a newly created file or a former directory's child.
    for change in ('rename','delete','parent'):
        inside=change=='parent'
        source=b'/a/x.txt' if inside else b'/x.txt'
        rename=b'/aa/x.txt' if inside else b'/x.txta'
        disk=ManagedVolume({source:content},[b'/a',b'/box'])
        d=Desktop(elf,disk)
        keys('F2 0 ENTER 9 VARS 3 F6' if inside else 'F2 9 VARS 3')
        if change=='delete': keys('BS ENTER')
        else:
            keys('0 VARS 1 VARS ENTER' if inside else 'VARS 1 VARS ENTER')
            assert disk.files[rename]==content
        assert source not in disk.files
        if inside: disk.names.add(b'/a')
        disk.files[source]=b'replacement'
        disk.refresh()
        keys('0 DOWN DOWN ENTER VARS 4' if inside else '0 DOWN ENTER VARS 4')
        assert disk.files[source]==b'replacement' and b'/box/x.txt' not in disk.files,change
        assert d.text('fm_notice')==b'Nothing to paste',change
        keys('HOME')
    print('PASS keyboard actions, data fidelity, collisions, copy failure, cancellation, viewer and clipboard invalidation')


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('elf',type=Path)
    check(p.parse_args().elf)
