#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "SystemConfig.h"
#include "FreeRTOS.h"
#include "queue.h"
#include "semphr.h"
#include "task.h"

#include "FTL_up.h"
#include "display_up.h"
#include "mtd_up.h"

#include "../debug.h"

#include "llapi.h"
#include "llapi_code.h"
#include "mapList.h"
#include "mmu.h"
#include "vmMgr.h"

#if SEPARATE_VMM_CACHE
    #if MEM_COMPRESSION_ALGORITHM == MINILZO
        #include "minilzo.h"
    #elif MEM_COMPRESSION_ALGORITHM == QUICKLZ
        #include "quicklz.h"
    #endif
    #include "tlsf/tlsf.h"
#endif

typedef struct CachePageInfo_t {
    struct CachePageInfo_t *prev;
    struct CachePageInfo_t *next;
    uint32_t mapToVirtAddr;
    uint32_t PageOnPhyAddr;
    uint32_t onPart;
    uint32_t onSector;
    uint32_t sectorOffset;
    bool dirty;
    bool lock;
} CachePageInfo_t;

#if SEPARATE_VMM_CACHE
    #define ZRAM_MAX_PAGES (ZRAM_COMPRESSED_SIZE / PAGE_SIZE)

    uint8_t CachePageTotal[PAGE_SIZE * (NUM_CACHEPAGE_VROM + NUM_CACHEPAGE_VRAM)] __attribute__((aligned(PAGE_SIZE)));
    uint8_t *CachePageVROM = &CachePageTotal[0];
    uint8_t *CachePageVRAM = &CachePageTotal[PAGE_SIZE * NUM_CACHEPAGE_VROM];
    uint8_t ZRAM[ZRAM_SIZE] __attribute__((aligned(8)));

    static void *ZRAMAddress_Tab[ZRAM_MAX_PAGES];
    static uint16_t ZRAMSize_Tab[ZRAM_MAX_PAGES];
    static bool zram_pool_inited = false;
    static SemaphoreHandle_t zram_mutex = NULL;

    static CachePageInfo_t CachePageInfoVROM[NUM_CACHEPAGE_VROM];
    static CachePageInfo_t CachePageInfoVRAM[NUM_CACHEPAGE_VRAM];

    static CachePageInfo_t *CachePageVROMCur = NULL;
    static CachePageInfo_t *CachePageVROMHead = NULL;
    static CachePageInfo_t *CachePageVROMTail = NULL;

    static CachePageInfo_t *CachePageVRAMCur = NULL;
    static CachePageInfo_t *CachePageVRAMHead = NULL;
    static CachePageInfo_t *CachePageVRAMTail = NULL;

    #define CACHEVROM_PAGEn_BASE(n) ((uint32_t)(&CachePageVROM[(n) * PAGE_SIZE]))
    #define CACHEVRAM_PAGEn_BASE(n) ((uint32_t)(&CachePageVRAM[(n) * PAGE_SIZE]))

    bool mem_swap_enable = false;

    static uint32_t compress_buffer[(2U * PAGE_SIZE) / sizeof(uint32_t) + 12U] __attribute__((aligned(8)));
    #if MEM_COMPRESSION_ALGORITHM == MINILZO
        static uint32_t comp_wrkbuffer[2048U / sizeof(uint32_t)] __attribute__((aligned(8)));
    #elif MEM_COMPRESSION_ALGORITHM == QUICKLZ
        static qlz_state_compress comp_state;
        static qlz_state_decompress decomp_state;
    #endif

    extern uint32_t g_mem_comp_rate[16];
    extern uint32_t g_mem_comp_rate_ptr;
#else
    uint8_t CachePage[PAGE_SIZE * NUM_CACHEPAGE] __attribute__((aligned(PAGE_SIZE)));
    static CachePageInfo_t CachePageInfo[NUM_CACHEPAGE];
    static CachePageInfo_t *CachePageCur = NULL;
    static CachePageInfo_t *CachePageHead = NULL;
    static CachePageInfo_t *CachePageTail = NULL;
    #define CACHE_PAGEn_BASE(n) ((uint32_t)(&CachePage[(n) * PAGE_SIZE]))

    #if USE_TINY_PAGE
        static uint8_t page_save_wr_buf[2048] __attribute__((aligned(8)));
        static uint8_t page_save_rd_buf[2048] __attribute__((aligned(8)));
        static uint32_t pagebuf_last_rd = 0xFFFFFFFFU;
    #endif
#endif

#if (VMRAM_USE_FTL == 0)
    uint8_t vm_ram_none_ftl[VM_RAM_SIZE_NONE_FTL] __attribute__((aligned(PAGE_SIZE)));
#endif

static bool vmMgrInit = false;

uint32_t g_page_vram_fault_cnt = 0U;
uint32_t g_page_vrom_fault_cnt = 0U;
volatile bool g_vm_in_pagefault = false;

QueueHandle_t PageFaultQueue = NULL;

extern volatile uint32_t swapping;

uint8_t *VMMGR_GetCacheAddress(void)
{
#if SEPARATE_VMM_CACHE
    return CachePageTotal;
#else
    return CachePage;
#endif
}

static void taskAccessFaultAddr(pageFaultInfo_t *info, const char *res)
{
    VM_ERR("Access Invalid Address:%08lx\n", (unsigned long)info->FaultMemAddr);
    VM_ERR("%s\n", (res != NULL) ? res : "(null)");

    if (info->FaultTask != NULL) {
        uint32_t *tcb = (uint32_t *)info->FaultTask;
        uint32_t *regs = (uint32_t *)tcb[1];
        if (regs != NULL) {
            regs -= 16;
            for (int i = 0; i < 16; i++) {
                VM_ERR("SAVED REGS[%d]:%08lx\n", i, (unsigned long)regs[i]);
            }
        }
    }

    switch (info->FSR) {
    case FSR_UNKNOWN:
        VM_Unconscious(info->FaultTask, "[UNK]", info->FaultMemAddr, info->FSR);
        break;
    case FSR_DATA_UNALIGN:
        VM_Unconscious(info->FaultTask, "[ACCESS UNALIGN]", info->FaultMemAddr, info->FSR);
        break;
    case FSR_INST_FETCH:
        VM_Unconscious(info->FaultTask, "[INS FETCH]", info->FaultMemAddr, info->FSR);
        break;
    case FSR_DATA_WR_RDONLY:
        VM_Unconscious(info->FaultTask, "[WR RO]", info->FaultMemAddr, info->FSR);
        break;
    case FSR_DATA_ACCESS_UNMAP_DAB:
    case FSR_DATA_ACCESS_UNMAP_PAB:
        VM_Unconscious(info->FaultTask, "[MEMORY UNMAP]", info->FaultMemAddr, info->FSR);
        break;
    case FSR_ZRAM_OOM:
        VM_Unconscious(info->FaultTask, "[ZRAM OOM]", info->FaultMemAddr, info->FSR);
        break;
    case FSR_SWAP_NOTENABLE:
        VM_Unconscious(info->FaultTask, "[SWAP NOT ENABLE]", info->FaultMemAddr, info->FSR);
        break;
    case FSR_NAND_IO_ERR:
        VM_Unconscious(info->FaultTask, "[NAND IO ERR]", info->FaultMemAddr, info->FSR);
        break;
    case FSR_ZRAM_CORRUPT:
        VM_Unconscious(info->FaultTask, "[ZRAM CORRUPT]", info->FaultMemAddr, info->FSR);
        break;
    case FSR_UNDEF_INST:
        VM_Unconscious(info->FaultTask, "[UND]", info->FaultMemAddr, info->FSR);
        break;
    default:
        VM_Unconscious(info->FaultTask, "[???]", info->FaultMemAddr, info->FSR);
        break;
    }
}

bool vmMgr_CheckAddrVaild(uint32_t addr)
{
    MapList_t *L = mapList_findVirtAddrInWhichMap(addr);
    if (L == NULL) {
        return false;
    }
    return ((addr - L->VMemStartAddr) < L->memSize);
}

bool vmMgr_checkUserRangeValid(uint32_t addr, uint32_t len, uint32_t perm)
{
    if ((len == 0U) || (addr < (uint32_t)MEMORY_SIZE)) {
        return false;
    }

    uint32_t end = addr + (len - 1U);
    if (end < addr) {
        return false;
    }

#if (VMRAM_USE_FTL == 0)
    if ((addr >= (uint32_t)VM_RAM_BASE) &&
        ((addr - (uint32_t)VM_RAM_BASE) < (uint32_t)VM_RAM_SIZE_NONE_FTL) &&
        ((end - (uint32_t)VM_RAM_BASE) < (uint32_t)VM_RAM_SIZE_NONE_FTL)) {
        return ((perm & ~(uint32_t)(PERM_R | PERM_W)) == 0U);
    }
#endif

    MapList_t *entry = mapList_findVirtAddrInWhichMap(addr);
    if (entry == NULL) {
        return false;
    }

    /* Both addr and end must fall within this single MapList_t entry */
    if ((end - entry->VMemStartAddr) >= entry->memSize) {
        return false;
    }

    if ((entry->perm & perm) != perm) {
        return false;
    }

    return true;
}

bool vmMgr_checkAddressValid(uint32_t address, uint32_t perm)
{
    return vmMgr_checkUserRangeValid(address, 1U, perm);
}

/* Unified doubly-linked LRU list helpers */
static CachePageInfo_t *lru_pop_head_to_tail(CachePageInfo_t **head, CachePageInfo_t **tail)
{
    CachePageInfo_t *cur = *head;
    if ((cur == NULL) || (cur->next == NULL)) {
        return cur;
    }

    *head = cur->next;
    (*head)->prev = NULL;

    (*tail)->next = cur;
    cur->prev = *tail;
    cur->next = NULL;
    *tail = cur;

    return cur;
}

static void lru_move_node_to_tail(CachePageInfo_t **head, CachePageInfo_t **tail, CachePageInfo_t *item)
{
    if ((item == NULL) || (item == *tail)) {
        return;
    }

    if (item == *head) {
        (void)lru_pop_head_to_tail(head, tail);
        return;
    }

    if ((item->prev != NULL) && (item->next != NULL)) {
        item->prev->next = item->next;
        item->next->prev = item->prev;
        item->prev = *tail;
        item->next = NULL;
        (*tail)->next = item;
        *tail = item;
    }
}

static CachePageInfo_t *lru_search_by_vaddr(CachePageInfo_t *tail, uint32_t vaddr)
{
    CachePageInfo_t *tmp = tail;
    while (tmp != NULL) {
        if (tmp->mapToVirtAddr == vaddr) {
            return tmp;
        }
        tmp = tmp->prev;
    }
    return NULL;
}

/*
 * ARM926EJ-S VIVT cache coherency helpers:
 * - Before unmapping an evicted VA, clean+invalidate D-cache, drain write
 *   buffer, invalidate I-cache for that VA range, then unmap + invalidate TLB.
 * - After mapping a newly loaded VA (both DAB and PAB), invalidate D-cache and
 *   I-cache for that VA range, drain write buffer, and invalidate TLB.
 */
static void vm_evict_unmap_va(uint32_t old_va)
{
    if (old_va != 0U) {
        mmu_clean_invalidated_dcache(old_va, PAGE_SIZE);
        mmu_drain_buffer();
        mmu_invalidate_icache_range(old_va, PAGE_SIZE);
        mmu_unmap_page(old_va);
    }
}

static void vm_post_map_sync(uint32_t va)
{
    mmu_invalidate_dcache(va, PAGE_SIZE);
    mmu_invalidate_icache_range(va, PAGE_SIZE);
    mmu_drain_buffer();
    mmu_invalidate_tlb();
}

#if SEPARATE_VMM_CACHE

static void zram_lock(void)
{
    if (zram_mutex != NULL) {
        (void)xSemaphoreTake(zram_mutex, portMAX_DELAY);
    } else {
        taskENTER_CRITICAL();
    }
}

static void zram_unlock(void)
{
    if (zram_mutex != NULL) {
        (void)xSemaphoreGive(zram_mutex);
    } else {
        taskEXIT_CRITICAL();
    }
}

void zram_info(uint32_t *free, uint32_t *total)
{
    uint32_t used = ZRAM_SIZE;

    if (zram_pool_inited) {
        zram_lock();
        used = (uint32_t)get_used_size(ZRAM);
        zram_unlock();
    }

    /* Dereference caller pointers only after releasing ZRAM lock to prevent page-fault deadlock */
    if (free != NULL) {
        *free = (used < (uint32_t)ZRAM_SIZE) ? ((uint32_t)ZRAM_SIZE - used) : 0U;
    }
    if (total != NULL) {
        *total = (uint32_t)ZRAM_SIZE;
    }
}

static void record_comp_rate(uint32_t compressed_bytes)
{
    if (g_mem_comp_rate_ptr >= 16U) {
        g_mem_comp_rate_ptr = 0U;
    }
    g_mem_comp_rate[g_mem_comp_rate_ptr++] = (compressed_bytes * 100U) / PAGE_SIZE;
    if (g_mem_comp_rate_ptr >= 16U) {
        g_mem_comp_rate_ptr = 0U;
    }
}

static int save_cache_page(CachePageInfo_t *cache_page)
{
    if ((cache_page == NULL) || (!cache_page->dirty) || (cache_page->onPart != MAP_PART_FTL)) {
        return 0;
    }

    mmu_clean_invalidated_dcache(cache_page->mapToVirtAddr, PAGE_SIZE);
    mmu_drain_buffer();

    uint32_t ind = (cache_page->onSector * 2048U + cache_page->sectorOffset) / PAGE_SIZE;
    if (ind < ZRAM_MAX_PAGES) {
        if (!zram_pool_inited) {
            VM_ERR("ZRAM pool not initialized!\n");
            return -2;
        }

        const void *src_data = NULL;
        size_t store_len = 0U;

#if MEM_COMPRESSION_ALGORITHM == QUICKLZ
        store_len = qlz_compress((const void *)cache_page->PageOnPhyAddr,
                                 (char *)compress_buffer, PAGE_SIZE, &comp_state);
        if ((store_len == 0U) || (store_len > sizeof(compress_buffer)) || (store_len > UINT16_MAX)) {
            VM_ERR("QUICKLZ COMP ERR: sz=%lu\n", (unsigned long)store_len);
            return -5;
        }
        src_data = (const void *)compress_buffer;
#elif MEM_COMPRESSION_ALGORITHM == MINILZO
        lzo_uint sz = sizeof(compress_buffer);
        int comp_ret = lzo1x_1_compress(
            (const lzo_bytep)cache_page->PageOnPhyAddr,
            PAGE_SIZE,
            (lzo_bytep)compress_buffer,
            &sz,
            comp_wrkbuffer);
        if ((comp_ret != LZO_E_OK) || (sz == 0U) || (sz > sizeof(compress_buffer)) || (sz > UINT16_MAX)) {
            VM_ERR("ZRAM COMP ERR: ret=%d, sz=%lu\n", comp_ret, (unsigned long)sz);
            return -5;
        }
        store_len = (size_t)sz;
        src_data = (const void *)compress_buffer;
#else
        store_len = PAGE_SIZE;
        src_data = (const void *)cache_page->PageOnPhyAddr;
#endif

        record_comp_rate((uint32_t)store_len);

        zram_lock();
        void *new_ptr = tlsf_realloc(ZRAMAddress_Tab[ind], store_len);
        if (new_ptr != NULL) {
            ZRAMAddress_Tab[ind] = new_ptr;
            ZRAMSize_Tab[ind] = (uint16_t)store_len;
        }
        zram_unlock();

        if (new_ptr == NULL) {
            VM_ERR("ZRAM OOM! ind=%lu req=%lu\n", (unsigned long)ind, (unsigned long)store_len);
            return -2;
        }

        memcpy(new_ptr, src_data, store_len);
    } else {
        if (!mem_swap_enable) {
            VM_ERR("SWAP IS NOT ENABLE!!\n");
            return -3;
        }

        int ftl_ret = FTL_ReadSector(cache_page->onSector, 1U, (uint8_t *)compress_buffer);
        if (ftl_ret != 0) {
            VM_ERR("SWAP FTL_ReadSector failed: ret=%d, sec=%lu\n", ftl_ret, (unsigned long)cache_page->onSector);
            return -4;
        }

        memcpy((uint8_t *)compress_buffer + cache_page->sectorOffset,
               (const uint8_t *)cache_page->PageOnPhyAddr, PAGE_SIZE);

        ftl_ret = FTL_WriteSector(cache_page->onSector, 1U, (uint8_t *)compress_buffer);
        if (ftl_ret != 0) {
            VM_ERR("SWAP FTL_WriteSector failed: ret=%d, sec=%lu\n", ftl_ret, (unsigned long)cache_page->onSector);
            return -4;
        }
    }

    cache_page->dirty = false;
    return 0;
}

void vmMgr_ReleaseAllPage(void)
{
    /* Flush all dirty lines and invalidate VIVT caches BEFORE unmapping and zeroing SRAM */
    mmu_clean_invalidate_dcache_all();
    mmu_invalidate_icache();

    for (uint32_t addr = VM_ROM_BASE; addr < (VM_ROM_BASE + VM_ROM_SIZE); addr += PAGE_SIZE) {
        mmu_unmap_page(addr);
    }
    for (uint32_t addr = VM_RAM_BASE; addr < (VM_RAM_BASE + VM_RAM_SIZE); addr += PAGE_SIZE) {
        mmu_unmap_page(addr);
    }

    mmu_invalidate_tlb();

    memset(CachePageTotal, 0, sizeof(CachePageTotal));
    memset(CachePageInfoVRAM, 0, sizeof(CachePageInfoVRAM));
    memset(CachePageInfoVROM, 0, sizeof(CachePageInfoVROM));

    for (uint32_t i = 0U; i < NUM_CACHEPAGE_VROM; i++) {
        CachePageInfoVROM[i].dirty = false;
        CachePageInfoVROM[i].onPart = 0U;
        CachePageInfoVROM[i].onSector = 0U;
        CachePageInfoVROM[i].sectorOffset = 0U;
        CachePageInfoVROM[i].PageOnPhyAddr = CACHEVROM_PAGEn_BASE(i);
        CachePageInfoVROM[i].mapToVirtAddr = 0U;
        CachePageInfoVROM[i].lock = false;
        CachePageInfoVROM[i].prev = (i > 0U) ? &CachePageInfoVROM[i - 1U] : NULL;
        CachePageInfoVROM[i].next = (i + 1U < NUM_CACHEPAGE_VROM) ? &CachePageInfoVROM[i + 1U] : NULL;
    }

    CachePageVROMCur = CachePageVROMHead = &CachePageInfoVROM[0];
    CachePageVROMTail = &CachePageInfoVROM[NUM_CACHEPAGE_VROM - 1U];

    for (uint32_t i = 0U; i < NUM_CACHEPAGE_VRAM; i++) {
        CachePageInfoVRAM[i].dirty = false;
        CachePageInfoVRAM[i].onPart = 0U;
        CachePageInfoVRAM[i].onSector = 0U;
        CachePageInfoVRAM[i].sectorOffset = 0U;
        CachePageInfoVRAM[i].PageOnPhyAddr = CACHEVRAM_PAGEn_BASE(i);
        CachePageInfoVRAM[i].mapToVirtAddr = 0U;
        CachePageInfoVRAM[i].lock = false;
        CachePageInfoVRAM[i].prev = (i > 0U) ? &CachePageInfoVRAM[i - 1U] : NULL;
        CachePageInfoVRAM[i].next = (i + 1U < NUM_CACHEPAGE_VRAM) ? &CachePageInfoVRAM[i + 1U] : NULL;
    }

    CachePageVRAMCur = CachePageVRAMHead = &CachePageInfoVRAM[0];
    CachePageVRAMTail = &CachePageInfoVRAM[NUM_CACHEPAGE_VRAM - 1U];
}

#else

void zram_info(uint32_t *free, uint32_t *total)
{
    if (free != NULL) {
        *free = 0U;
    }
    if (total != NULL) {
        *total = 0U;
    }
}

static int save_cache_page(CachePageInfo_t *cache_page)
{
    if ((cache_page == NULL) || (!cache_page->dirty) || (cache_page->onPart != MAP_PART_FTL)) {
        return 0;
    }

    mmu_clean_invalidated_dcache(cache_page->mapToVirtAddr, PAGE_SIZE);
    mmu_drain_buffer();

#if USE_TINY_PAGE
    int ret = FTL_ReadSector(cache_page->onSector, 1U, page_save_wr_buf);
    if (ret != 0) {
        return -4;
    }
    memcpy(&page_save_wr_buf[cache_page->sectorOffset], (const uint8_t *)cache_page->PageOnPhyAddr, PAGE_SIZE);
    ret = FTL_WriteSector(cache_page->onSector, 1U, page_save_wr_buf);
    if (pagebuf_last_rd == cache_page->onSector) {
        pagebuf_last_rd = 0xFFFFFFFFU;
    }
#else
    int ret = FTL_WriteSector(cache_page->onSector, 2U, (uint8_t *)cache_page->PageOnPhyAddr);
#endif
    if (ret != 0) {
        return -4;
    }

    cache_page->dirty = false;
    return 0;
}

void vmMgr_ReleaseAllPage(void)
{
    mmu_clean_invalidate_dcache_all();
    mmu_invalidate_icache();

    for (uint32_t addr = VM_ROM_BASE; addr < (VM_ROM_BASE + VM_ROM_SIZE); addr += PAGE_SIZE) {
        mmu_unmap_page(addr);
    }
    for (uint32_t addr = VM_RAM_BASE; addr < (VM_RAM_BASE + VM_RAM_SIZE); addr += PAGE_SIZE) {
        mmu_unmap_page(addr);
    }

    mmu_invalidate_tlb();

    memset(CachePage, 0, sizeof(CachePage));
    memset(CachePageInfo, 0, sizeof(CachePageInfo));

    for (uint32_t i = 0U; i < NUM_CACHEPAGE; i++) {
        CachePageInfo[i].dirty = false;
        CachePageInfo[i].onPart = 0U;
        CachePageInfo[i].onSector = 0U;
        CachePageInfo[i].sectorOffset = 0U;
        CachePageInfo[i].PageOnPhyAddr = CACHE_PAGEn_BASE(i);
        CachePageInfo[i].mapToVirtAddr = 0U;
        CachePageInfo[i].lock = false;
        CachePageInfo[i].prev = (i > 0U) ? &CachePageInfo[i - 1U] : NULL;
        CachePageInfo[i].next = (i + 1U < NUM_CACHEPAGE) ? &CachePageInfo[i + 1U] : NULL;
    }

    CachePageCur = CachePageHead = &CachePageInfo[0];
    CachePageTail = &CachePageInfo[NUM_CACHEPAGE - 1U];
}

#endif

void __attribute__((optimize("-Os"))) vmMgr_task(void)
{
    pageFaultInfo_t currentFault;
    MapList_t *mapinfo;

    for (;;) {
        while (xQueueReceive(PageFaultQueue, &currentFault, portMAX_DELAY) == pdTRUE) {
            if (currentFault.FaultTask != NULL) {
                vTaskSuspend(currentFault.FaultTask);
            }

            VM_INFO("PAGE FAULT TASK [%s]. access %08lx, FSR:%08lx\n",
                    (currentFault.FaultTask != NULL) ? pcTaskGetName(currentFault.FaultTask) : "NULL",
                    (unsigned long)currentFault.FaultMemAddr,
                    (unsigned long)currentFault.FSR);

            switch (currentFault.FSR) {
            case FSR_DATA_ACCESS_UNMAP_PAB:
            case FSR_DATA_ACCESS_UNMAP_DAB: {
#if USE_HARDWARE_DFLPT
                if (reload_DFLPT_seg(currentFault.FaultMemAddr >> 20) == 2) {
                    swapping = 0U;
                    g_vm_in_pagefault = false;
                    if (currentFault.FaultTask != NULL) {
                        vTaskResume(currentFault.FaultTask);
                    }
                    continue;
                }
#endif

                if (!vmMgr_CheckAddrVaild(currentFault.FaultMemAddr)) {
                    taskAccessFaultAddr(&currentFault, "Area is not mapped.");
                    if (currentFault.FSR == FSR_DATA_ACCESS_UNMAP_PAB) {
                        printf("PAB\n");
                    } else {
                        printf("DAB\n");
                    }
                    g_vm_in_pagefault = false;
                    break;
                }

                VM_INFO("Catch UnMap Mem:%s,%08lx\n",
                        (currentFault.FaultTask != NULL) ? pcTaskGetName(currentFault.FaultTask) : "NULL",
                        (unsigned long)currentFault.FaultMemAddr);

                mapinfo = mapList_findVirtAddrInWhichMap(currentFault.FaultMemAddr);
                if (mapinfo == NULL) {
                    taskAccessFaultAddr(&currentFault, "Unknown Map.");
                    g_vm_in_pagefault = false;
                    break;
                }

                uint32_t page_va = currentFault.FaultMemAddr & ~(uint32_t)(PAGE_SIZE - 1U);
                uint32_t rel_offset = page_va - mapinfo->VMemStartAddr;
                uint32_t sector_num = mapinfo->PartStartSector + (rel_offset / 2048U);
                uint32_t sector_off = rel_offset % 2048U;

#if SEPARATE_VMM_CACHE
                switch (mapinfo->part) {
                case MAP_PART_RAWFLASH: {
                    CachePageInfo_t *existing = lru_search_by_vaddr(CachePageVROMTail, page_va);
                    if (existing != NULL) {
                        lru_move_node_to_tail(&CachePageVROMHead, &CachePageVROMTail, existing);
                        mmu_map_page(existing->mapToVirtAddr, existing->PageOnPhyAddr,
                                     AP_READONLY, VM_CACHE_ENABLE, VM_BUFFER_ENABLE);
                        vm_post_map_sync(existing->mapToVirtAddr);
                        swapping = 0U;
                        g_vm_in_pagefault = false;
                        if (currentFault.FaultTask != NULL) {
                            vTaskResume(currentFault.FaultTask);
                        }
                        break;
                    }

                    g_page_vrom_fault_cnt++;
                    CachePageVROMCur = lru_pop_head_to_tail(&CachePageVROMHead, &CachePageVROMTail);
                    vm_evict_unmap_va(CachePageVROMCur->mapToVirtAddr);
                    CachePageVROMCur->mapToVirtAddr = 0U;
                    CachePageVROMCur->onPart = 0U;
                    CachePageVROMCur->dirty = false;

                    int mtd_ret = MTD_ReadPhyPage(sector_num, sector_off, PAGE_SIZE,
                                                  (uint8_t *)CachePageVROMCur->PageOnPhyAddr);
                    if (mtd_ret < 0) {
                        VM_ERR("VROM MTD_ReadPhyPage failed: ret=%d, sec=%lu, off=%lu\n",
                               mtd_ret, (unsigned long)sector_num, (unsigned long)sector_off);
                        currentFault.FSR = FSR_NAND_IO_ERR;
                        taskAccessFaultAddr(&currentFault, "NAND read failed.");
                        g_vm_in_pagefault = false;
                        break;
                    }

                    CachePageVROMCur->mapToVirtAddr = page_va;
                    CachePageVROMCur->onPart = (uint32_t)mapinfo->part;
                    CachePageVROMCur->onSector = sector_num;
                    CachePageVROMCur->sectorOffset = sector_off;
                    CachePageVROMCur->dirty = false;

                    mmu_map_page(
                        CachePageVROMCur->mapToVirtAddr,
                        CachePageVROMCur->PageOnPhyAddr,
                        AP_READONLY,
                        VM_CACHE_ENABLE,
                        VM_BUFFER_ENABLE);

                    vm_post_map_sync(CachePageVROMCur->mapToVirtAddr);

                    swapping = 0U;
                    g_vm_in_pagefault = false;
                    if (currentFault.FaultTask != NULL) {
                        vTaskResume(currentFault.FaultTask);
                    }
                    break;
                }

                case MAP_PART_FTL: {
                    CachePageInfo_t *existing = lru_search_by_vaddr(CachePageVRAMTail, page_va);
                    if (existing != NULL) {
                        lru_move_node_to_tail(&CachePageVRAMHead, &CachePageVRAMTail, existing);
                        mmu_map_page(existing->mapToVirtAddr, existing->PageOnPhyAddr,
                                     existing->dirty ? AP_SYSRW_USRRW : AP_READONLY,
                                     VM_CACHE_ENABLE, VM_BUFFER_ENABLE);
                        vm_post_map_sync(existing->mapToVirtAddr);
                        swapping = 0U;
                        g_vm_in_pagefault = false;
                        if (currentFault.FaultTask != NULL) {
                            vTaskResume(currentFault.FaultTask);
                        }
                        break;
                    }

                    g_page_vram_fault_cnt++;
                    CachePageVRAMCur = lru_pop_head_to_tail(&CachePageVRAMHead, &CachePageVRAMTail);

                    int save_ret = save_cache_page(CachePageVRAMCur);
                    if (save_ret == -2) {
                        currentFault.FSR = FSR_ZRAM_OOM;
                        taskAccessFaultAddr(&currentFault, "ZRAM OUT OF MEMORY");
                        g_vm_in_pagefault = false;
                        break;
                    } else if (save_ret == -3) {
                        currentFault.FSR = FSR_SWAP_NOTENABLE;
                        taskAccessFaultAddr(&currentFault, "SWAP NOT ENABLE");
                        g_vm_in_pagefault = false;
                        break;
                    } else if (save_ret == -4) {
                        currentFault.FSR = FSR_NAND_IO_ERR;
                        taskAccessFaultAddr(&currentFault, "SWAP NAND IO ERROR");
                        g_vm_in_pagefault = false;
                        break;
                    } else if (save_ret < 0) {
                        currentFault.FSR = FSR_ZRAM_CORRUPT;
                        taskAccessFaultAddr(&currentFault, "ZRAM COMPRESSION FAILED");
                        g_vm_in_pagefault = false;
                        break;
                    }

                    vm_evict_unmap_va(CachePageVRAMCur->mapToVirtAddr);
                    CachePageVRAMCur->mapToVirtAddr = 0U;
                    CachePageVRAMCur->onPart = 0U;
                    CachePageVRAMCur->dirty = false;

                    uint32_t zram_ind = (sector_num * 2048U + sector_off) / PAGE_SIZE;
                    if (zram_ind < ZRAM_MAX_PAGES) {
                        if (ZRAMAddress_Tab[zram_ind] != NULL) {
#if MEM_COMPRESSION_ALGORITHM == QUICKLZ
                            size_t out_len = qlz_decompress(
                                (const char *)ZRAMAddress_Tab[zram_ind],
                                (void *)CachePageVRAMCur->PageOnPhyAddr,
                                &decomp_state);
                            if (out_len != PAGE_SIZE) {
                                VM_ERR("QUICKLZ DECOMP ERR: out=%lu\n", (unsigned long)out_len);
                                currentFault.FSR = FSR_ZRAM_CORRUPT;
                                taskAccessFaultAddr(&currentFault, "ZRAM decompression failed.");
                                g_vm_in_pagefault = false;
                                break;
                            }
#elif MEM_COMPRESSION_ALGORITHM == MINILZO
                            lzo_uint out_len = PAGE_SIZE;
                            uint16_t comp_len = ZRAMSize_Tab[zram_ind];
                            int lzo_ret = LZO_E_ERROR;
                            if (comp_len > 0U) {
                                lzo_ret = lzo1x_decompress_safe(
                                    (const lzo_bytep)ZRAMAddress_Tab[zram_ind],
                                    (lzo_uint)comp_len,
                                    (lzo_bytep)CachePageVRAMCur->PageOnPhyAddr,
                                    &out_len,
                                    NULL);
                            }
                            if ((lzo_ret != LZO_E_OK) || (out_len != PAGE_SIZE)) {
                                VM_ERR("DECOMP ERR: ret=%d, in=%u, out=%lu, ind=%lu\n",
                                       lzo_ret, (unsigned int)comp_len,
                                       (unsigned long)out_len, (unsigned long)zram_ind);
                                currentFault.FSR = FSR_ZRAM_CORRUPT;
                                taskAccessFaultAddr(&currentFault, "ZRAM decompression failed.");
                                g_vm_in_pagefault = false;
                                break;
                            }
#else
                            memcpy((void *)CachePageVRAMCur->PageOnPhyAddr,
                                   ZRAMAddress_Tab[zram_ind], PAGE_SIZE);
#endif
                        } else {
                            /* First fault on a fresh VM_RAM page: zero-fill backing SRAM */
                            memset((void *)CachePageVRAMCur->PageOnPhyAddr, 0, PAGE_SIZE);
                        }
                    } else {
                        if (mem_swap_enable) {
                            int ftl_ret = FTL_ReadSector(sector_num, 1U, (uint8_t *)compress_buffer);
                            if (ftl_ret != 0) {
                                VM_ERR("SWAP FTL_ReadSector failed: ret=%d, sec=%lu\n",
                                       ftl_ret, (unsigned long)sector_num);
                                currentFault.FSR = FSR_NAND_IO_ERR;
                                taskAccessFaultAddr(&currentFault, "SWAP NAND READ ERROR");
                                g_vm_in_pagefault = false;
                                break;
                            }
                            memcpy((uint8_t *)CachePageVRAMCur->PageOnPhyAddr,
                                   (const uint8_t *)compress_buffer + sector_off, PAGE_SIZE);
                        } else {
                            VM_ERR("SWAP NOT ENABLED for zram_ind=%lu!\n", (unsigned long)zram_ind);
                            currentFault.FSR = FSR_SWAP_NOTENABLE;
                            taskAccessFaultAddr(&currentFault, "SWAP NOT ENABLE");
                            g_vm_in_pagefault = false;
                            break;
                        }
                    }

                    CachePageVRAMCur->mapToVirtAddr = page_va;
                    CachePageVRAMCur->onPart = (uint32_t)mapinfo->part;
                    CachePageVRAMCur->onSector = sector_num;
                    CachePageVRAMCur->sectorOffset = sector_off;
                    CachePageVRAMCur->dirty = false;

                    mmu_map_page(
                        CachePageVRAMCur->mapToVirtAddr,
                        CachePageVRAMCur->PageOnPhyAddr,
                        AP_READONLY,
                        VM_CACHE_ENABLE,
                        VM_BUFFER_ENABLE);

                    vm_post_map_sync(CachePageVRAMCur->mapToVirtAddr);

                    swapping = 0U;
                    g_vm_in_pagefault = false;
                    if (currentFault.FaultTask != NULL) {
                        vTaskResume(currentFault.FaultTask);
                    }
                    break;
                }

                default:
                    VM_ERR("VMMGR: Unknown map partition %d!\n", mapinfo->part);
                    taskAccessFaultAddr(&currentFault, "Unknown map partition.");
                    g_vm_in_pagefault = false;
                    break;
                }
#else
                CachePageCur = lru_pop_head_to_tail(&CachePageHead, &CachePageTail);
                if (save_cache_page(CachePageCur) < 0) {
                    currentFault.FSR = FSR_NAND_IO_ERR;
                    taskAccessFaultAddr(&currentFault, "Swap save failed.");
                    g_vm_in_pagefault = false;
                    break;
                }
                vm_evict_unmap_va(CachePageCur->mapToVirtAddr);
                CachePageCur->mapToVirtAddr = 0U;
                CachePageCur->onPart = 0U;
                CachePageCur->dirty = false;

                int ret = -1;
                switch (mapinfo->part) {
                case MAP_PART_RAWFLASH:
                    g_page_vrom_fault_cnt++;
#if USE_TINY_PAGE
                    ret = MTD_ReadPhyPage(sector_num, sector_off, PAGE_SIZE,
                                          (uint8_t *)CachePageCur->PageOnPhyAddr);
#else
                    ret = MTD_ReadPhyPage(sector_num, 0U, 2048U, (uint8_t *)CachePageCur->PageOnPhyAddr);
                    if (ret >= 0) {
                        ret = MTD_ReadPhyPage(sector_num + 1U, 0U, 2048U,
                                              (uint8_t *)(CachePageCur->PageOnPhyAddr + 2048U));
                    }
#endif
                    break;

                case MAP_PART_FTL:
                    g_page_vram_fault_cnt++;
#if USE_TINY_PAGE
                    ret = 0;
                    if (pagebuf_last_rd != sector_num) {
                        ret = FTL_ReadSector(sector_num, 1U, page_save_rd_buf);
                    }
                    if (ret == 0) {
                        memcpy((uint8_t *)CachePageCur->PageOnPhyAddr,
                               &page_save_rd_buf[sector_off], PAGE_SIZE);
                        pagebuf_last_rd = sector_num;
                    }
#else
                    ret = FTL_ReadSector(sector_num, 2U, (uint8_t *)CachePageCur->PageOnPhyAddr);
#endif
                    break;

                default:
                    ret = -1;
                    break;
                }

                if (ret >= 0) {
                    CachePageCur->mapToVirtAddr = page_va;
                    CachePageCur->onPart = (uint32_t)mapinfo->part;
                    CachePageCur->onSector = sector_num;
                    CachePageCur->sectorOffset = sector_off;
                    CachePageCur->dirty = false;

                    mmu_map_page(
                        CachePageCur->mapToVirtAddr,
                        CachePageCur->PageOnPhyAddr,
                        AP_READONLY,
                        VM_CACHE_ENABLE,
                        VM_BUFFER_ENABLE);

                    vm_post_map_sync(CachePageCur->mapToVirtAddr);

                    swapping = 0U;
                    g_vm_in_pagefault = false;
                    if (currentFault.FaultTask != NULL) {
                        vTaskResume(currentFault.FaultTask);
                    }
                } else {
                    currentFault.FSR = FSR_NAND_IO_ERR;
                    taskAccessFaultAddr(&currentFault, "Remap Failed.");
                    g_vm_in_pagefault = false;
                }
#endif
                break;
            }

            case FSR_DATA_WR_RDONLY: {
                VM_INFO("Catch WR RO Mem:%s,%08lx\n",
                        (currentFault.FaultTask != NULL) ? pcTaskGetName(currentFault.FaultTask) : "NULL",
                        (unsigned long)currentFault.FaultMemAddr);

                mapinfo = mapList_findVirtAddrInWhichMap(currentFault.FaultMemAddr);
                if ((mapinfo != NULL) && ((mapinfo->perm & PERM_W) != 0U)) {
                    uint32_t page_va = currentFault.FaultMemAddr & ~(uint32_t)(PAGE_SIZE - 1U);
#if SEPARATE_VMM_CACHE
                    CachePageInfo_t *gotCache = lru_search_by_vaddr(CachePageVRAMTail, page_va);
#else
                    CachePageInfo_t *gotCache = lru_search_by_vaddr(CachePageTail, page_va);
#endif
                    if (gotCache != NULL) {
                        gotCache->dirty = true;
#if SEPARATE_VMM_CACHE
                        lru_move_node_to_tail(&CachePageVRAMHead, &CachePageVRAMTail, gotCache);
#else
                        lru_move_node_to_tail(&CachePageHead, &CachePageTail, gotCache);
#endif
                        mmu_clean_invalidated_dcache(gotCache->mapToVirtAddr, PAGE_SIZE);
                        mmu_drain_buffer();
                        mmu_map_page(gotCache->mapToVirtAddr,
                                     gotCache->PageOnPhyAddr,
                                     AP_SYSRW_USRRW, VM_CACHE_ENABLE, VM_BUFFER_ENABLE);
                        mmu_invalidate_tlb();

                        g_page_vram_fault_cnt++;
                        swapping = 0U;
                        g_vm_in_pagefault = false;
                        if (currentFault.FaultTask != NULL) {
                            vTaskResume(currentFault.FaultTask);
                        }
                    } else {
                        VM_ERR("search_vram_cache_page_by_vaddr failed for %08lx\n",
                               (unsigned long)page_va);
                        taskAccessFaultAddr(&currentFault, "VRAM cache page not found.");
                        g_vm_in_pagefault = false;
                    }
                } else {
                    taskAccessFaultAddr(&currentFault, "Memory can not be written.");
                    g_vm_in_pagefault = false;
                }
                break;
            }

            case FSR_UNDEF_INST:
                taskAccessFaultAddr(&currentFault, "Undefined instruction.");
                g_vm_in_pagefault = false;
                break;

            case FSR_DATA_UNALIGN:
                taskAccessFaultAddr(&currentFault, "Unaligned data access.");
                g_vm_in_pagefault = false;
                break;

            case FSR_UNKNOWN:
                taskAccessFaultAddr(&currentFault, "Unknown memory fault.");
                g_vm_in_pagefault = false;
                break;

            default:
                VM_ERR("Unknown Task Fault Reason:%08lx\n", (unsigned long)currentFault.FSR);
                taskAccessFaultAddr(&currentFault, "Unhandled fault reason.");
                g_vm_in_pagefault = false;
                break;
            }

            swapping = 0U;
        }
    }
}

void vmMgr_init(void)
{
    PageFaultQueue = xQueueCreate(32, sizeof(pageFaultInfo_t));
    if (PageFaultQueue == NULL) {
        VM_ERR("FATAL: PageFaultQueue creation failed!\n");
    }

#if SEPARATE_VMM_CACHE
    zram_mutex = xSemaphoreCreateMutex();
    size_t pool_sz = init_memory_pool(sizeof(ZRAM), ZRAM);
    if (pool_sz == (size_t)-1) {
        VM_ERR("FATAL: ZRAM TLSF init_memory_pool failed!\n");
        zram_pool_inited = false;
    } else {
        zram_pool_inited = true;
    }
    memset(ZRAMAddress_Tab, 0, sizeof(ZRAMAddress_Tab));
    memset(ZRAMSize_Tab, 0, sizeof(ZRAMSize_Tab));
#endif

    mapListInit();
    mmu_init();

    vmMgr_ReleaseAllPage();

    DisplayFillBox(48, 80, 208, 96, 200);
    DisplayFillBox(50, 82, 206, 94, 255);
    for (int i = 54; i <= 90; ++i) {
        DisplayFillBox(i - 2, 84, i, 92, 72);
    }

    if (mapList_AddPartitionMap(MAP_PART_RAWFLASH, PERM_R, VM_ROM_BASE, FLASH_SYSTEM_BLOCK * 64U, VM_ROM_SIZE) != 0U) {
        VM_ERR("FATAL: Failed to register VM_ROM partition map!\n");
    }

#if (VMRAM_USE_FTL == 1)
    if (mapList_AddPartitionMap(MAP_PART_FTL, PERM_R | PERM_W, VM_RAM_BASE, 0U, VM_RAM_SIZE) != 0U) {
        VM_ERR("FATAL: Failed to register VM_RAM partition map!\n");
    }
#else
    uint32_t paddr = (uint32_t)vm_ram_none_ftl;
    for (uint32_t vaddr = VM_RAM_BASE; vaddr < (VM_RAM_BASE + VM_RAM_SIZE_NONE_FTL); vaddr += PAGE_SIZE) {
        mmu_map_page(vaddr, paddr, AP_SYSRW_USRRW, VM_CACHE_ENABLE, VM_BUFFER_ENABLE);
        paddr += PAGE_SIZE;
    }
    mmu_invalidate_tlb();
#endif

    INFO("Virtual Memory Enable.\n");
    vmMgrInit = true;
}

bool vmMgrInited(void)
{
    return vmMgrInit;
}
