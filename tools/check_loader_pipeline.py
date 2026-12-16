#!/usr/bin/env python3
"""Additional HP39 loader pipeline gate. Check the ELF, not just CMake state.

PYTHONPATH=build/arm-sim python3 -B tools/check_loader_pipeline.py \
  build/trial/OSLoader/rom.elf --arm-copy --borrow 64 --diagnostics \
  --pte SHADOW --burst ALL --lcd WIDE
No device access. Geometry and feature checks do not validate real bus timing,
cache coherency, power behaviour, or how often a reclaim is triggered.
"""
import argparse
from pathlib import Path

from elftools.elf.elffile import ELFFile
from check_loader_profile import require, verify as check_legacy


def verify(path, *, arm_copy=False, borrow=0, diagnostics=False, swap=False,
           pte="OFF", burst="OFF", lcd="OFF", mmu_lines=False, ftl_meta=False, identical_to=None):
    require(pte in ("OFF", "SHADOW") and burst in ("OFF", "FRAMES", "ALL")
            and lcd in ("OFF", "PACK", "WIDE"), "unknown pipeline")
    shadow = pte == "SHADOW"
    wide = lcd == "WIDE"
    require(not (swap and shadow), "SHADOW cannot use a physical swap")
    require(arm_copy or not (swap or shadow or burst != "OFF"), "ARM_COPY required")
    length, usb = check_legacy(path, arm_copy=arm_copy, borrow=borrow,
                               diagnostics=diagnostics, identical_to=identical_to)
    with path.open("rb") as src:
        elf = ELFFile(src)
        symbols = {s.name: (s["st_value"], s["st_size"])
                   for s in elf.get_section_by_name(".symtab").iter_symbols() if s.name}
    if mmu_lines:
        # Each routine retains the scalar tail and four MVA operations in the
        # 1 KiB loop. The runtime test additionally checks the actual addresses.
        raw = path.with_suffix(".bin").read_bytes()
        for name, crm in (("mmu_clean_invalidated_dcache", 14),
                          ("mmu_invalidate_dcache", 6),
                          ("mmu_invalidate_icache_range", 5)):
            addr, size = symbols[name]
            words = (int.from_bytes(raw[i:i+4], "little") for i in range(addr, addr+size, 4))
            require(sum((word & 0xffff0fff) == (0xee070f30 | crm) for word in words) >= 5,
                    f"missing grouped CP15 operations: {name}")
    if ftl_meta:
        addr, size = symbols.get("ftl_meta", (0, 0))
        require(size == 956 and not addr % 4 and 0x54000 <= addr and addr + size <= 0x76000,
                "wrong FTL metadata storage")
    for name, enabled in (
            ("ftl_meta", ftl_meta), ("MTD_ReadFtlMeta", ftl_meta),
            ("vrom_exchange_page", swap), ("vrom_l2_frame", shadow),
            ("zram_zero_private", burst != "OFF"), ("hp39_zram_zero_dict", burst == "ALL"),
            ("lcd_expand", lcd != "OFF"), ("secondStrip", wide),
            ("lineMemory", wide), ("lineBuffers", not wide)):
        require((name in symbols) == enabled, f"feature mismatch: {name}")
    if shadow:
        require(symbols["vrom_l2_frame"][1] == 10 + borrow, "wrong frame count")
        require(symbols["vrom_l2_data"][0] % 1024 == 0, "unaligned PTE pool")
    require(symbols["lineMemory" if wide else "lineBuffers"] == (0x535A0, 576),
            "display storage moved")
    if wide:
        addr, size = symbols["secondStrip"]
        require(size == 520 and not addr % 32 and length <= addr < addr + size <= 0x1D000,
                "unexpected extra strip location")
    spans = []
    for name in ("CachePageTotal", "vm_dma_buf", "_dcd_data", "ZRAM", "zram_staging_buf",
                 "vrom_l2_data", "vrom_l2_frame", "vrom_l2_va", "vrom_l2_prev",
                 "vrom_l2_next", "CachePageInfoVRAM", "CachePageInfoVROM", "VromVaToCache",
                 "VramVaToCache", "g_page_diag", "vrom_loan", "lineBuffers", "lineMemory",
                 "secondStrip", "ftl_meta"):
        if name in symbols:
            addr, size = symbols[name]
            require(length <= addr < addr + size <= 0x76000, f"unexpected span: {name}")
            spans.append((addr, addr + size, name))
    spans.sort()
    for left, right in zip(spans, spans[1:]):
        require(left[1] <= right[0], f"overlap: {left[2]} and {right[2]}")
    return length, usb


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("path", type=Path)
    ap.add_argument("--arm-copy", action="store_true")
    ap.add_argument("--borrow", type=int, choices=(0, 32, 64), default=0)
    ap.add_argument("--diagnostics", action="store_true")
    ap.add_argument("--swap", action="store_true")
    ap.add_argument("--pte", choices=("OFF", "SHADOW"), default="OFF")
    ap.add_argument("--burst", choices=("OFF", "FRAMES", "ALL"), default="OFF")
    ap.add_argument("--lcd", choices=("OFF", "PACK", "WIDE"), default="OFF")
    ap.add_argument("--mmu-lines", action="store_true")
    ap.add_argument("--ftl-meta", action="store_true")
    ap.add_argument("--identical-to", type=Path)
    n, u = verify(**vars(ap.parse_args()))
    print(f"PASS loader pipeline: {n} bytes; USB table at {u:#x}")
