"""Linked ARM Files reader: native keys, virtual FAT, original LCD pixels.

Examples:
  python3 -B tests/arm/files_reader_workflow.py /path/to/10/sys.elf /path/to/14/sys.elf
  python3 -B tests/arm/files_reader_workflow.py /path/to/candidate/sys.elf --baseline /path/to/RC4/sys.elf
"""
from argparse import ArgumentParser
from hashlib import sha256
from pathlib import Path

from calc import RETURN
from desktop_panel import Desktop, Volume
from elftools.elf.elffile import ELFFile
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_R0, UC_ARM_REG_R2


PATH = b'/Notes.txt'
MAX_WINDOW_REQUEST = 2036  # two 1920-byte logical windows, one read per refill


class Trace(Volume):
    def __init__(self, text):
        super().__init__({b'/': [(PATH[1:], len(text), False)]}, {PATH: text})
        self.trace = []

    def call(self, u, addr, size, data):
        if self.functions[addr]=='f_read':
            name, offset, _=self.handles[u.reg_read(UC_ARM_REG_R0)]
            if name==PATH:
                self.trace.append((offset,u.reg_read(UC_ARM_REG_R2)))
        return super().call(u,addr,size,data)


def reference(lines):
    offsets=[0]
    for line in lines: offsets.append(offsets[-1]+len(line))
    return offsets


def body(frame):
    # The true byte-vs-line scrollbar differs. Compare every body pixel
    # containing text, whitespace and row positions, excluding just the rail.
    return b''.join(frame[y*128:y*128+124] for y in range(14,112))


def resume(d):
    # The actual linked display and media lifecycle, preserving the paused
    # UI_TASK's registers; no real USB or hardware I/O occurs.
    u=d.u
    c=u.context_save()
    for fn in ('UI_Suspend','UI_Resume'):
        u.reg_write(UC_ARM_REG_LR,RETURN)
        u.emu_start(d.sym[fn],RETURN)
    u.context_restore(c)
    return d.verify(refresh=True)


def mount_state(d,elf,mounted):
    u=d.u
    # The generic desktop fixture starts with SystemFSIsMounted patched to
    # true. Restore just the overwritten bytes in this isolated emulator.
    sym=d.sym['SystemFSIsMounted']
    at=sym&~1
    with elf.open('rb') as src:
        for segment in ELFFile(src).iter_segments():
            if segment['p_type']=='PT_LOAD' and segment['p_vaddr']<=at<segment['p_vaddr']+segment['p_filesz']:
                loc=at-segment['p_vaddr']
                u.mem_write(at,segment.data()[loc:loc+(4 if sym&1 else 8)])
                break
        else: raise AssertionError('no loaded mount function')
    u.ctl_flush_tb()
    c=u.context_save()
    u.reg_write(UC_ARM_REG_LR,RETURN)
    u.reg_write(UC_ARM_REG_R0,int(mounted))
    u.emu_start(d.sym['SystemFSSetMounted'],RETURN)
    u.context_restore(c)


def ascii_case(elf,baseline=False):
    lines=[b'%04d pressure note\r\n'%i for i in range(5100)]
    # Include exactly 40 columns followed by CRLF and a last row with no LF.
    lines[115]=(b'X'*40)+b'\r\n'
    lines[-1]=b'DONE: actual EOF marker'
    raw=b''.join(lines);offs=reference(lines)
    v=Trace(raw);d=Desktop(elf,v)
    initial=d.verify('F2 ENTER')
    assert d.num('viewer_active') and not d.text('viewer_error')
    if baseline:
        prior=d.verify('F4')
        assert d.num('viewer_len')==4096 and prior!=initial
        return body(prior)
    assert len(v.trace)==1 and v.trace[0][0]==0 and v.trace[0][1]<=MAX_WINDOW_REQUEST
    n=len(v.trace)
    hashes=[sha256(initial).hexdigest()[:16]]
    for k,expect in [('DOWN',1),('F3',12),('F2',1),('UP',0)]:
        d.verify(k)
        assert d.num('viewer_top')==offs[expect],(k,d.num('viewer_top'),offs[expect])
    assert len(v.trace)==n, v.trace # no file transaction for warm navigation or full repaint

    # Page past the old 4096 cap in the normal direction, cross 2+ windows,
    # and reverse across the same bytes using the ordinary physical keys.
    for turn in range(1,26):
        forward=d.verify('F3')
        assert d.num('viewer_top')==offs[turn*11],(turn,d.num('viewer_top'))
    assert d.num('viewer_top')>4096
    saved=d.num('viewer_top')
    for turn in range(24,4,-1):
        d.verify('F2')
        assert d.num('viewer_top')==offs[turn*11]
    for _ in range(20): d.verify('F3')
    assert d.num('viewer_top')==saved and bytes(d.panel)==forward
    d.verify('APPS F2')
    assert d.num('viewer_top')==saved and bytes(d.panel)==forward
    n=len(v.trace)
    tail=d.verify('F4')
    assert d.num('viewer_top')==offs[-13]
    assert len(v.trace)-n<=2 and all(0<c<=MAX_WINDOW_REQUEST for _,c in v.trace)
    assert v.trace[-1][0]>len(raw)-2*MAX_WINDOW_REQUEST
    short=Desktop(elf,Trace(b''.join(lines[-12:])))
    assert body(tail)==body(short.verify('F2 ENTER'))
    hashes.append(sha256(tail).hexdigest()[:16])
    assert d.verify('F1')==initial

    # Inject a short read only for a later window. No stale bytes or live
    # handle leave that transaction. Close and retry gets the document back.
    assert d.verify("F6 ENTER")==initial # close/reopen to drop the warm tail window
    v.short=1
    d.verify('F4')
    assert d.text('viewer_error')==b'Unable to preview file' and not d.num('viewer_long')
    v.short=None
    assert d.verify('F6 ENTER F4')==tail

    # Same-size media replacement must not resurrect the old cached text or
    # offset. The linked USB resume hook increments the lease and reopens.
    fresh=b''.join(bytes([65+(i%25)])*len(row[:-2])+b'\r\n' for i,row in enumerate(lines[:-1]))+b'T'*len(lines[-1])
    assert len(fresh)==len(raw)
    v.files[PATH]=fresh
    frame=resume(d)
    assert d.num('viewer_top')==0 and body(frame)!=body(initial)
    assert body(frame)==body(Desktop(elf,Trace(fresh)).verify('F2 ENTER'))
    mount_state(d,elf,False)
    offline=d.verify(refresh=True)
    n=len(v.trace)
    calls=len(v.calls)
    after=d.verify('F5')
    assert after[14*128:]==offline[14*128:] and len(v.trace)==n and len(v.calls)==calls and not v.writes
    d.verify('F4')
    assert d.text('viewer_error') and not d.num('viewer_long') and len(v.trace)==n
    assert not v.handles and not v.writes
    mount_state(d,elf,True)
    resume(d)
    assert d.verify('F6 ENTER')[14*128:]==frame[14*128:]
    assert not v.handles and not v.writes
    print(f'ASCII {len(raw):,} B; start/tail LCD {hashes}; {len(v.trace)} total bounded file reads; short read and same-size media replacement PASS',flush=True)
    return body(tail)


def unicode_case(elf):
    # Most early blocks are ASCII; the tail must nevertheless select native
    # Chinese glyph pitch. Body rows fit well below the forty-column wrap
    # and avoid optional-pack-only characters.
    lines=[b'%04d ASCII prefix\r\n'%i for i in range(801)]
    lines += [('%03d 数据计算活页\r\n'%i).encode() for i in range(61)]
    offs=reference(lines)
    raw=b''.join(lines)
    v=Trace(raw);d=Desktop(elf,v)
    initial=d.verify('F2 ENTER')
    assert d.num('viewer_top')==0
    tail=d.verify('9')
    assert d.num('viewer_top')==offs[-9]>4096
    short=Desktop(elf,Trace(b''.join(lines[-8:])))
    assert body(tail)==body(short.verify('F2 ENTER'))
    d.verify('UP')
    assert d.num('viewer_top')==offs[-10]
    assert d.verify('DOWN')==tail and d.num('viewer_top')==offs[-9]
    assert d.verify('0')==initial
    assert not v.writes and all(0<c<=MAX_WINDOW_REQUEST for _,c in v.trace)
    print(f'UTF-8 after ASCII prefix ({len(raw):,} B), native Han tail and reversible adjacent scroll PASS',flush=True)
    return body(tail)


if __name__=='__main__':
    p=ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path,nargs='+')
    p.add_argument('--baseline',type=Path)
    a=p.parse_args()
    prior=ascii_case(a.baseline,True) if a.baseline else None
    previous=None
    for elf in a.elf:
        print(elf,flush=True)
        result=(ascii_case(elf),unicode_case(elf))
        if prior is not None: assert result[0]!=prior
        if previous is not None: assert result==previous
        previous=result
