"""Compare a same-object ARM VROM re-link with its control ELF.

PYTHONPATH=build/arm-sim python3 -B tools/check_vrom_profile.py old.elf new.elf
This checks symbol boundaries and load ranges, not the runtime MMU or IRQ timing.
"""
import argparse
from pathlib import Path

from elftools.elf.elffile import ELFFile


PINNED = ('IRQ_ISR', 'SWI_ISR', 'SysIRQ_Handler', 'SysSWI_Handler',
          'll_vm_pop_key', '__malloc_lock', '__malloc_unlock',
          'vTaskSwitchContext', 'xTaskIncrementTick', 'vTaskResumeAllFast')
DATA = ('SYSTEM_STACK', '__HEAP_START', 'g_cas_stack', 'g_cas_stack_busy')
END = 0x104000


def read(path):
    with path.open('rb') as f:
        elf = ELFFile(f)
        assert elf.header['e_machine'] == 'EM_ARM' and elf.header['e_entry'] == 0x100000
        seg = [s for s in elf.iter_segments() if s['p_type'] == 'PT_LOAD']
        assert len(seg) == 3 and [s['p_flags'] for s in seg] == [5, 6, 6]
        code, data, zero = seg
        assert code['p_vaddr'] == code['p_paddr'] == 0x100000
        assert code['p_filesz'] == code['p_memsz']
        assert data['p_paddr'] == code['p_vaddr'] + code['p_filesz']
        assert data['p_vaddr'] == 0x2007000 and data['p_filesz'] == data['p_memsz']
        assert data['p_vaddr'] + data['p_filesz'] <= zero['p_vaddr']
        assert zero['p_filesz'] == 0
        assert zero['p_vaddr'] + zero['p_memsz'] <= 0x2054000
        size = data['p_paddr'] + data['p_filesz'] - 0x100000
        assert 0 < size <= 0x400000
        symbols, first, const = {}, {}, []
        for sym in elf.get_section_by_name('.symtab').iter_symbols():
            name = sym.name
            if not name or name.startswith('$'):
                continue
            addr, n = sym['st_value'], sym['st_size']
            if name in PINNED + DATA + ('mp_div',):
                symbols[name] = (addr, n)
            if 0x100000 <= addr < END and sym['st_info']['type'] in ('STT_FUNC', 'STT_NOTYPE'):
                first[name] = (addr, n)
            if 0x100000 <= addr < 0x500000 and sym['st_info']['type'] == 'STT_OBJECT':
                const.append((addr, name, n))
        for k in PINNED:
            addr, n = symbols[k]
            assert 0x100000 <= addr and (addr & ~1) + max(1, n) <= END, (k, addr, n)
        addr, n = symbols.pop('mp_div')
        assert not (addr & ~1) % 1024 and 0 < n <= 1024
        print(path, 'SYS', size, 'heap', hex(symbols['__HEAP_START'][0]), 'mp_div', hex(addr), n)
        print('Symbols starting in first 16 KiB:', len(first), 'crossing its end:',
              [k for k,(a,s) in first.items() if (a & ~1)+s > END])
        # Constant identities may be local and duplicated; compare their
        # full relative order, not addresses, which move with code size.
        order = [(name,n) for _,name,n in sorted(const)]
        dims = [(s['p_vaddr'],s['p_filesz'],s['p_memsz']) for s in (data,zero)]
        return symbols,first,dims,order


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('control', type=Path)
    p.add_argument('candidate', type=Path)
    args = p.parse_args()
    a, b = read(args.control), read(args.candidate)
    assert a[0] == b[0] and a[1] == b[1] and a[2] == b[2]
    assert a[3] == b[3], 'VROM constant ordering changed'
    print('PASS fixed entries, mapped RAM, pin crossings and', len(a[3]), 'ordered VROM objects')
