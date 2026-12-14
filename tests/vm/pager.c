/* Exercise the actual fault loop, MiniLZO and TLSF with synchronous mock I/O. */
#include <assert.h>
#include <setjmp.h>
#include <stdlib.h>
#include "vmMgr.c"

volatile uint32_t swapping;
uint32_t g_mem_comp_rate[16], g_mem_comp_rate_ptr;
static jmp_buf done;
static pageFaultInfo_t pending;
static unsigned reads, invalidations, allocs, writes;
static uint32_t watched_va;
static unsigned watched_clean, watched_invalidate;
static uint8_t sector[2048];
static uint32_t access_mode;
static uint8_t *mapped;

BaseType_t xQueueReceive(QueueHandle_t q, void *item, TickType_t timeout)
{
    if (!pending.FSR) longjmp(done, 1);
    *(pageFaultInfo_t *)item = pending;
    pending.FSR = 0;
    return pdTRUE;
}

static uint8_t *fault(uint32_t va, uint32_t fsr)
{
    mapped = NULL;
    pending.FaultMemAddr = va;
    pending.FSR = fsr;
    if (!setjmp(done)) vmMgr_task();
    assert(mapped);
    return mapped;
}

void mmu_map_page(uint32_t va, uint32_t pa, uint32_t ap, bool c, bool b)
{
    assert(va == pending.FaultMemAddr);
    mapped = (uint8_t *)(uintptr_t)pa;
    access_mode = ap;
}

int MTD_ReadPhyPage(uint32_t page, uint32_t offset, uint32_t size, uint8_t *buf)
{
    assert(!offset && size == 2048);
    ++reads;
    uint32_t first = 2 * (page - FLASH_SYSTEM_BLOCK * 64U);
    memset(buf, first, 1024);
    memset(buf + 1024, first + 1, 1024);
    return 0;
}

int FTL_ReadSector(uint32_t n, uint32_t count, uint8_t *buf)
{
    assert(n == ZRAM_COMPRESSED_SIZE / 2048 && count == 1);
    memcpy(buf, sector, sizeof sector);
    return 0;
}
int FTL_WriteSector(uint32_t n, uint32_t count, uint8_t *buf)
{
    assert(n == ZRAM_COMPRESSED_SIZE / 2048 && count == 1);
    memcpy(sector, buf, sizeof sector);
    ++writes;
    return 0;
}

void *pvPortMalloc(size_t size) { ++allocs; return malloc(size); }
void vPortFree(void *p) { free(p); }
void vTaskEnterCritical(void) {}
void vTaskExitCritical(void) {}
void vTaskResume(TaskHandle_t t) { abort(); }
void vTaskSuspend(TaskHandle_t t) { abort(); }
void VM_Unconscious(TaskHandle_t t, const char *r, uint32_t a, uint32_t f) { abort(); }
int reload_DFLPT_seg(uint32_t seg) { return 0; }
void mmu_unmap_all_vm(void) {}
void mmu_clean_invalidate_dcache_all(void) {}
void mmu_invalidate_icache(void) {}
void mmu_invalidate_icache_range(uint32_t va, uint32_t len) {}
void mmu_clean_invalidated_dcache(uint32_t va, uint32_t len)
{
    if (va == watched_va) ++watched_clean;
}
void mmu_invalidate_dcache(uint32_t va, uint32_t len)
{
    if (va == watched_va) ++watched_invalidate;
    ++invalidations;
}
void mmu_drain_buffer(void) {}
void mmu_unmap_page(uint32_t va) {}
void mmu_invalidate_tlb_mva(uint32_t va) {}
BaseType_t xQueueSemaphoreTake(QueueHandle_t q, TickType_t t) { abort(); }
BaseType_t xQueueGenericSend(QueueHandle_t q, const void *p, TickType_t t, BaseType_t pos) { abort(); }

static void evict(uint32_t va)
{
    for (unsigned i = 1; vram_lookup_idx(va) != CACHE_IDX_NONE; ++i) {
        assert(i < ZRAM_MAX_PAGES);
        uint32_t candidate = VM_RAM_BASE + i * VRAM_PAGE_SIZE;
        if (vram_lookup_idx(candidate) == CACHE_IDX_NONE)
            fault(candidate, FSR_DATA_ACCESS_UNMAP_DAB);
    }
}

/* Keep 100 incompressible pages in the pool and rewrite resident pages.
 * Retaining outdated raw copies on upgrade would exhaust the 112 KiB pool. */
static void rewrite_under_pressure(void)
{
    uint8_t pattern[VRAM_PAGE_SIZE];
    uint32_t seed = 12345;
    for (size_t i = 0; i < sizeof pattern; ++i) {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        pattern[i] = (uint8_t)seed;
    }
    vmMgr_ReleaseAllPage();
    const unsigned count = NUM_CACHEPAGE_VRAM + 100;
    for (unsigned pass = 0; pass < 3; ++pass) {
        for (unsigned i = 0; i < count; ++i) {
            uint32_t va = VM_RAM_BASE + i * VRAM_PAGE_SIZE;
            uint8_t *p = fault(va, FSR_DATA_ACCESS_UNMAP_DAB);
            if (pass) {
                assert(p[0] == (uint8_t)(i + pass - 1));
                assert(!memcmp(p + 1, pattern + 1, sizeof pattern - 1));
            }
            if (access_mode == AP_READONLY) p = fault(va, FSR_DATA_WR_RDONLY);
            assert(access_mode == AP_SYSRW_USRRW);
            memcpy(p, pattern, sizeof pattern);
            p[0] = (uint8_t)(i + pass);
        }
        unsigned stored = 0;
        for (unsigned i = 0; i < count; ++i)
            if (ZRAMSize_Tab[i] == (ZRAM_FLAG_RAW | VRAM_PAGE_SIZE)) ++stored;
        assert(stored == 100);
    }
}

static void pool_bounds(void)
{
    _Alignas(16) static uint8_t pool[4096 + 32];
    for (size_t n = 4096; n < 4096 + 16; ++n) {
        memset(pool, 0, n);
        memset(pool + n, 0xa5, sizeof pool - n);
        assert(init_memory_pool(n, pool) != (size_t)-1);
        assert(pool[n] == 0xa5);
        destroy_memory_pool(pool);
    }
}

int main(void)
{
    pool_bounds();
    assert((uintptr_t)CachePageTotal <= UINT32_MAX);
    vmMgr_ReleaseAllPage();
    assert(zram_pool_inited);
    assert(!mapList_AddPartitionMap(MAP_PART_RAWFLASH, PERM_R, VM_ROM_BASE,
                                    FLASH_SYSTEM_BLOCK * 64U, VM_ROM_SIZE));
    assert(!mapList_AddPartitionMap(MAP_PART_FTL, PERM_R | PERM_W, VM_RAM_BASE, 0, VM_RAM_SIZE));

    for (unsigned i = 0; i <= NUM_CACHEPAGE_VROM; ++i) {
        uint8_t *p = fault(VM_ROM_BASE + i * VROM_PAGE_SIZE, FSR_DATA_ACCESS_UNMAP_PAB);
        assert(p[0] == i && p[1023] == i && access_mode == AP_READONLY);
        assert(reads == i / 2 + 1);
    }
    for (unsigned i = 0; i < VROM_PINNED_PAGES; ++i)
        assert(vrom_lookup_idx(VM_ROM_BASE + i * VROM_PAGE_SIZE) != CACHE_IDX_NONE);
    unsigned before = reads;
    uint32_t victim = VM_ROM_BASE + VROM_PINNED_PAGES * VROM_PAGE_SIZE;
    assert(vrom_l2_find(victim) != CACHE_IDX_NONE);
    assert(*fault(victim, FSR_DATA_ACCESS_UNMAP_PAB) == VROM_PINNED_PAGES);
    assert(reads == before && vrom_l2_find(victim) == CACHE_IDX_NONE);

    uint32_t va = VM_RAM_BASE;
    size_t baseline = get_used_size(ZRAM);
    uint8_t *page = fault(va, FSR_DATA_ACCESS_UNMAP_DAB);
    assert(access_mode == AP_SYSRW_USRRW);
    memset(page, 42, VRAM_PAGE_SIZE);
    before = invalidations;
    assert(fault(va, FSR_DATA_ACCESS_UNMAP_DAB) == page && invalidations == before);
    evict(va);
    assert(get_used_size(ZRAM) > baseline);
    assert(*fault(va, FSR_DATA_ACCESS_UNMAP_DAB) == 42 && access_mode == AP_READONLY);
    page = fault(va, FSR_DATA_WR_RDONLY);
    assert(access_mode == AP_SYSRW_USRRW && get_used_size(ZRAM) == baseline);
    memset(page, 0, VRAM_PAGE_SIZE);
    evict(va);
    assert(!ZRAMOffset_Tab[0] && !ZRAMSize_Tab[0]);
    assert(*fault(va, FSR_DATA_ACCESS_UNMAP_DAB) == 0);

    mem_swap_enable = true;
    before = allocs;
    memset(sector, 7, sizeof sector);
    va += ZRAM_COMPRESSED_SIZE + VRAM_PAGE_SIZE;
    assert(*fault(va, FSR_DATA_ACCESS_UNMAP_DAB) == 7);
    memset(fault(va, FSR_DATA_WR_RDONLY), 9, VRAM_PAGE_SIZE);
    watched_va = va;
    evict(va);
    assert(watched_clean == 1 && watched_invalidate == 0);
    assert(writes == 1 && sector[1023] == 7 && sector[1024] == 9);
    assert(*fault(va, FSR_DATA_ACCESS_UNMAP_DAB) == 9 && allocs == before);
    uint8_t *block = tlsf_malloc(32);
    assert(block);
    memset(block, 0x42, 32);
    size_t used = get_used_size(ZRAM);
    assert(!tlsf_realloc(block, SIZE_MAX));
    assert(get_used_size(ZRAM) == used && block[0] == 0x42 && block[31] == 0x42);
    tlsf_free(block);
    assert(tlsf_malloc(1U << 18) == NULL);
    assert(tlsf_malloc((size_t)-1) == NULL);
    assert(tlsf_calloc((size_t)-1, 2U) == NULL);
    /* The permission fault was queued while this page was resident. */
    watched_clean = watched_invalidate = 0;
    evict(va);
    assert(watched_clean == 0 && watched_invalidate == 1 && writes == 1);
    assert(*fault(va, FSR_DATA_WR_RDONLY) == 9 && access_mode == AP_READONLY);
    assert(*fault(va, FSR_DATA_WR_RDONLY) == 9 && access_mode == AP_SYSRW_USRRW);
    rewrite_under_pressure();
    vmMgr_ReleaseAllPage();
    assert(get_used_size(ZRAM) == baseline);
    for (unsigned i = 0; i < ZRAM_MAX_PAGES; ++i)
        assert(!ZRAMOffset_Tab[i] && !ZRAMSize_Tab[i]);
    mapListInit();
    puts("PASS TLSF bounds, VROM sibling/victim/pinning, duplicate and stale faults, "
         "clean/dirty eviction, ZRAM rewrite/zero/reset, swap, raw page pressure");
}
