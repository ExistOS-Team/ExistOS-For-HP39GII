#!/usr/bin/env python3
"""Offline opt55-compatible HP39gII loader layout gate. No device I/O.

PYTHONPATH=build/arm-sim python3 -B tools/check_loader_profile.py \
    build/my-trial/OSLoader/rom.elf --arm-copy --borrow 32 --diagnostics
Default expectation: switches off; add --identical-to old/rom.elf for exact
ELF and flat-binary rollback. Both files require a matching adjacent rom.bin.
This checks layout, not device operation, clean-frame semantics or USB timing.
"""
import argparse
from pathlib import Path

from elftools.elf.elffile import ELFFile


def require(condition, detail):
    if not condition:
        raise ValueError(detail)


def verify(path, *, arm_copy=False, borrow=0, diagnostics=False, identical_to=None):
    require(borrow in (0, 32, 64), "unexpected borrowed KiB")
    binary = path.with_suffix(".bin").read_bytes()
    with path.open("rb") as src:
        elf = ELFFile(src)
        require(elf.header["e_machine"] == "EM_ARM" and elf.header["e_entry"] == 0,
                "expected ARM loader entry at zero")
        parts = [p for p in elf.iter_segments() if p["p_type"] == "PT_LOAD"]
        require(len(parts) == 2 and [p["p_flags"] for p in parts] == [5, 6],
                "expected RX + RW load regions")
        code, data = parts
        require(code["p_paddr"] == 0 and code["p_filesz"] == code["p_memsz"] and
                code["p_filesz"] <= data["p_paddr"] and
                data["p_paddr"] + data["p_filesz"] == len(binary) and
                data["p_paddr"] + data["p_memsz"] == 0x76000,
                "unexpected load/heap geometry")
        flat = bytearray(len(binary))
        for part in parts:
            a = part["p_paddr"]
            require(a == part["p_vaddr"], "unexpected physical alias")
            flat[a:a + part["p_filesz"]] = part.data()
        require(flat == binary, "ELF load bytes do not match companion rom.bin")
        symbols = {s.name: (s["st_value"], s["st_size"])
                   for s in elf.get_section_by_name(".symtab").iter_symbols() if s.name}
    for name, addr in (("__cached_bss_start__", 0x54000), ("__HEAP_START", 0x76000),
                       ("__bss_end", 0x76000), ("CachePageTotal", 0x1D000),
                       ("vm_dma_buf", 0x537E0)):
        require(symbols[name][0] == addr, f"unexpected address: {name}")
    n = 10 + borrow
    spans = []
    for name, size, alignment in (
            ("CachePageTotal", 196*1024, 1024), ("vm_dma_buf", 2048, 32),
            ("_dcd_data", 768, 2048), ("ZRAM", 112*1024, 8),
            ("zram_staging_buf", 1024, 32), ("vrom_l2_data", 10*1024, 32),
            ("vrom_l2_va", 4*n, 4), ("vrom_l2_prev", n, 1), ("vrom_l2_next", n, 1),
            ("CachePageInfoVRAM", 68*8, 4), ("CachePageInfoVROM", 128*8, 4),
            ("VromVaToCache", 4096, 1), ("VramVaToCache", 1024, 1)):
        addr, actual = symbols[name]
        require(not addr % alignment and actual == size and
                len(binary) <= addr < addr + size <= 0x76000, f"unexpected region: {name}")
        spans.append((addr, addr + size, name))
    for name, expected in (("vrom_copy_page", arm_copy), ("vrom_copy_probe", diagnostics),
                           ("g_page_diag", diagnostics), ("vrom_loan", bool(borrow)),
                           ("tlsf_page_scratch", bool(borrow))):
        require((name in symbols) == expected, f"unexpected feature state: {name}")
    for name, size in (("g_page_diag", 24), ("vrom_loan", 4)):
        if name in symbols:
            addr, actual = symbols[name]
            require(actual == size and not addr % 4 and len(binary) <= addr < addr + size <= 0x76000,
                    f"unexpected state region: {name}")
            spans.append((addr, addr + size, name))
    spans.sort()
    for left, right in zip(spans, spans[1:]):
        require(left[1] <= right[0], f"overlap: {left[2]} and {right[2]}")
    usb = symbols["_dcd_data"][0]
    require(usb in (0x1C000, 0x1C800), "USB table moved outside its original page")
    require((b"VM L2:" in binary) == diagnostics, "diagnostic output state differs")
    if identical_to is not None:
        require(path.read_bytes() == identical_to.read_bytes() and
                binary == identical_to.with_suffix(".bin").read_bytes(),
                "not an exact ELF and binary rollback")
    return len(binary), usb


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("loader", type=Path)
    parser.add_argument("--arm-copy", action="store_true")
    parser.add_argument("--borrow", type=int, choices=[0, 32, 64], default=0)
    parser.add_argument("--diagnostics", action="store_true")
    parser.add_argument("--identical-to", type=Path)
    flags = parser.parse_args()
    count, usb = verify(flags.loader, arm_copy=flags.arm_copy, borrow=flags.borrow,
                        diagnostics=flags.diagnostics, identical_to=flags.identical_to)
    print(f"PASS {count} B, heap 0x76000, USB {usb:#x}, borrowed limit {flags.borrow} KiB")
