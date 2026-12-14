#ifndef __MMU_H__
#define __MMU_H__

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>

#define L1PTE_INTERPRET_INVALID     (0x0U)
#define L1PTE_INTERPRET_COARSE      (0x1U)
#define L1PTE_INTERPRET_SECTION     (0x2U)
#define L1PTE_INTERPRET_FINE        (0x3U)

#define AP_READONLY                 (0U)
#define AP_SYSRW_USRNONE            (1U)
#define AP_SYSRW_USROR              (2U)
#define AP_SYSRW_USRRW              (3U)

#define HARDWARE_MEMORY_DOMAIN      0U
#define OSLOADER_MEMORY_DOMAIN      1U
#define VM_RAM_DOMAIN               2U
#define VM_ROM_DOMAIN               3U

void mmu_init(void);

void mmu_map_page(
    uint32_t vaddr,
    uint32_t paddr,
    uint32_t AP,
    bool cache,
    bool buffer
);

void mmu_unmap_page(uint32_t vaddr);
void mmu_unmap_all_vm(void);

void mmu_clean_invalidated_cache_index(uint32_t index);
void mmu_clean_invalidated_dcache(uint32_t buffer, uint32_t size);
void mmu_clean_dcache(uint32_t buffer, uint32_t size);
void mmu_invalidate_dcache(uint32_t buffer, uint32_t size);
void mmu_clean_invalidate_dcache_all(void);
void mmu_invalidate_tlb(void);
void mmu_invalidate_tlb_mva(uint32_t mva);
void mmu_invalidate_icache(void);
void mmu_invalidate_icache_mva(uint32_t mva);
void mmu_invalidate_icache_range(uint32_t buffer, uint32_t size);
void mmu_invalidate_dcache_all(void);
void mmu_drain_buffer(void);

void mmu_set_rs(uint32_t rs);
void mmu_SetDomainPermCheck(uint32_t domain, bool check);
void mmu_enable(uint32_t base);

void mmu_dumpMapInfo(void);

int reload_DFLPT_seg(uint32_t vseg);
bool mmu_is_user_range_mapped(uint32_t addr, uint32_t len, bool need_write);

#endif /* __MMU_H__ */
