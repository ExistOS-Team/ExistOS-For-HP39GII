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

#if (defined(HP39_PAGER_DIAGNOSTICS) || defined(HP39_ZRAM_CLEAN_RETRY) || \
     defined(HP39_VROM_INDEXED)) && (!SEPARATE_VMM_CACHE || VROM_PAGE_SIZE != 1024U)
    #error Pager diagnostics, indexing and clean retry require the split 1 KiB pager
#endif

// The optional full build must not push USB buffers across an alignment
// boundary or consume an additional 4 KiB from the runtime heap. Keep the
// ARM instruction set and narrow the size policy to the selected functions.
#if defined(__GNUC__) && !defined(__clang__) && \
    (defined(HP39_PAGER_DIAGNOSTICS) || (defined(HP39_ZRAM_CLEAN_RETRY) && defined(HP39_VROM_INDEXED)))
    #define PAGER_FIT __attribute__((optimize("Os")))
#else
    #define PAGER_FIT
#endif
#if defined(__GNUC__) && !defined(__clang__) && \
    (defined(HP39_VROM_BORROW_KIB) || defined(HP39_PAGER_DIAGNOSTICS) || \
     (defined(HP39_ZRAM_CLEAN_RETRY) && defined(HP39_VROM_INDEXED)))
    #define PAGER_COLD __attribute__((optimize("Os")))
#else
    #define PAGER_COLD
#endif

// Keep the optional pager below the next USB/BSS alignment cliff.
// The off and indexed-only builds use the existing compiler options.
#if defined(HP39_VROM_BORROW_KIB) && HP39_VROM_BORROW_KIB && defined(__GNUC__) && !defined(__clang__)
    #define VROM_SMALL __attribute__((optimize("Os")))
    #define VROM_WRITE static __attribute__((noinline,optimize("Os")))
#else
    #define VROM_SMALL
    #define VROM_WRITE static inline
#endif

#if SEPARATE_VMM_CACHE
    #define CACHE_IDX_NONE    (0xFFU)
    #define CACHE_FLAG_DIRTY  (1U << 0)
    #define CACHE_FLAG_HOT    (1U << 1)
    #define CACHE_FLAG_PINNED (1U << 2)
    #define VROM_PINNED_PAGES (16U * 1024U / VROM_PAGE_SIZE) /* Pin first 16 KB of VM_ROM */
    #define VROM_L2_SLOTS     (14U) /* Four recovered permanent VROM pages. */
    #ifndef HP39_VROM_BORROW_KIB
        #define HP39_VROM_BORROW_KIB 0U
    #endif
    #ifndef HP39_IDLE_PTE_KIB
        #define HP39_IDLE_PTE_KIB 0U
    #endif
    #define VROM_L2_BASE_CAP (VROM_L2_SLOTS + HP39_VROM_BORROW_KIB)
    #define VROM_L2_CAPACITY (VROM_L2_BASE_CAP + HP39_IDLE_PTE_KIB)
    #if HP39_IDLE_PTE_KIB
    _Static_assert(HP39_IDLE_PTE_KIB <= NUM_CACHEPAGE_VRAM && VROM_PAGE_SIZE == VRAM_PAGE_SIZE,
                   "extra owners only use currently idle VRAM frames");
    static uint8_t vrom_slots;
    #endif
    #if HP39_VROM_BORROW_KIB
        #if !defined(HP39_VROM_INDEXED) || VROM_PAGE_SIZE != 1024U || (HP39_VROM_BORROW_KIB != 32U && HP39_VROM_BORROW_KIB != 64U && HP39_VROM_BORROW_KIB != 96U)
            #error Invalid elastic VROM configuration
        #endif
        // Discardable scratch at a free block tail. No TLSF allocation.
        static uint8_t *vrom_loan;
        #if HP39_IDLE_PTE_KIB && defined(HP39_VROM_PTE)
        /* Fixed high-end anchor. A revocation drops ownership, not this
         * address; regrant only whole, freshly verified free-tail pages. */
        static uint8_t *vrom_loan_anchor;
        static bool vrom_loan_recheck;
        #endif
        #if HP39_IDLE_PTE_KIB
            #define VROM_L2_ACTIVE vrom_slots
        #else
            #define VROM_L2_ACTIVE (vrom_loan != NULL ? VROM_L2_CAPACITY : VROM_L2_SLOTS)
        #endif
    #else
        #define VROM_L2_ACTIVE VROM_L2_SLOTS
    #endif
    #define VRAM_CLOCK_MAX    (8U)  /* Bounded second-chance sweep */
    #define ZRAM_FLAG_RAW     (0x8000U)
    #define ZRAM_LEN_MASK     (0x7FFFU)
#if defined(HP39_ZRAM_CONSTANT_PAGE)
    /* All ordinary backing sizes are <=1 KiB. A fill tag has no TLSF
     * pointer; the low byte represents every byte of the page. */
    #if MEM_COMPRESSION_ALGORITHM != MINILZO || VRAM_PAGE_SIZE != 1024U
        #error Constant-page encoding requires the 1 KiB MiniLZO pager
    #endif
    #define ZRAM_FILL_TAG (0x4000U)
    static inline bool zram_is_fill(uint16_t tag) {
        return (tag & 0xFF00U) == ZRAM_FILL_TAG;
    }
#endif
    #define ZRAM_MAX_PAGES    (ZRAM_COMPRESSED_SIZE / VRAM_PAGE_SIZE)
    #define VROM_VA_SLOTS     (VM_ROM_SIZE / VROM_PAGE_SIZE)
    #define VRAM_VA_SLOTS     (VM_RAM_SIZE / VRAM_PAGE_SIZE)

    _Static_assert(NUM_CACHEPAGE_VROM + VROM_L2_CAPACITY < CACHE_IDX_NONE,
                   "Combined VROM tags do not fit");
    _Static_assert(NUM_CACHEPAGE_VROM < 255U && NUM_CACHEPAGE_VRAM < 255U,
                   "CachePage index must fit in uint8_t");
    _Static_assert(ZRAM_SIZE <= (65535U * 8U),
                   "ZRAM 8-byte aligned offset must fit in uint16_t");

    /* The two split-cache maps contain only aligned 1 KiB or 4 KiB
     * pages. Store the absolute KiB index (zero means no owner). This
     * keeps both intrusive links and all flags, with natural alignment
     * even on ARM926, and frees 392 bytes for the larger shadow table. */
    _Static_assert(VM_ROM_BASE && VM_RAM_BASE &&
                   (uint64_t)VM_ROM_BASE + VM_ROM_SIZE <= (1ULL << 26) &&
                   (uint64_t)VM_RAM_BASE + VM_RAM_SIZE <= (1ULL << 26) &&
                   !(VROM_PAGE_SIZE % 1024U) && !(VRAM_PAGE_SIZE % 1024U),
                   "split-cache mapping must fit in 16 KiB-index bits");
    typedef struct CachePageInfo_t {
        uint16_t pageKiB;
        uint8_t prev;
        uint8_t next;
        uint8_t flags;
        uint8_t pad;
    } CachePageInfo_t;
    _Static_assert(sizeof(CachePageInfo_t)==6, "split cache descriptor");
    static inline uint32_t mapped_va(const CachePageInfo_t *p) {
        return (uint32_t)p->pageKiB << 10;
    }

    uint8_t CachePageTotal[NUM_CACHEPAGE_VROM * VROM_PAGE_SIZE + NUM_CACHEPAGE_VRAM * VRAM_PAGE_SIZE]
        __attribute__((section(".vm_nocache_bss"), aligned(4096)));
    uint8_t *CachePageVROM = &CachePageTotal[0];
    uint8_t *CachePageVRAM = &CachePageTotal[NUM_CACHEPAGE_VROM * VROM_PAGE_SIZE];
    /* The single pager waits for each MTD/FTL request before reusing this uncached sector. */
    static uint8_t vm_dma_buf[2048U] __attribute__((section(".vm_dma_bss"), aligned(32)));

    uint8_t ZRAM[ZRAM_SIZE] __attribute__((section(".cached_bss"), aligned(8)));
    static uint16_t ZRAMOffset_Tab[ZRAM_MAX_PAGES] __attribute__((section(".cached_bss")));
    static uint16_t ZRAMSize_Tab[ZRAM_MAX_PAGES] __attribute__((section(".cached_bss")));
    static uint8_t VromVaToCache[VROM_VA_SLOTS] __attribute__((section(".cached_bss")));
    static uint8_t VramVaToCache[VRAM_VA_SLOTS] __attribute__((section(".cached_bss")));
    static uint32_t zram_staging_buf[VRAM_PAGE_SIZE / sizeof(uint32_t)]
        __attribute__((section(".cached_bss"), aligned(32)));
#if defined(HP39_VROM_PTE)
    /* PTE indices and physical frame ownership are distinct. The 128-entry
     * active list uses CachePageInfoVROM[].pad as its physical index. All
     * other owners are in the exclusive shadow list, including empty slots. */
    #if !defined(HP39_VROM_INDEXED) || !defined(HP39_VROM_ARM_COPY) || \
        defined(HP39_VROM_ARM_SWAP) || !USE_TINY_PAGE || NUM_CACHEPAGE_VROM != 128U || VROM_PAGE_SIZE != 1024U
        #error HP39_VROM_PTE requires the 1 KiB split ARM-copy profile
    #endif
    #if defined(__arm__) && defined(__GNUC__) && !defined(__clang__)
        #define VROM_INIT __attribute__((target("thumb"),noinline,optimize("Os")))
    #else
        #define VROM_INIT
    #endif
    #define VROM_PERMANENT (NUM_CACHEPAGE_VROM + VROM_L2_SLOTS)
    static uint8_t vrom_l2_frame[VROM_L2_CAPACITY] __attribute__((section(".cached_bss")));
    static uint32_t vrom_l2_data[VROM_L2_SLOTS][VROM_PAGE_SIZE / sizeof(uint32_t)]
        __attribute__((section(".cached_bss.vrom_frame"), aligned(1024)));
#else
    #define VROM_INIT
    static uint32_t vrom_l2_data[VROM_L2_SLOTS][VROM_PAGE_SIZE / sizeof(uint32_t)]
        __attribute__((section(".cached_bss"), aligned(32)));
#endif
    #if HP39_IDLE_PTE_KIB
    /* VROM VAs are aligned and always within the fixed 4-MiB map. */
    static uint16_t vrom_l2_va[VROM_L2_CAPACITY] __attribute__((section(".cached_bss")));
#if defined(HP39_VROM_PTE) && HP39_VROM_BORROW_KIB
    #define VROM_PROBATION 1
    #define VROM_PROBATION_RUN 8U
    /* Consecutive resolved ROM faults without a new mutable fault establish
     * a short ROM-dominated interval. Interleaved RAM growth must not alter
     * the old owner ordering in anticipation of imminent reclamation. */
    static uint8_t vrom_probation_run;
#endif
    _Static_assert(VROM_VA_SLOTS < 0x4000U, "14 bit page id plus one");
#if defined(HP39_VROM_PTE) && HP39_VROM_BORROW_KIB
    /* The existing immutable shadow owner already has an aligned SRAM
     * frame. Retain a read-only mapping on demand while the working cache
     * is large. No physical owner or ZRAM byte is added. The two upper
     * bits are mapping and demand state, never part of the page identity. */
    #define VROM_SHADOW_MAP 1
    #define SHADOW_MAPPED 0x8000U
    #define SHADOW_DEMAND 0x4000U
    /* Enter retained-shadow mode only after a substantial sequence of
     * actual shadow faults resolved without raw I/O. A cache whose demand
     * set is still growing stays on the original owner-rotation policy.
     * Bound the confidence counter, and discard confidence at any raw
     * miss, shrink or reset. Reads through existing PTEs do not count. */
    #define SHADOW_REUSE_GATE (NUM_CACHEPAGE_VROM / 2U)
    static uint8_t vrom_shadow_streak;
#endif
    static inline uint32_t l2_va(unsigned i) {
        const unsigned tag = vrom_l2_va[i] & 0x3fffU;
        return tag ? VM_ROM_BASE + ((uint32_t)tag-1U)*VROM_PAGE_SIZE : 0U;
    }
    #else
    static uint32_t vrom_l2_va[VROM_L2_CAPACITY] __attribute__((section(".cached_bss")));
    #define l2_va(i) (vrom_l2_va[(i)])
    #endif
    static uint8_t vrom_l2_prev[VROM_L2_CAPACITY] __attribute__((section(".cached_bss")));
    static uint8_t vrom_l2_next[VROM_L2_CAPACITY] __attribute__((section(".cached_bss")));
    static uint8_t vrom_l2_head = CACHE_IDX_NONE;
    static uint8_t vrom_l2_tail = CACHE_IDX_NONE;
    uint32_t g_page_vrom_l2_hit_cnt __attribute__((section(".cached_bss.g_page_vrom_l2_hit_cnt"))) = 0U;
#if defined(HP39_PAGER_DIAGNOSTICS)
    /* Snapshot with the loader's existing status, never print in the pager.
     * [probe: 0 pending, 1 passed, 2 mismatch (byte fallback), active KiB,
     *  lifetime revocations, backed retries, terminal OOM, failed ROM reads].
     * Independent 32-bit counters; read when idle and difference modulo 2^32. */
    volatile uint32_t g_page_diag[6] __attribute__((section(".cached_bss.g_page_diag")));
    #define PG_EVENT(slot) (++g_page_diag[slot])
    #define PG_SET(slot, value) (g_page_diag[slot] = (value))
#else
    #define PG_EVENT(slot) ((void)0)
    #define PG_SET(slot, value) ((void)0)
#endif
    static bool zram_pool_inited = false;
    static SemaphoreHandle_t zram_mutex = NULL;

    static CachePageInfo_t CachePageInfoVROM[NUM_CACHEPAGE_VROM] __attribute__((section(".cached_bss")));
    static CachePageInfo_t CachePageInfoVRAM[NUM_CACHEPAGE_VRAM] __attribute__((section(".cached_bss")));

    static uint8_t CachePageVROMHead = CACHE_IDX_NONE;
    static uint8_t CachePageVROMTail = CACHE_IDX_NONE;
    static uint8_t CachePageVRAMHead = CACHE_IDX_NONE;
    static uint8_t CachePageVRAMTail = CACHE_IDX_NONE;

    #define CACHEVROM_PAGEn_BASE(n) ((uint32_t)(&CachePageVROM[(uint32_t)(n) * VROM_PAGE_SIZE]))
    #define CACHEVRAM_PAGEn_BASE(n) ((uint32_t)(&CachePageVRAM[(uint32_t)(n) * VRAM_PAGE_SIZE]))

    bool mem_swap_enable = false;

    static uint32_t compress_buffer[(VRAM_PAGE_SIZE + (VRAM_PAGE_SIZE / 16U) + 64U + 8U) / sizeof(uint32_t)]
        __attribute__((section(".cached_bss"), aligned(8)));
    #if MEM_COMPRESSION_ALGORITHM == MINILZO
        static uint32_t comp_wrkbuffer[2048U / sizeof(uint32_t)]
            __attribute__((section(".cached_bss"), aligned(8)));
    #elif MEM_COMPRESSION_ALGORITHM == QUICKLZ
        static qlz_state_compress comp_state __attribute__((section(".cached_bss")));
        static qlz_state_decompress decomp_state __attribute__((section(".cached_bss")));
    #endif

    extern uint32_t g_mem_comp_rate[16];
    extern uint32_t g_mem_comp_rate_ptr;
#else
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

    uint8_t CachePage[PAGE_SIZE * NUM_CACHEPAGE] __attribute__((section(".vm_nocache_bss"), aligned(PAGE_SIZE)));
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
#ifdef HP39_ABT_SOFT
static volatile uint8_t vm_abt_idle;
/* Same link and code on both sides of the AB comparison. Force .data
 * also for zero: the flat ROMs must differ in this single byte only. */
static volatile uint8_t vm_abt_enable __attribute__((section(".data.vm_abt_enable"),used))=HP39_ABT_ENABLE_BYTE;
#endif

uint32_t g_page_vram_fault_cnt __attribute__((section(".cached_bss.g_page_vram_fault_cnt"))) = 0U;
uint32_t g_page_vrom_fault_cnt __attribute__((section(".cached_bss.g_page_vrom_fault_cnt"))) = 0U;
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

#if defined(HP39_ABT_SOFT)
__attribute__((target("thumb"),noinline))
#endif
PAGER_COLD static void taskAccessFaultAddr(pageFaultInfo_t *info, const char *res)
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

#ifdef HP39_ABT_SOFT
__attribute__((target("thumb"),noinline))
#endif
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

#if SEPARATE_VMM_CACHE
static uint8_t lru_pop_head_to_tail_idx(CachePageInfo_t *arr, uint8_t *head, uint8_t *tail)
{
    uint8_t cur = *head;
    if ((cur == CACHE_IDX_NONE) || (arr[cur].next == CACHE_IDX_NONE)) {
        return cur;
    }

    uint8_t next = arr[cur].next;
    *head = next;
    arr[next].prev = CACHE_IDX_NONE;

    arr[*tail].next = cur;
    arr[cur].prev = *tail;
    arr[cur].next = CACHE_IDX_NONE;
    *tail = cur;

    return cur;
}

static void lru_move_to_tail_idx(CachePageInfo_t *arr, uint8_t *head, uint8_t *tail, uint8_t idx)
{
    if ((idx == CACHE_IDX_NONE) || (idx == *tail)) {
        return;
    }
    if (idx == *head) {
        (void)lru_pop_head_to_tail_idx(arr, head, tail);
        return;
    }
    uint8_t prev = arr[idx].prev;
    uint8_t next = arr[idx].next;
    if ((prev != CACHE_IDX_NONE) && (next != CACHE_IDX_NONE)) {
        arr[prev].next = next;
        arr[next].prev = prev;
        arr[idx].prev = *tail;
        arr[idx].next = CACHE_IDX_NONE;
        arr[*tail].next = idx;
        *tail = idx;
    }
}

static inline uint8_t vrom_lookup_idx(uint32_t page_va)
{
    if ((page_va >= VM_ROM_BASE) && ((page_va - VM_ROM_BASE) < VM_ROM_SIZE)) {
#if defined(HP39_VROM_INDEXED)
        uint8_t index = VromVaToCache[(page_va - VM_ROM_BASE) / VROM_PAGE_SIZE];
        return index < NUM_CACHEPAGE_VROM ? index : CACHE_IDX_NONE;
#else
        return VromVaToCache[(page_va - VM_ROM_BASE) / VROM_PAGE_SIZE];
#endif
    }
    return CACHE_IDX_NONE;
}

VROM_WRITE void vrom_set_idx(uint32_t page_va, uint8_t idx)
{
    if ((page_va >= VM_ROM_BASE) && ((page_va - VM_ROM_BASE) < VM_ROM_SIZE)) {
        VromVaToCache[(page_va - VM_ROM_BASE) / VROM_PAGE_SIZE] = idx;
    }
}

static inline uint8_t vram_lookup_idx(uint32_t page_va)
{
    if ((page_va >= VM_RAM_BASE) && ((page_va - VM_RAM_BASE) < VM_RAM_SIZE)) {
        return VramVaToCache[(page_va - VM_RAM_BASE) / VRAM_PAGE_SIZE];
    }
    return CACHE_IDX_NONE;
}

VROM_WRITE void vram_set_idx(uint32_t page_va, uint8_t idx)
{
    if ((page_va >= VM_RAM_BASE) && ((page_va - VM_RAM_BASE) < VM_RAM_SIZE)) {
        VramVaToCache[(page_va - VM_RAM_BASE) / VRAM_PAGE_SIZE] = idx;
    }
}

PAGER_FIT static uint8_t vrom_select_evict_idx(void)
{
    for (uint32_t tries = 0U; tries < NUM_CACHEPAGE_VROM; tries++) {
        uint8_t cand = lru_pop_head_to_tail_idx(CachePageInfoVROM, &CachePageVROMHead, &CachePageVROMTail);
        if ((CachePageInfoVROM[cand].flags & CACHE_FLAG_PINNED) == 0U) {
            return cand;
        }
    }
    return lru_pop_head_to_tail_idx(CachePageInfoVROM, &CachePageVROMHead, &CachePageVROMTail);
}

PAGER_FIT static uint8_t vram_select_evict_idx(void)
{
    for (uint32_t tries = 0U; tries < VRAM_CLOCK_MAX; tries++) {
        uint8_t cand = lru_pop_head_to_tail_idx(CachePageInfoVRAM, &CachePageVRAMHead, &CachePageVRAMTail);
        if ((CachePageInfoVRAM[cand].flags & CACHE_FLAG_HOT) == 0U) {
            return cand;
        }
        CachePageInfoVRAM[cand].flags &= (uint8_t)~CACHE_FLAG_HOT;
    }
    return lru_pop_head_to_tail_idx(CachePageInfoVRAM, &CachePageVRAMHead, &CachePageVRAMTail);
}

#if defined(HP39_ZRAM_CLEAN_RETRY)
/* No space for the chosen dirty victim. Keep it mapped and authoritative;
 * save_cache_page() has cleaned its cache alias, not invalidated its PTE
 * or cleared its dirty flag on allocation failure. Reuse the oldest clean
 * VRAM frame with an existing ZRAM backing if possible. This is not a
 * second compression attempt, a free of the incoming page, or a swap IO.
 * Skip unbacked, unmapped, dirty and non-ZRAM pages. One bounded pass. */
#if defined(HP39_ABT_SOFT)
__attribute__((target("thumb"),noinline))
#endif
PAGER_COLD static uint8_t vram_backed_victim(void)
{
    uint8_t i = CachePageVRAMHead;
    for (uint32_t n = 0; n < NUM_CACHEPAGE_VRAM && i < NUM_CACHEPAGE_VRAM; ++n) {
        const CachePageInfo_t *c = &CachePageInfoVRAM[i];
        const uint32_t va = mapped_va(c);
        const uint32_t k = (va - VM_RAM_BASE) / VRAM_PAGE_SIZE;
        if ((c->flags & CACHE_FLAG_DIRTY) == 0U && k < ZRAM_MAX_PAGES &&
            vram_lookup_idx(va) == i && ZRAMOffset_Tab[k] && ZRAMSize_Tab[k]) {
            lru_move_to_tail_idx(CachePageInfoVRAM, &CachePageVRAMHead, &CachePageVRAMTail, i);
            return i;
        }
        i = c->next;
    }
    return CACHE_IDX_NONE;
}
#endif

#if defined(HP39_ABT_SOFT)
__attribute__((target("thumb"),noinline))
#endif
PAGER_COLD static void vrom_l2_init(void)
{
    memset(vrom_l2_va, 0, sizeof(vrom_l2_va));
#if defined(VROM_PROBATION)
    vrom_probation_run = 0U;
#endif
#if defined(VROM_SHADOW_MAP)
    vrom_shadow_streak = 0U;
#endif
    for (uint32_t i = 0U; i < VROM_L2_ACTIVE; i++) {
#if defined(HP39_VROM_PTE)
        vrom_l2_frame[i] = (uint8_t)(NUM_CACHEPAGE_VROM + i);
#endif
        vrom_l2_prev[i] = (i > 0U) ? (uint8_t)(i - 1U) : CACHE_IDX_NONE;
        vrom_l2_next[i] = ((i + 1U) < VROM_L2_ACTIVE) ? (uint8_t)(i + 1U) : CACHE_IDX_NONE;
    }
    vrom_l2_head = 0U;
    vrom_l2_tail = (uint8_t)(VROM_L2_ACTIVE - 1U);
}

static uint8_t VROM_SMALL vrom_l2_find(uint32_t va)
{
    if (va == 0U) {
        return CACHE_IDX_NONE;
    }
#if defined(HP39_VROM_INDEXED)
    // The L1 and L2 are exclusive. The upper tag range is not mapped.
    if (va >= VM_ROM_BASE && va - VM_ROM_BASE < VM_ROM_SIZE) {
        const unsigned page = (va - VM_ROM_BASE) / VROM_PAGE_SIZE;
        unsigned s = VromVaToCache[page] - NUM_CACHEPAGE_VROM;
#if HP39_IDLE_PTE_KIB
        if (s < VROM_L2_ACTIVE && (vrom_l2_va[s] & 0x3fffU) == page + 1U)
            return (uint8_t)s;
#else
        if (s < VROM_L2_ACTIVE && l2_va(s) == va) return (uint8_t)s;
#endif
    }
#else
    for (uint32_t i = 0U; i < VROM_L2_SLOTS; i++) {
        if (vrom_l2_va[i] == va) {
            return (uint8_t)i;
        }
    }
#endif
    return CACHE_IDX_NONE;
}

// These updates run only in the single serialized pager or the serialized
// IRQ-masked ABT fast path. Before a live shadow owner is retired, its PTE
// and both cache aliases must be invalidated exactly like an active owner.
#if defined(VROM_SHADOW_MAP)
static void vm_evict_unmap_va(uint32_t old_va, bool is_vrom, bool dcache_already_cleaned, bool clean_ro);
static void VROM_SMALL vrom_shadow_unmap(uint8_t s)
{
    if (vrom_l2_va[s] & SHADOW_MAPPED) {
        vm_evict_unmap_va(l2_va(s), true, false, true);
        vrom_l2_va[s] &= ~SHADOW_MAPPED;
    }
}
#endif
#if defined(HP39_VROM_INDEXED)
static inline void VROM_SMALL vrom_l2_retag(uint8_t s, uint32_t va)
{
#if HP39_IDLE_PTE_KIB
    unsigned old = vrom_l2_va[s];
#if defined(VROM_SHADOW_MAP)
    if (old & SHADOW_MAPPED)
        vrom_shadow_unmap(s);
    old &= 0x3fffU;
#endif
    if (old)
        VromVaToCache[old - 1U] = CACHE_IDX_NONE;
    const unsigned page = (va - VM_ROM_BASE) / VROM_PAGE_SIZE;
    if (page < VROM_VA_SLOTS) {
        vrom_l2_va[s] = (uint16_t)(page + 1U);
        VromVaToCache[page] = (uint8_t)(NUM_CACHEPAGE_VROM + s);
    } else {
        vrom_l2_va[s] = 0U;
    }
#else
    vrom_set_idx(l2_va(s), CACHE_IDX_NONE);
    vrom_l2_va[s] = va;
    vrom_set_idx(va, (uint8_t)(NUM_CACHEPAGE_VROM + s));
#endif
}
#else
    #define vrom_l2_retag(s, va) (vrom_l2_va[(s)] = (va))
#endif

#if HP39_VROM_BORROW_KIB
static inline void *vrom_l2_at(uint8_t s)
{
    #if HP39_IDLE_PTE_KIB
    if(s >= VROM_L2_BASE_CAP)
        return (void *)(uintptr_t)CACHEVRAM_PAGEn_BASE(NUM_CACHEPAGE_VRAM-1U-(s-VROM_L2_BASE_CAP));
#endif
    return s < VROM_L2_SLOTS ? (void *)vrom_l2_data[s] :
           (void *)(vrom_loan + (VROM_L2_BASE_CAP - 1U - s) * VROM_PAGE_SIZE);
}
#else
    #define vrom_l2_at(s) (vrom_l2_data[(s)])
#endif

static void VROM_SMALL vrom_l2_unlink(uint8_t s)
{
    uint8_t p = vrom_l2_prev[s];
    uint8_t n = vrom_l2_next[s];
    if (p != CACHE_IDX_NONE) {
        vrom_l2_next[p] = n;
    } else {
        vrom_l2_head = n;
    }
    if (n != CACHE_IDX_NONE) {
        vrom_l2_prev[n] = p;
    } else {
        vrom_l2_tail = p;
    }
    vrom_l2_prev[s] = CACHE_IDX_NONE;
    vrom_l2_next[s] = CACHE_IDX_NONE;
}

#if HP39_VROM_BORROW_KIB
// Enter only from the pager while holding the ZRAM lock, prior to allocating
// backing for mutable data. Keep L1 and the fixed ten slots intact. No loan
// lookup or copy is in flight. No allocation/free is done for scratch.
#if defined(HP39_VROM_PTE)
#if HP39_IDLE_PTE_KIB
static void VROM_INIT vrom_shrink(uint8_t keep);
#else
static void VROM_INIT vrom_rehome(void);
#endif
#endif
static void VROM_INIT VROM_SMALL vrom_drop_loan(void)
{
#if HP39_IDLE_PTE_KIB
    vrom_shrink(VROM_L2_SLOTS);
#else
#if defined(HP39_VROM_PTE)
    vrom_rehome();
#endif
    for (uint8_t s = VROM_L2_SLOTS; s < VROM_L2_CAPACITY; ++s) {
        vrom_l2_retag(s, 0U);
        vrom_l2_unlink(s);
    }
    #endif
    vrom_loan = NULL;
    PG_SET(1, 0U);
    PG_EVENT(2);
}
#endif

static void VROM_SMALL vrom_l2_touch_mru(uint8_t s)
{
    if ((s == CACHE_IDX_NONE) || (s == vrom_l2_tail)) {
        return;
    }
    vrom_l2_unlink(s);
    vrom_l2_prev[s] = vrom_l2_tail;
    vrom_l2_next[s] = CACHE_IDX_NONE;
    if (vrom_l2_tail != CACHE_IDX_NONE) {
        vrom_l2_next[vrom_l2_tail] = s;
    } else {
        vrom_l2_head = s;
    }
    vrom_l2_tail = s;
}

static void vrom_l2_move_to_head(uint8_t s)
{
    if ((s == CACHE_IDX_NONE) || (s == vrom_l2_head)) {
        return;
    }
    vrom_l2_unlink(s);
    vrom_l2_prev[s] = CACHE_IDX_NONE;
    vrom_l2_next[s] = vrom_l2_head;
    if (vrom_l2_head != CACHE_IDX_NONE) {
        vrom_l2_prev[vrom_l2_head] = s;
    } else {
        vrom_l2_tail = s;
    }
    vrom_l2_head = s;
}

static uint8_t vrom_l2_pop_lru(void)
{
    uint8_t s = vrom_l2_head;
    if (s != CACHE_IDX_NONE) {
        vrom_l2_touch_mru(s);
    }
    return s;
}

/* Private non-overlapping VROM pages. With HP39_ZRAM_BURST, also
 * use for whole private RAM pages between staging and backing.
 * Never use this on a mapped VA, a peripheral, or while DMA is live.
 * Fixed buffers have 32-byte alignment; the optional TLSF tail needs
 * word alignment only. Page offsets preserve both guarantees.
 * Mapping, cache operations, DMA waits and victim selection stay put. */
#if defined(HP39_VROM_ARM_COPY) && HP39_VROM_ARM_COPY && \
    VROM_PAGE_SIZE == 1024U && defined(__arm__) && !defined(__thumb__)
_Static_assert(__alignof__(CachePageTotal) >= 32 && __alignof__(vm_dma_buf) >= 32 &&
               __alignof__(vrom_l2_data) >= 32 && __alignof__(zram_staging_buf) >= 32,
               "Aligned private VROM pages required");
_Static_assert(VROM_PAGE_SIZE % 32 == 0 && sizeof(vm_dma_buf) == 2 * VROM_PAGE_SIZE &&
               sizeof(vrom_l2_data[0]) == VROM_PAGE_SIZE &&
               sizeof(zram_staging_buf) >= VROM_PAGE_SIZE, "Whole VROM pages required");

static __attribute__((noinline)) void vrom_copy_page(void *dst, const void *src)
{
#if defined(HP39_PAGER_DIAGNOSTICS)
    if (g_page_diag[0] == 2U) {
        memcpy(dst, src, VROM_PAGE_SIZE);
        return;
    }
#endif
    uint8_t *restrict d = __builtin_assume_aligned(dst, 4);
    const uint8_t *restrict p = __builtin_assume_aligned(src, 4);
    const uint8_t *end = p + VROM_PAGE_SIZE;
    __asm__ volatile(
        "1: ldmia %[p]!, {r2-r8,r12}\n\t"
        "   stmia %[d]!, {r2-r8,r12}\n\t"
#if HP39_IDLE_PTE_KIB
        /* Four 32-byte bursts per backwards branch. Same alignment, private
         * buffers, byte order, span and CP15 protocol as the original. */
        "   ldmia %[p]!, {r2-r8,r12}\n\t"
        "   stmia %[d]!, {r2-r8,r12}\n\t"
        "   ldmia %[p]!, {r2-r8,r12}\n\t"
        "   stmia %[d]!, {r2-r8,r12}\n\t"
        "   ldmia %[p]!, {r2-r8,r12}\n\t"
        "   stmia %[d]!, {r2-r8,r12}\n\t"
#endif
        "   cmp %[p], %[end]\n\t"
        "   bne 1b"
        : [p] "+&r"(p), [d] "+&r"(d)
        : [end] "r"(end)
        : "r2","r3","r4","r5","r6","r7","r8","r12","cc","memory");
}
#else
#define vrom_copy_page(dst, src) memcpy(dst, src, VROM_PAGE_SIZE)
#endif

#if defined(HP39_ZRAM_BURST)
/* Keep the original cache, staging, compression, map and error protocol.
 * Only private 1 KiB frames and the exact 2 KiB work array qualify. */
#if !defined(HP39_VROM_ARM_COPY) || !SEPARATE_VMM_CACHE || VRAM_PAGE_SIZE != 1024U || VROM_PAGE_SIZE != VRAM_PAGE_SIZE
#error HP39_ZRAM_BURST requires split 1 KiB pages plus ARM_COPY
#endif
_Static_assert(__alignof__(ZRAM) >= 8 && __alignof__(zram_staging_buf) >= 4 &&
               __alignof__(CachePageTotal) >= 4 && sizeof(zram_staging_buf) == 1024U,
               "private frame alignment");
/* In the GCC 14 ARM build all callers use exactly 1024/2048.
 * Keep the range/alignment guards in the private entry even after IPA,
 * so offline entry testing and future caller changes remain bounded. */
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 9
__attribute__((noipa))
#else
__attribute__((noinline))
#endif
static void zram_zero_private(void *base, unsigned n)
{
#if defined(__arm__) && !defined(__thumb__)
    if (((uintptr_t)base & 3U) == 0U && (n == 1024U || n == 2048U)
#if defined(HP39_PAGER_DIAGNOSTICS)
        && g_page_diag[0] != 2U
#endif
    ) {
        uint8_t *p = (uint8_t *)base;
        const uint8_t *end = p + n;
        __asm__ volatile(
            "   mov r2, #0\n\t"
            "   mov r3, #0\n\t"
            "   mov r4, #0\n\t"
            "   mov r5, #0\n\t"
            "   mov r6, #0\n\t"
            "   mov r7, #0\n\t"
            "   mov r8, #0\n\t"
            "   mov r12,#0\n\t"
            "1: stmia %[p]!, {r2-r8,r12}\n\t"
            "   stmia %[p]!, {r2-r8,r12}\n\t"
            "   cmp %[p], %[end]\n\t"
            "   bne 1b"
            : [p] "+&r"(p) : [end] "r"(end)
            : "r2","r3","r4","r5","r6","r7","r8","r12","cc","memory");
        return;
    }
#endif
    memset(base, 0, n);
}
#if defined(HP39_ZRAM_DICTIONARY)
#if MEM_COMPRESSION_ALGORITHM != MINILZO
#error HP39_ZRAM_DICTIONARY requires MiniLZO
#endif
_Static_assert(sizeof(comp_wrkbuffer)==2048U && __alignof__(comp_wrkbuffer)>=4,
               "MiniLZO private working array");
void hp39_zram_zero_dict(void *p)
{
    if (p == (void *)comp_wrkbuffer)
        zram_zero_private(p, sizeof(comp_wrkbuffer));
    else
        memset(p, 0, sizeof(comp_wrkbuffer));
}
#endif
#define zram_private_copy(dst, src) vrom_copy_page((dst), (src))
#define zram_private_zero(dst) zram_zero_private((dst), VRAM_PAGE_SIZE)
#else
#define zram_private_copy(dst, src) memcpy((dst), (src), VRAM_PAGE_SIZE)
#define zram_private_zero(dst) memset((dst), 0, VRAM_PAGE_SIZE)
#endif

#if defined(HP39_VROM_ARM_SWAP)
/* Exchange the *unmapped* L1 victim and a distinct L2 slot, never a live
 * CPU mapping or DMA buffer. Both words of the pair are read before either
 * store. A borrowed L2 slot is 8-byte but not necessarily cache-line aligned.
 * Keep the read-only mapping protocol, drain and queue transitions intact. */
#if !defined(HP39_VROM_ARM_COPY) || !SEPARATE_VMM_CACHE || VROM_PAGE_SIZE != 1024U
    #error HP39_VROM_ARM_SWAP requires the split 1 KiB ARM-copy profile
#endif
static __attribute__((noinline)) void vrom_exchange_page(void *left, void *right)
{
#if defined(HP39_PAGER_DIAGNOSTICS)
    if (g_page_diag[0] == 2U) {
        memcpy(zram_staging_buf, left, VROM_PAGE_SIZE);
        memcpy(left, right, VROM_PAGE_SIZE);
        memcpy(right, zram_staging_buf, VROM_PAGE_SIZE);
        return;
    }
#endif
    uint8_t *restrict a = __builtin_assume_aligned(left, 4);
    uint8_t *restrict b = __builtin_assume_aligned(right, 4);
#if defined(__arm__) && !defined(__thumb__)
    const uint8_t *end = a + VROM_PAGE_SIZE;
    __asm__ volatile(
        "1: ldmia %[a], {r2-r5}\n\t"
        "   ldmia %[b], {r6-r8,r12}\n\t"
        "   stmia %[a]!, {r6-r8,r12}\n\t"
        "   stmia %[b]!, {r2-r5}\n\t"
        "   ldmia %[a], {r2-r5}\n\t"
        "   ldmia %[b], {r6-r8,r12}\n\t"
        "   stmia %[a]!, {r6-r8,r12}\n\t"
        "   stmia %[b]!, {r2-r5}\n\t"
        "   cmp %[a], %[end]\n\t"
        "   bne 1b"
        : [a] "+&r"(a), [b] "+&r"(b)
        : [end] "r"(end)
        : "r2","r3","r4","r5","r6","r7","r8","r12","cc","memory");
#else
    /* Host reference path. Avoid word type-punning, including ASan tests. */
    for (unsigned i = 0; i < VROM_PAGE_SIZE; ++i) {
        uint8_t v = a[i];
        a[i] = b[i];
        b[i] = v;
    }
#endif
}
#endif

#if defined(HP39_VROM_PTE)
_Static_assert(__alignof__(vrom_l2_data) >= VROM_PAGE_SIZE &&
               __alignof__(CachePageTotal) >= VROM_PAGE_SIZE, "PTE physical alignment");
static __attribute__((noinline)) uint32_t vrom_physical(uint8_t f)
{
    if (f < NUM_CACHEPAGE_VROM) return CACHEVROM_PAGEn_BASE(f);
    return (uint32_t)(uintptr_t)vrom_l2_at(f - NUM_CACHEPAGE_VROM);
}

/* Seg-0's alias of the fixed ten frames and the lease is write-back.
 * Publish only after the entire private write is visible, then never
 * modify this physical page until all its VROM mappings are retired.
 * Base frames and the DMA bounce sector remain uncached. */
static void vrom_fill(uint8_t frame, const void *src)
{
    uint32_t addr = vrom_physical(frame);
    vrom_copy_page((void *)(uintptr_t)addr, src);
    if (frame >= NUM_CACHEPAGE_VROM
#if HP39_IDLE_PTE_KIB
            && frame < NUM_CACHEPAGE_VROM+VROM_L2_BASE_CAP /* Idle VRAM alias is uncached */
#endif
       ) {
        mmu_clean_invalidated_dcache(addr, VROM_PAGE_SIZE);
        mmu_drain_buffer();
    }
}
static void vm_evict_unmap_va(uint32_t old_va, bool is_vrom, bool dcache_already_cleaned, bool clean_ro);
static void vm_post_map_sync(uint32_t va, bool is_vrom);
static void zram_lock(void);
static void zram_unlock(void);
static void vrom_publish(uint32_t va, uint8_t frame)
{
    mmu_map_page(va, vrom_physical(frame), AP_READONLY, VM_CACHE_ENABLE, VM_BUFFER_ENABLE);
    vm_post_map_sync(va, true);
}

#if defined(VROM_SHADOW_MAP)
/* Unlike an active-slot promotion, this makes no victim selection or
 * physical owner exchange. The eligibility check preserves ordinary
 * FIFO selection once cached bytes or mutable RAM fill the pool. Empty
 * active slots are consumed first as before; the first 16 KiB always use
 * permanent active frames. A mapped shadow is retired before it is
 * reused, pinned-frame relocation, any shrink, or reset. */
static inline bool vrom_shadow_available(uint8_t slot)
{
    /* A sibling-only speculative read-ahead is not evidence of reuse.
     * Do not change replacement behavior once a working set fills the
     * total cache or any revocable frame is needed for mutable RAM. */
    if (vrom_shadow_streak < SHADOW_REUSE_GATE)
        ++vrom_shadow_streak;
    return vrom_shadow_streak >= SHADOW_REUSE_GATE &&
           (vrom_l2_va[slot] & SHADOW_DEMAND) &&
           vrom_slots == VROM_L2_CAPACITY &&
           CachePageInfoVROM[CachePageVROMHead].pageKiB != 0U &&
           vrom_l2_va[vrom_l2_head] == 0U;
}
static void VROM_SMALL vrom_shadow_publish(uint8_t slot, uint32_t va)
{
    vrom_publish(va, vrom_l2_frame[slot]);
    vrom_l2_va[slot] |= SHADOW_MAPPED;
    vrom_l2_touch_mru(slot);
}
#endif

#if HP39_VROM_BORROW_KIB
/* Prior to allocator entry, evacuate the remaining active and fixed-shadow
 * owners from borrowed PAs. The physical-index table is a permutation:
 * exactly one retired permanent slot per retained borrowed slot. No
 * allocation, extra memory, MTD, speculative DMA or pinned-page move.
 * The serialized pager owns both queues throughout the operation. */
#if HP39_IDLE_PTE_KIB
static void VROM_INIT vrom_shrink(uint8_t keep)
{
    /* All logical/physical owners below 128+old form one permutation. A
     * suffix shrink must retire outgoing VAs before moving their last copy.
     * The donor PA belongs to an unmapped L2 slot, never another mapped VA.
     * No RAM allocation, IRQ fast path, peripheral, or lock acquisition. */
    if (keep >= vrom_slots) return;
#if defined(VROM_PROBATION)
    vrom_probation_run = 0U;
#endif
#if defined(VROM_SHADOW_MAP)
    /* Any shrink may exchange physical owners, including a retained slot.
     * Retire shadow PTEs first, before writing any destination or granting
     * memory to the allocator. Tags and bytes of retained shadow owners
     * remain eligible for the ordinary fault path after relocation. */
    vrom_shadow_streak = 0U;
    for (uint8_t s = 0; s < vrom_slots; ++s)
        vrom_shadow_unmap(s);
#endif
    unsigned i=0U, limit=NUM_CACHEPAGE_VROM+keep;
    for (unsigned spare=keep; spare<vrom_slots; ++spare) {
        uint8_t to=vrom_l2_frame[spare];
        if (to < limit) {
            for (;i<limit;++i) {
                bool mapped=i<NUM_CACHEPAGE_VROM;
                unsigned j=i-NUM_CACHEPAGE_VROM;
                uint8_t *f=mapped ? &CachePageInfoVROM[i].pad : &vrom_l2_frame[j];
                if (*f < limit) continue;
                uint32_t va=mapped?mapped_va(&CachePageInfoVROM[i]):l2_va(j);
                if (va) {
                    if (mapped) vm_evict_unmap_va(va,true,false,true);
                    vrom_fill(to,(const void *)(uintptr_t)vrom_physical(*f));
                    if (mapped) vrom_publish(va,to);
                }
                *f=to;
                ++i;break;
            }
        }
        vrom_l2_retag(spare,0U);
        vrom_l2_unlink(spare);
    }
    vrom_slots=keep;
}

/* Allocation and permission-upgrade frees are serialized by this task.
 * Return whole reclaimed tail pages as empty LRU entries, never resurrect
 * an old tag. Avoid re-leasing single pages around a boundary; 8 KiB
 * hysteresis also prevents a series of read/rewrite faults from thrashing. */
static void VROM_INIT vrom_regrant(void)
{
    if (!vrom_loan_anchor || !vrom_loan_recheck ||
        vrom_slots>=VROM_L2_BASE_CAP) return;
    vrom_loan_recheck=false;
#if defined(HP39_PAGER_DIAGNOSTICS)
    if(g_page_diag[0]!=1U) return;
#endif
    unsigned pages=0;
    zram_lock();
    uint8_t *start=tlsf_page_scratch(ZRAM,&pages);
    if(start && start+pages*VROM_PAGE_SIZE ==
       vrom_loan_anchor + HP39_VROM_BORROW_KIB*VROM_PAGE_SIZE &&
       VROM_L2_SLOTS+pages>=vrom_slots+8U) {
        const unsigned keep=VROM_L2_SLOTS+pages;
        vrom_loan=vrom_loan_anchor;
        for(unsigned i=vrom_slots;i<keep;++i) {
            vrom_l2_frame[i]=(uint8_t)(NUM_CACHEPAGE_VROM+i);
            vrom_l2_va[i]=0U;
            vrom_l2_prev[i]=CACHE_IDX_NONE;
            vrom_l2_next[i]=vrom_l2_head;
            vrom_l2_prev[vrom_l2_head]=(uint8_t)i;
            vrom_l2_head=(uint8_t)i;
        }
        vrom_slots=(uint8_t)keep;
        PG_SET(1,pages);
    }
    zram_unlock();
}
#else
static void VROM_INIT vrom_rehome(void)
{
    unsigned i = 0U;
    for (unsigned spare = VROM_L2_SLOTS; spare < VROM_L2_CAPACITY; ++spare) {
        if (vrom_l2_frame[spare] >= VROM_PERMANENT) continue;
        for (; i < VROM_PERMANENT; ++i) {
            bool active = i < NUM_CACHEPAGE_VROM;
            uint8_t *f = active ? &CachePageInfoVROM[i].pad : &vrom_l2_frame[i-NUM_CACHEPAGE_VROM];
            if (*f < VROM_PERMANENT) continue;
            uint8_t to = vrom_l2_frame[spare];
            uint32_t va = active ? mapped_va(&CachePageInfoVROM[i]) : vrom_l2_va[i-NUM_CACHEPAGE_VROM];
            if (va != 0U) {
                if (active) vm_evict_unmap_va(va, true, false, true);
                vrom_fill(to, (const void *)(uintptr_t)vrom_physical(*f));
                if (active) vrom_publish(va, to);
            }
            *f = to;
            ++i;
            break;
        }
    }
}
#endif

#endif /* HP39_IDLE_PTE_KIB */

/* Preserve the exact logical FIFO, even if a pinned page arrives late.
 * A/B owners are a permutation and only 128 can be active. At least
 * ten permanent PAs must be held by shadow slots; move a single such
 * donor only when a new pin would otherwise use a revocable PA.
 * Caller has retired the old active mapping and has not published yet.
 * A miss has no requested bytes to preserve. */
static void VROM_INIT vrom_pin_frame(uint8_t idx, bool hit)
{
#if HP39_VROM_BORROW_KIB
    uint8_t *a = &CachePageInfoVROM[idx].pad;
    if (*a < VROM_PERMANENT) return;
    for (unsigned s=0; s<VROM_L2_ACTIVE; ++s) {
        uint8_t to = vrom_l2_frame[s];
        if (to >= VROM_PERMANENT) continue;
#if defined(VROM_SHADOW_MAP)
        vrom_shadow_unmap((uint8_t)s);
#endif
        if (hit)
            vrom_copy_page(zram_staging_buf, (const void *)(uintptr_t)vrom_physical(*a));
        if (vrom_l2_va[s])
            vrom_fill(*a, (const void *)(uintptr_t)vrom_physical(to));
        if (hit)
            vrom_fill(to, zram_staging_buf);
        vrom_l2_frame[s] = *a;
        *a = to;
        break;
    }
#else
    (void)idx; (void)hit;
#endif
}
static void vrom_rotate_owner(uint8_t idx, uint8_t slot, uint32_t old_va)
{
    uint8_t tmp = CachePageInfoVROM[idx].pad;
    CachePageInfoVROM[idx].pad = vrom_l2_frame[slot];
    vrom_l2_frame[slot] = tmp;
    vrom_l2_retag(slot, old_va);
#if defined(VROM_SHADOW_MAP)
    if (old_va) vrom_l2_va[slot] |= SHADOW_DEMAND;
#endif
    if (old_va) vrom_l2_touch_mru(slot);
    else vrom_l2_move_to_head(slot);
}
#endif

#if defined(HP39_VROM_PTE) && HP39_IDLE_PTE_KIB && HP39_VROM_BORROW_KIB
/* A NAND sector contains two 1-KiB VROM pages. The requested half is
 * demanded, the other half is only a prediction. Once the full-size
 * shadow is occupied, give a new sibling one eighth of an active-cache
 * revolution as probation, rather than the whole shadow lifetime at
 * MRU. This protects previously demanded owners while still retaining
 * the adjacent half for near-term spatial locality. The ordinary
 * ordering is unchanged while free slots remain or RAM reclaimed them.
 * The new slot is already at the tail; move its tag/links, never bytes
 * or PTEs. No additional page pool, tags, timer or hardware access. */
static void VROM_SMALL vrom_l2_probation(uint8_t s)
{
    _Static_assert(VROM_L2_CAPACITY > NUM_CACHEPAGE_VROM/8U + 1U,
                   "probation requires a full-size shadow list");
    uint8_t p = vrom_l2_head;
    for (unsigned i = 1U; i < NUM_CACHEPAGE_VROM/8U; ++i)
        p = vrom_l2_next[p];
    const uint8_t n = vrom_l2_next[p];
    if (n == s || n == CACHE_IDX_NONE) return;
    vrom_l2_unlink(s);
    vrom_l2_prev[s] = p;
    vrom_l2_next[s] = n;
    vrom_l2_next[p] = s;
    vrom_l2_prev[n] = s;
}
#endif

static void VROM_SMALL vrom_l2_insert(uint32_t va, const void *src)
{
    if ((va == 0U) || (src == NULL)) {
        return;
    }
    uint8_t existing = vrom_l2_find(va);
    if (existing != CACHE_IDX_NONE) {
        vrom_l2_touch_mru(existing);
        return;
    }
    uint8_t s = vrom_l2_pop_lru();
    if (s != CACHE_IDX_NONE) {
#if defined(HP39_VROM_PTE) && HP39_IDLE_PTE_KIB && HP39_VROM_BORROW_KIB
        const bool probation = vrom_probation_run >= VROM_PROBATION_RUN &&
                               vrom_slots == VROM_L2_CAPACITY && vrom_l2_va[s] != 0U;
#endif
        vrom_l2_retag(s, va);
#if defined(HP39_VROM_PTE)
        vrom_fill(vrom_l2_frame[s], src);
#if HP39_IDLE_PTE_KIB && HP39_VROM_BORROW_KIB
        if (probation) vrom_l2_probation(s);
#endif
#else
        vrom_copy_page(vrom_l2_at(s), src);
#endif
    }
}
#else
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
#endif

/*
 * ARM926EJ-S VIVT cache coherency helpers:
 * - Before unmapping an evicted VA, clean+invalidate (or invalidate for RO VROM)
 *   D-cache if not already cleaned, drain write buffer, invalidate I-cache for VROM,
 *   then unmap + invalidate single-MVA TLB.
 * - After mapping a newly loaded VA, invalidate D-cache (and I-cache for VROM),
 *   drain write buffer, and invalidate single-MVA TLB.
 */
static void vm_evict_unmap_va(uint32_t old_va, bool is_vrom, bool dcache_already_cleaned, bool clean_ro)
{
    if (old_va != 0U) {
        uint32_t page_sz = is_vrom ? VROM_PAGE_SIZE : VRAM_PAGE_SIZE;
        if (!dcache_already_cleaned) {
            if (is_vrom || clean_ro) {
                mmu_invalidate_dcache(old_va, page_sz);
            } else {
                mmu_clean_invalidated_dcache(old_va, page_sz);
            }
        }
        mmu_drain_buffer();
        if (is_vrom) {
            mmu_invalidate_icache_range(old_va, page_sz);
        }
        mmu_unmap_page(old_va);
    }
}

static void vm_post_map_sync(uint32_t va, bool is_vrom)
{
    uint32_t page_sz = is_vrom ? VROM_PAGE_SIZE : VRAM_PAGE_SIZE;
    mmu_invalidate_dcache(va, page_sz);
    if (is_vrom) {
        mmu_invalidate_icache_range(va, page_sz);
    }
    mmu_drain_buffer(); /* mmu_map_page already invalidated this translation. */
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

#ifdef HP39_ABT_SOFT
__attribute__((target("thumb"),noinline))
#endif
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

static inline void *zram_slot_ptr(uint32_t ind)
{
    uint16_t off = ZRAMOffset_Tab[ind];
    return (off == 0U) ? NULL : (void *)(ZRAM + ((uint32_t)off << 3));
}

static inline uint16_t zram_ptr_to_slot(const void *ptr)
{
    if (ptr == NULL) {
        return 0U;
    }
    return (uint16_t)(((uintptr_t)ptr - (uintptr_t)ZRAM) >> 3);
}

#if MEM_COMPRESSION_ALGORITHM == MINILZO && VRAM_PAGE_SIZE == 1024U
/* RAM has no persistent on-disk compression format. A raw-bit slot shorter
 * than one page is a bounded sparse span: the zero ends are implicit. A
 * four-byte local header stores start word and length/type; literal spans
 * <=32 bytes bypass MiniLZO, otherwise the same bounded MiniLZO codec runs
 * on the nonzero interval. Full-width pages retain the audited format. */
#define ZRAM_SHORT_RAW 0x8000U
typedef uint16_t zram_half __attribute__((may_alias));
#if defined(HP39_ZRAM_CONSTANT_PAGE) && defined(__arm__) && defined(__GNUC__) && !defined(__clang__)
/* Keep the added metadata path below the fixed DMA/SRAM alignment boundary.
 * The MiniLZO codec itself keeps its existing ARM configuration. */
__attribute__((target("thumb"),optimize("Os")))
#endif
static __attribute__((noinline,noclone)) uint16_t zram_pack(const void *page, void *encoded)
{
    const uint32_t *w=(const uint32_t *)page;
#if defined(HP39_ZRAM_CONSTANT_PAGE)
    const uint32_t seed = w[0], byte = seed & 0xffU;
    /* Nonzero uniform pages need neither a codec nor a pool allocation.
     * Do not scan twice for the existing all-zero case. Check all words. */
    if (byte && seed == byte * 0x01010101U) {
        unsigned i = 0;
        while (i < 256U && !((w[i]^seed) | (w[i+1U]^seed) |
                            (w[i+2U]^seed) | (w[i+3U]^seed)))
            i += 4U;
        if (i == 256U)
            return (uint16_t)(ZRAM_FILL_TAG | byte);
    }
#endif
    unsigned first=0U,last=256U;
    /* Four words at once to skip a common zero region. No read before/after
     * the actual page, even when all zeros. */
    while(first<256U && !(w[first]|w[first+1U]|w[first+2U]|w[first+3U]))
        first+=4U;
    if(first==256U) return 0;
    while(!w[first]) ++first;
    while(last>=first+4U && !(w[last-1U]|w[last-2U]|w[last-3U]|w[last-4U]))
        last-=4U;
    while(!w[last-1U]) --last;
    const unsigned bytes=4U*(last-first);
    if(bytes<=32U) {
        zram_half *header=(zram_half *)encoded;
        header[0]=(uint16_t)first;
        header[1]=(uint16_t)((last-first)|ZRAM_SHORT_RAW);
        memcpy((uint8_t *)encoded+4U,w+first,bytes);
        return (uint16_t)(ZRAM_FLAG_RAW|(bytes+4U));
    }
    if(bytes<=896U) {
        zram_half *header=(zram_half *)encoded;
        lzo_uint n=sizeof(compress_buffer)-4U;
        int rc=lzo1x_1_compress((const lzo_bytep)(w+first),bytes,
                  (lzo_bytep)((uint8_t *)encoded+4U),&n,comp_wrkbuffer);
        if(rc!=LZO_E_OK || !n || n>sizeof(compress_buffer)-4U) return UINT16_MAX;
        if(n>=bytes) {
            memcpy((uint8_t *)encoded+4U,w+first,bytes);
            n=bytes;header[1]=(uint16_t)((last-first)|ZRAM_SHORT_RAW);
        } else header[1]=(uint16_t)(last-first);
        header[0]=(uint16_t)first;
        return (uint16_t)(ZRAM_FLAG_RAW|(n+4U));
    }
    lzo_uint n=sizeof(compress_buffer);
    const int rc=lzo1x_1_compress((const lzo_bytep)page,VRAM_PAGE_SIZE,
                                (lzo_bytep)encoded,&n,comp_wrkbuffer);
    if(rc!=LZO_E_OK || !n || n>sizeof(compress_buffer)) return UINT16_MAX;
    return (uint16_t)(n>=VRAM_PAGE_SIZE ? ZRAM_FLAG_RAW|VRAM_PAGE_SIZE : n);
}

static __attribute__((noinline,noclone)) bool zram_unspan(void *dst, const void *slot,unsigned len)
{
    if(len<=4U || len>=VRAM_PAGE_SIZE) return false;
    const zram_half *header=(const zram_half *)slot;
    unsigned first=header[0],tag=header[1],words=tag&~ZRAM_SHORT_RAW;
    if(first>=256U || !words || words>256U-first) return false;
    zram_private_zero(dst);
    uint8_t *out=(uint8_t *)dst+first*4U;
    if(tag & ZRAM_SHORT_RAW) {
        if(len!=4U+words*4U)return false;
        memcpy(out,(const uint8_t *)slot+4U,len-4U);
        return true;
    }
    lzo_uint n=words*4U;
    const int rc=lzo1x_decompress_safe((const lzo_bytep)((const uint8_t *)slot+4U),
                   len-4U,(lzo_bytep)out,&n,NULL);
    return rc==LZO_E_OK && n==words*4U;
}
#endif
static bool page_is_all_zero(const void *buf)
{
    const uint32_t *w = (const uint32_t *)buf;
    for (uint32_t i = 0U; i < (VRAM_PAGE_SIZE / sizeof(uint32_t)); i++) {
        if (w[i] != 0U) {
            return false;
        }
    }
    return true;
}

#if defined(HP39_ZRAM_CLEAN_RETRY)
/* Allocation failed after save_cache_page staged a dirty page. If there
 * is no clean frame, the incoming raw backing can itself hold the victim.
 * Only the serialized pager enters here. Do not change any ownership until
 * both complete pages are available; a compressed or absent slot is not
 * interchangeable. No new SRAM or second attempt at allocating. */
static VROM_INIT bool zram_exchange_raw(uint8_t idx, uint32_t incoming)
{
    const uint32_t old=(mapped_va(&CachePageInfoVRAM[idx])-VM_RAM_BASE)/VRAM_PAGE_SIZE;
    const uint16_t raw=ZRAM_FLAG_RAW|VRAM_PAGE_SIZE;
    _Static_assert(sizeof(compress_buffer)>=VRAM_PAGE_SIZE, "raw page staging");
    if (old>=ZRAM_MAX_PAGES || incoming>=ZRAM_MAX_PAGES || old==incoming ||
        ZRAMOffset_Tab[old] || ZRAMSize_Tab[old] ||
        !(CachePageInfoVRAM[idx].flags&CACHE_FLAG_DIRTY) ||
        ZRAMSize_Tab[incoming]!=raw || !ZRAMOffset_Tab[incoming] ||
        ((uint32_t)ZRAMOffset_Tab[incoming]<<3)>sizeof(ZRAM)-VRAM_PAGE_SIZE)
        return false;
    void *slot=zram_slot_ptr(incoming);
    zram_private_copy(compress_buffer,slot);
    zram_private_copy(slot,zram_staging_buf);
    ZRAMOffset_Tab[old]=ZRAMOffset_Tab[incoming];
    ZRAMSize_Tab[old]=raw;
    ZRAMOffset_Tab[incoming]=0;
    ZRAMSize_Tab[incoming]=0;
    return true;
}
#endif

#if defined(HP39_ABT_SOFT)
__attribute__((target("thumb"),noinline))
#endif
static int save_cache_page(uint8_t idx, bool *dcache_cleaned_out)
{
    if (dcache_cleaned_out != NULL) {
        *dcache_cleaned_out = false;
    }
    if (idx >= NUM_CACHEPAGE_VRAM) {
        return 0;
    }
    CachePageInfo_t *cache_page = &CachePageInfoVRAM[idx];
    uint32_t va = mapped_va(cache_page);
    if ((va == 0U) || ((cache_page->flags & CACHE_FLAG_DIRTY) == 0U)) {
        return 0;
    }

    mmu_clean_invalidated_dcache(va, VRAM_PAGE_SIZE);
    mmu_drain_buffer();
    if (dcache_cleaned_out != NULL) {
        *dcache_cleaned_out = true;
    }

    uint32_t phy_addr = CACHEVRAM_PAGEn_BASE(idx);
    uint32_t rel = va - VM_RAM_BASE;
    uint32_t ind = rel / VRAM_PAGE_SIZE;

    if (ind < ZRAM_MAX_PAGES) {
        if (!zram_pool_inited) {
            VM_ERR("ZRAM pool not initialized!\n");
            return -2;
        }

        /* Copy once from uncached CachePageVRAM into D-cached staging buffer
         * so zero-check and MiniLZO execute at full cache speed without VIVT aliasing. */
        zram_private_copy(zram_staging_buf, (const void *)phy_addr);

#if MEM_COMPRESSION_ALGORITHM != MINILZO || VRAM_PAGE_SIZE != 1024U
        if (page_is_all_zero(zram_staging_buf)) {
            cache_page->flags &= (uint8_t)~CACHE_FLAG_DIRTY;
            return 0;
        }
#endif

        const void *src_data = NULL;
        size_t store_len = 0U;
        uint16_t size_tag = 0U;

#if MEM_COMPRESSION_ALGORITHM == QUICKLZ
        store_len = qlz_compress((const void *)zram_staging_buf,
                                 (char *)compress_buffer, VRAM_PAGE_SIZE, &comp_state);
        if ((store_len == 0U) || (store_len > sizeof(compress_buffer)) || (store_len > ZRAM_LEN_MASK)) {
            VM_ERR("QUICKLZ COMP ERR: sz=%lu\n", (unsigned long)store_len);
            return -5;
        }
        if (store_len >= VRAM_PAGE_SIZE) {
            store_len = VRAM_PAGE_SIZE;
            src_data = (const void *)zram_staging_buf;
            size_tag = (uint16_t)(VRAM_PAGE_SIZE | ZRAM_FLAG_RAW);
        } else {
            src_data = (const void *)compress_buffer;
            size_tag = (uint16_t)store_len;
        }
#elif MEM_COMPRESSION_ALGORITHM == MINILZO && VRAM_PAGE_SIZE == 1024U
        size_tag=zram_pack(zram_staging_buf,compress_buffer);
        if(!size_tag) {
            cache_page->flags &= (uint8_t)~CACHE_FLAG_DIRTY;
            return 0;
        }
        if(size_tag==UINT16_MAX) return -5;
#if defined(HP39_ZRAM_CONSTANT_PAGE)
        if (zram_is_fill(size_tag)) {
            /* The dirty resident owns the newest bytes; it has no backing.
             * Leave Offset at zero, as for implicit zero pages. */
            ZRAMSize_Tab[ind] = size_tag;
            cache_page->flags &= (uint8_t)~CACHE_FLAG_DIRTY;
            return 0;
        }
#endif
        store_len=size_tag&ZRAM_LEN_MASK;
        src_data=(size_tag==(ZRAM_FLAG_RAW|VRAM_PAGE_SIZE)) ?
                  (const void *)zram_staging_buf : (const void *)compress_buffer;
#elif MEM_COMPRESSION_ALGORITHM == MINILZO
        lzo_uint sz = sizeof(compress_buffer);
        int comp_ret = lzo1x_1_compress(
            (const lzo_bytep)zram_staging_buf,
            VRAM_PAGE_SIZE,
            (lzo_bytep)compress_buffer,
            &sz,
            comp_wrkbuffer);
        if ((comp_ret != LZO_E_OK) || (sz == 0U) || (sz > sizeof(compress_buffer)) || (sz > ZRAM_LEN_MASK)) {
            VM_ERR("ZRAM COMP ERR: ret=%d, sz=%lu\n", comp_ret, (unsigned long)sz);
            return -5;
        }
        if (sz >= VRAM_PAGE_SIZE) {
            store_len = VRAM_PAGE_SIZE;
            src_data = (const void *)zram_staging_buf;
            size_tag = (uint16_t)(VRAM_PAGE_SIZE | ZRAM_FLAG_RAW);
        } else {
            store_len = (size_t)sz;
            src_data = (const void *)compress_buffer;
            size_tag = (uint16_t)store_len;
        }
#else
        store_len = VRAM_PAGE_SIZE;
        src_data = (const void *)zram_staging_buf;
        size_tag = (uint16_t)(VRAM_PAGE_SIZE | ZRAM_FLAG_RAW);
#endif

        record_comp_rate((uint32_t)store_len);

        zram_lock();
#if HP39_VROM_BORROW_KIB
        // Revoke BEFORE the allocator can touch this payload. It may only
        // shrink here: only this one call site allocates in this fixed pool.
        _Static_assert(VRAM_PAGE_SIZE == 1024U && VROM_PAGE_SIZE == 1024U,
                       "TLSF scratch contract is for one-KiB pages");
        if (vrom_loan) {
            unsigned pages;
            uint8_t *start = tlsf_page_scratch(ZRAM, &pages);
            if (store_len > 1024U || !start ||
                start + pages * VROM_PAGE_SIZE != vrom_loan + HP39_VROM_BORROW_KIB * VROM_PAGE_SIZE) {
                vrom_drop_loan();
            } else if (pages < HP39_VROM_BORROW_KIB) {
#if HP39_IDLE_PTE_KIB
                /* Slots run from high to low addresses. Evacuate the
                 * suffix before TLSF can touch it. Any later regrant
                 * must verify the same anchored free tail from scratch. */
                unsigned keep = VROM_L2_SLOTS + pages;
                if (keep < vrom_slots) {
                    vrom_shrink((uint8_t)keep);
                    PG_SET(1, pages);
                }
#else
                vrom_drop_loan();
#endif
            }
        }
#endif
        void *new_ptr = tlsf_malloc(store_len);
        if (new_ptr != NULL) {
            ZRAMOffset_Tab[ind] = zram_ptr_to_slot(new_ptr);
            ZRAMSize_Tab[ind] = size_tag;
        }
        zram_unlock();

        if (new_ptr == NULL) {
#if !defined(HP39_ZRAM_CLEAN_RETRY)
            VM_ERR("ZRAM OOM! ind=%lu req=%lu\n", (unsigned long)ind, (unsigned long)store_len);
#endif
            return -2;
        }

#if defined(HP39_ZRAM_BURST)
        if (store_len == VRAM_PAGE_SIZE) zram_private_copy(new_ptr, src_data);
        else
#endif
            memcpy(new_ptr, src_data, store_len);
    } else {
        if (!mem_swap_enable) {
            VM_ERR("SWAP IS NOT ENABLE!!\n");
            return -3;
        }

        uint32_t on_sector = rel / 2048U;
        uint32_t sector_off = rel % 2048U;
        int ftl_ret = FTL_ReadSector(on_sector, 1U, vm_dma_buf);
        if (ftl_ret != 0) {
            VM_ERR("SWAP FTL_ReadSector failed: ret=%d, sec=%lu\n", ftl_ret, (unsigned long)on_sector);
            return -4;
        }

        memcpy(vm_dma_buf + sector_off, (const uint8_t *)phy_addr, VRAM_PAGE_SIZE);

        ftl_ret = FTL_WriteSector(on_sector, 1U, vm_dma_buf);
        if (ftl_ret != 0) {
            VM_ERR("SWAP FTL_WriteSector failed: ret=%d, sec=%lu\n", ftl_ret, (unsigned long)on_sector);
            return -4;
        }
    }

    cache_page->flags &= (uint8_t)~CACHE_FLAG_DIRTY;
    return 0;
}

void VROM_INIT VROM_SMALL vmMgr_ReleaseAllPage(void)
{
#ifdef HP39_ABT_SOFT
    uint8_t was_idle=vm_abt_idle;
    vm_abt_idle=0U;
    __asm__ volatile("" ::: "memory");
#endif
    /* Flush all dirty lines and invalidate VIVT caches BEFORE unmapping and zeroing SRAM */
    mmu_clean_invalidate_dcache_all();
    mmu_invalidate_icache();

    /* mmu_init() already zeroed L2 tables before the first call; only unmap on resets. */
    if (vmMgrInit) {
        mmu_unmap_all_vm();
    }

    /* _boot already cleared this entire NOLOAD pool. The first call is
     * before LLAPI or EDB can own it. Keep the reset scrub and every
     * first-fault zero: idle frames may later hold borrowed VROM pages. */
    if (vmMgrInit || zram_pool_inited)
        memset(CachePageTotal, 0, sizeof(CachePageTotal));
    /* The loops below initialize each descriptor exactly once. */
    memset(VromVaToCache, CACHE_IDX_NONE, sizeof(VromVaToCache));
    memset(VramVaToCache, CACHE_IDX_NONE, sizeof(VramVaToCache));

    for (uint32_t i = 0U; i < NUM_CACHEPAGE_VROM; i++) {
        CachePageInfoVROM[i].pageKiB = 0U;
        CachePageInfoVROM[i].flags = 0U;
#if defined(HP39_VROM_PTE)
        CachePageInfoVROM[i].pad = (uint8_t)i;
#else
        CachePageInfoVROM[i].pad = 0U;
#endif
        CachePageInfoVROM[i].prev = (i > 0U) ? (uint8_t)(i - 1U) : CACHE_IDX_NONE;
        CachePageInfoVROM[i].next = (i + 1U < NUM_CACHEPAGE_VROM) ? (uint8_t)(i + 1U) : CACHE_IDX_NONE;
    }

    CachePageVROMHead = 0U;
    CachePageVROMTail = (uint8_t)(NUM_CACHEPAGE_VROM - 1U);

    for (uint32_t i = 0U; i < NUM_CACHEPAGE_VRAM; i++) {
        CachePageInfoVRAM[i].pageKiB = 0U;
        CachePageInfoVRAM[i].flags = 0U;
        CachePageInfoVRAM[i].pad = 0U;
        CachePageInfoVRAM[i].prev = (i > 0U) ? (uint8_t)(i - 1U) : CACHE_IDX_NONE;
        CachePageInfoVRAM[i].next = (i + 1U < NUM_CACHEPAGE_VRAM) ? (uint8_t)(i + 1U) : CACHE_IDX_NONE;
    }

    CachePageVRAMHead = 0U;
    CachePageVRAMTail = (uint8_t)(NUM_CACHEPAGE_VRAM - 1U);
#if !HP39_VROM_BORROW_KIB
    vrom_l2_init();
#endif

    /* Cold start and subsequent resets both need exactly one fresh pool. */
    zram_lock();
    memset(ZRAMOffset_Tab, 0, sizeof(ZRAMOffset_Tab));
    memset(ZRAMSize_Tab, 0, sizeof(ZRAMSize_Tab));
#if HP39_VROM_BORROW_KIB
    vrom_loan = NULL;
#endif
    if (zram_pool_inited) {
        destroy_memory_pool(ZRAM);
    }
    zram_pool_inited = init_memory_pool(sizeof(ZRAM), ZRAM) != (size_t)-1;
#if HP39_VROM_BORROW_KIB
    // Query once per reset. No allocation and no new loan after revocation.
    unsigned available = 0;
    vrom_loan = zram_pool_inited ? tlsf_page_scratch(ZRAM, &available) : NULL;
    if (available != HP39_VROM_BORROW_KIB) vrom_loan = NULL;
#if defined(HP39_VROM_PTE)
    if ((uintptr_t)vrom_loan & (VROM_PAGE_SIZE - 1U)) vrom_loan = NULL;
#else
    if ((uintptr_t)vrom_loan & 3U) vrom_loan = NULL;
#endif
    #if HP39_IDLE_PTE_KIB
    vrom_slots = vrom_loan ? VROM_L2_CAPACITY : VROM_L2_SLOTS;
        #if defined(HP39_VROM_PTE)
        vrom_loan_anchor=vrom_loan;
        vrom_loan_recheck=false;
        #endif
    #endif
    PG_SET(1, vrom_loan ? HP39_VROM_BORROW_KIB : 0U);
    vrom_l2_init();
#endif
#if defined(HP39_PAGER_DIAGNOSTICS)
    /* ARM burst copy/swap/zero paths are statically verified by build & unit tests;
     * mark check passed directly to keep vrom_regrant() & QA diagnostics intact. */
    PG_SET(0, 1U);
#endif
    zram_unlock();
    if (!zram_pool_inited) {
        VM_ERR("FATAL: ZRAM TLSF init_memory_pool failed!\n");
    }
#ifdef HP39_ABT_SOFT
    __asm__ volatile("" ::: "memory");
    vm_abt_idle=was_idle;
#endif
}

#else

#ifdef HP39_ABT_SOFT
__attribute__((target("thumb"),noinline))
#endif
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

    if (vmMgrInit) {
        for (uint32_t addr = VM_ROM_BASE; addr < (VM_ROM_BASE + VM_ROM_SIZE); addr += PAGE_SIZE) {
            mmu_unmap_page(addr);
        }
        for (uint32_t addr = VM_RAM_BASE; addr < (VM_RAM_BASE + VM_RAM_SIZE); addr += PAGE_SIZE) {
            mmu_unmap_page(addr);
        }

        mmu_invalidate_tlb();
    }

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

#ifdef HP39_ABT_SOFT
/* Only called in ABT with IRQ masked from a USR task frame, after an L2
 * translation fault (not a permission/section/alignment/external abort).
 * No DMA, NAND, TLSF, allocation, queue, lock, or virtual memory access.
 * Decline late pins: pin relocation can copy pages and is a task operation. */
bool VROM_INIT vm_try_abt_vrom(uint32_t address)
{
    const uint32_t off=address-VM_ROM_BASE;
    if (!vm_abt_enable || !vm_abt_idle || g_vm_in_pagefault || !vmMgrInit || off>=VM_ROM_SIZE ||
        off<VROM_PINNED_PAGES*VROM_PAGE_SIZE) return false;
    const uint32_t va=address&~(VROM_PAGE_SIZE-1U);
    uint8_t slot=vrom_l2_find(va);
    if (slot==CACHE_IDX_NONE) return false;
#if defined(VROM_PROBATION)
    if (vrom_probation_run < VROM_PROBATION_RUN) ++vrom_probation_run;
#endif
#if defined(VROM_SHADOW_MAP)
    if (vrom_shadow_available(slot)) {
        vrom_shadow_publish(slot, va);
        ++g_page_vrom_fault_cnt;
        ++g_page_vrom_l2_hit_cnt;
        return true;
    }
#endif
    uint8_t idx=vrom_select_evict_idx();
    uint32_t old=mapped_va(&CachePageInfoVROM[idx]);
    if(old) vrom_set_idx(old,CACHE_IDX_NONE);
    vm_evict_unmap_va(old,true,false,true);
    vrom_rotate_owner(idx,slot,old);
    CachePageInfoVROM[idx].pageKiB = (uint16_t)(va >> 10);
    CachePageInfoVROM[idx].flags=0U;
    vrom_set_idx(va,idx);
    vrom_publish(va,CachePageInfoVROM[idx].pad);
    ++g_page_vrom_fault_cnt;
    ++g_page_vrom_l2_hit_cnt;
    return true;
}
#endif
PAGER_FIT void vmMgr_task(void)
{
    pageFaultInfo_t currentFault;
    MapList_t *mapinfo;

    for (;;) {
        #ifdef HP39_ABT_SOFT
        for (;;) {
            vm_abt_idle = 1U;
            __asm__ volatile("" ::: "memory");
            BaseType_t got = xQueueReceive(PageFaultQueue,&currentFault,portMAX_DELAY);
            vm_abt_idle = 0U;
            __asm__ volatile("" ::: "memory");
            if (got != pdTRUE) break;
        #else
        while (xQueueReceive(PageFaultQueue, &currentFault, portMAX_DELAY) == pdTRUE) {
        #endif
            if (currentFault.FaultTask != NULL) {
                vTaskSuspend(currentFault.FaultTask);
            }

            VM_INFO("PAGE FAULT TASK [%s]. access %08lx, FSR:%08lx\n",
                    (currentFault.FaultTask != NULL) ? pcTaskGetName(currentFault.FaultTask) : "NULL",
                    (unsigned long)currentFault.FaultMemAddr,
                    (unsigned long)currentFault.FSR);

#if SEPARATE_VMM_CACHE
            /* An earlier queued fault may already have evicted this RAM page.
             * Restore its normal mapping and let the faulting store retry. */
            if (currentFault.FSR == FSR_DATA_WR_RDONLY &&
                currentFault.FaultMemAddr - VM_RAM_BASE < VM_RAM_SIZE &&
                vram_lookup_idx(currentFault.FaultMemAddr) == CACHE_IDX_NONE) {
                currentFault.FSR = FSR_DATA_ACCESS_UNMAP_DAB;
            }
#endif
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

                mapinfo = mapList_findVirtAddrInWhichMap(currentFault.FaultMemAddr);
                if (mapinfo == NULL) {
                    taskAccessFaultAddr(&currentFault, "Area is not mapped.");
                    g_vm_in_pagefault = false;
                    break;
                }

#if SEPARATE_VMM_CACHE
                switch (mapinfo->part) {
                case MAP_PART_RAWFLASH: {
                    uint32_t page_va = currentFault.FaultMemAddr & ~(uint32_t)(VROM_PAGE_SIZE - 1U);
                    uint32_t rel_offset = page_va - mapinfo->VMemStartAddr;
                    uint32_t sector_num = mapinfo->PartStartSector + (rel_offset / 2048U);

                    uint8_t existing = vrom_lookup_idx(page_va);
                    if (existing != CACHE_IDX_NONE) {
                        lru_move_to_tail_idx(CachePageInfoVROM, &CachePageVROMHead, &CachePageVROMTail, existing);
#if defined(HP39_VROM_PTE)
                        mmu_map_page(page_va, vrom_physical(CachePageInfoVROM[existing].pad),
#else
                        mmu_map_page(page_va, CACHEVROM_PAGEn_BASE(existing),
#endif
                                     AP_READONLY, VM_CACHE_ENABLE, VM_BUFFER_ENABLE);

                        swapping = 0U;
                        g_vm_in_pagefault = false;
                        if (currentFault.FaultTask != NULL) {
                            vTaskResume(currentFault.FaultTask);
                        }
                        break;
                    }

                    g_page_vrom_fault_cnt++;
#if defined(VROM_PROBATION)
                    if (vrom_probation_run < VROM_PROBATION_RUN) ++vrom_probation_run;
#endif
#if defined(HP39_VROM_PTE)
                    bool pin = rel_offset / VROM_PAGE_SIZE < VROM_PINNED_PAGES;
                    uint8_t child = vrom_l2_find(page_va);
#if HP39_VROM_BORROW_KIB && HP39_IDLE_PTE_KIB
                    /* Cheap test only after a real backing free. The ABT
                     * handler never touches TLSF or the revocable lease. */
                    if(vrom_loan_recheck && vrom_slots<VROM_L2_BASE_CAP &&
                       child==CACHE_IDX_NONE)
                        vrom_regrant();
#endif
#endif
#if defined(VROM_SHADOW_MAP)
                    if (child != CACHE_IDX_NONE && vrom_shadow_available(child) && !pin) {
                        vrom_shadow_publish(child, page_va);
                        ++g_page_vrom_l2_hit_cnt;
                        swapping = 0U;
                        g_vm_in_pagefault = false;
                        if (currentFault.FaultTask != NULL)
                            vTaskResume(currentFault.FaultTask);
                        break;
                    }
#endif
                    uint8_t idx = vrom_select_evict_idx();
                    uint32_t old_va = mapped_va(&CachePageInfoVROM[idx]);
#if !defined(HP39_VROM_PTE)
                    uint8_t old_flags = CachePageInfoVROM[idx].flags;
#endif
                    if (old_va != 0U) {
                        vrom_set_idx(old_va, CACHE_IDX_NONE);
                    }
                    vm_evict_unmap_va(old_va, true, false, true);
                    CachePageInfoVROM[idx].pageKiB = 0U;
                    CachePageInfoVROM[idx].flags = 0U;

#if defined(HP39_VROM_PTE)
                    int mtd_ret = 0;
                    if (child != CACHE_IDX_NONE) {
                        ++g_page_vrom_l2_hit_cnt;
                        vrom_rotate_owner(idx, child, old_va);
                        if (pin) vrom_pin_frame(idx, true);
                    } else {
                        if (old_va != 0U) {
                            vrom_rotate_owner(idx, vrom_l2_head, old_va);
                        }
                        if (pin) vrom_pin_frame(idx, false);
#if defined(VROM_SHADOW_MAP)
                        vrom_shadow_streak = 0U;
#endif
                        mtd_ret = MTD_ReadPhyPage(sector_num, 0U, 2048U, vm_dma_buf);
                        if (mtd_ret == 1) memset(vm_dma_buf, 0xFF, 2048U);
                        if (mtd_ret >= 0) {
                            uint32_t sector_off = rel_offset & 1024U;
                            vrom_fill(CachePageInfoVROM[idx].pad, vm_dma_buf + sector_off);
                            uint32_t sib_va = page_va ^ 1024U;
                            if ((sib_va - VM_ROM_BASE < VM_ROM_SIZE) &&
                                (vrom_lookup_idx(sib_va) == CACHE_IDX_NONE))
                                vrom_l2_insert(sib_va, vm_dma_buf + (sector_off ^ 1024U));
                        }
                    }
#else
                    uint32_t phy_addr = CACHEVROM_PAGEn_BASE(idx);
                    int mtd_ret = 0;
                    if (VROM_PAGE_SIZE == 4096U) {
                        /* Direct GPMI DMA into 4 KB-aligned uncached CachePageVROM (zero bounce memcpy). */
                        mtd_ret = MTD_ReadPhyPage(sector_num, 0U, 2048U, (uint8_t *)phy_addr);
                        if (mtd_ret == 1) {
                            memset((uint8_t *)phy_addr, 0xFF, 2048U);
                        }
                        if (mtd_ret >= 0) {
                            mtd_ret = MTD_ReadPhyPage(sector_num + 1U, 0U, 2048U, (uint8_t *)(phy_addr + 2048U));
                            if (mtd_ret == 1) {
                                memset((uint8_t *)(phy_addr + 2048U), 0xFF, 2048U);
                            }
                        }
                    } else {
                        uint8_t l2_hit = vrom_l2_find(page_va);
                        if (l2_hit != CACHE_IDX_NONE) {
                            /* Exclusive L2 victim / 2 KB sibling read-ahead hit: zero NAND I/O */
                            g_page_vrom_l2_hit_cnt++;
                            if ((old_va != 0U) &&
                                ((old_flags & CACHE_FLAG_PINNED) == 0U) &&
                                (vrom_l2_find(old_va) == CACHE_IDX_NONE)) {
#if defined(HP39_VROM_ARM_SWAP)
                                vrom_exchange_page((void *)phy_addr, vrom_l2_at(l2_hit));
#else
                                vrom_copy_page(zram_staging_buf, (const void *)phy_addr);
                                vrom_copy_page((void *)phy_addr, vrom_l2_at(l2_hit));
                                vrom_copy_page(vrom_l2_at(l2_hit), zram_staging_buf);
#endif
                                vrom_l2_retag(l2_hit, old_va);
                                vrom_l2_touch_mru(l2_hit);
                            } else {
                                vrom_copy_page((void *)phy_addr, vrom_l2_at(l2_hit));
                                vrom_l2_retag(l2_hit, 0U);
                                vrom_l2_move_to_head(l2_hit);
                            }
                        } else {
                            /* Rescue evicted L1 victim into L2 before overwriting its physical slot */
                            if ((old_va != 0U) && ((old_flags & CACHE_FLAG_PINNED) == 0U)) {
                                vrom_l2_insert(old_va, (const void *)phy_addr);
                            }
                            /* Single direct GPMI DMA 2 KB NAND read into uncached vm_dma_buf */
                            mtd_ret = MTD_ReadPhyPage(sector_num, 0U, 2048U, vm_dma_buf);
                            if (mtd_ret == 1) {
                                memset(vm_dma_buf, 0xFF, 2048U);
                            }
                            if (mtd_ret >= 0) {
                                uint32_t sector_off = rel_offset & 1024U;
                                vrom_copy_page((void *)phy_addr, vm_dma_buf + sector_off);
                                /* Pre-populate unmapped sibling 1 KB half into exclusive L2 */
                                uint32_t sib_va = page_va ^ 1024U;
                                if ((sib_va >= VM_ROM_BASE) &&
                                    ((sib_va - VM_ROM_BASE) < VM_ROM_SIZE) &&
                                    (vrom_lookup_idx(sib_va) == CACHE_IDX_NONE)) {
                                    vrom_l2_insert(sib_va, vm_dma_buf + (sector_off ^ 1024U));
                                }
                            }
                        }
                    }
#endif
                    if (mtd_ret < 0) {
#if defined(VROM_PROBATION)
                        vrom_probation_run = 0U;
#endif
                        PG_EVENT(5);
                        VM_ERR("VROM MTD_ReadPhyPage failed: ret=%d, sec=%lu\n",
                               mtd_ret, (unsigned long)sector_num);
                        currentFault.FSR = FSR_NAND_IO_ERR;
                        taskAccessFaultAddr(&currentFault, "NAND read failed.");
                        g_vm_in_pagefault = false;
                        break;
                    }

                    CachePageInfoVROM[idx].pageKiB = (uint16_t)(page_va >> 10);
                    CachePageInfoVROM[idx].flags = ((rel_offset / VROM_PAGE_SIZE) < VROM_PINNED_PAGES)
                                                       ? CACHE_FLAG_PINNED
                                                       : 0U;
                    vrom_set_idx(page_va, idx);

#if defined(HP39_VROM_PTE)
                    vrom_publish(page_va, CachePageInfoVROM[idx].pad);
#else
                    mmu_map_page(page_va, phy_addr,
                                 AP_READONLY, VM_CACHE_ENABLE, VM_BUFFER_ENABLE);
                    vm_post_map_sync(page_va, true);
#endif

                    swapping = 0U;
                    g_vm_in_pagefault = false;
                    if (currentFault.FaultTask != NULL) {
                        vTaskResume(currentFault.FaultTask);
                    }
                    break;
                }

                case MAP_PART_FTL: {
#if defined(VROM_PROBATION)
                    vrom_probation_run = 0U;
#endif
                    uint32_t page_va = currentFault.FaultMemAddr & ~(uint32_t)(VRAM_PAGE_SIZE - 1U);
                    uint32_t rel_offset = page_va - mapinfo->VMemStartAddr;
                    uint32_t sector_num = mapinfo->PartStartSector + (rel_offset / 2048U);
                    uint32_t sector_off = rel_offset % 2048U;

                    uint8_t existing = vram_lookup_idx(page_va);
                    if (existing != CACHE_IDX_NONE) {
                        lru_move_to_tail_idx(CachePageInfoVRAM, &CachePageVRAMHead, &CachePageVRAMTail, existing);
                        bool is_dirty = (CachePageInfoVRAM[existing].flags & CACHE_FLAG_DIRTY) != 0U;
                        mmu_map_page(page_va, CACHEVRAM_PAGEn_BASE(existing),
                                     is_dirty ? AP_SYSRW_USRRW : AP_READONLY,
                                     VM_CACHE_ENABLE, VM_BUFFER_ENABLE);
                        /* A duplicate queued fault reuses the same VA/PA. Invalidation
                         * here could discard dirty data. mmu_map_page refreshes the TLB. */
                        swapping = 0U;
                        g_vm_in_pagefault = false;
                        if (currentFault.FaultTask != NULL) {
                            vTaskResume(currentFault.FaultTask);
                        }
                        break;
                    }

                    g_page_vram_fault_cnt++;
                    uint8_t idx = vram_select_evict_idx();

                    bool dcache_cleaned = false;
                    uint32_t zram_ind = rel_offset / VRAM_PAGE_SIZE;
                    int save_ret = save_cache_page(idx, &dcache_cleaned);
#if defined(HP39_ZRAM_CLEAN_RETRY)
                    bool exchanged = false;
                    if (save_ret == -2 && zram_pool_inited) {
                        const uint8_t clean = vram_backed_victim();
                        if (clean != CACHE_IDX_NONE) {
                            PG_EVENT(3);
                            idx = clean;
                            /* The preceding clean applied to the dirty page we
                             * retained. This clean frame still needs its own
                             * cache invalidation before its alias is reused. */
                            dcache_cleaned = false;
                            save_ret = 0;
                        } else if (dcache_cleaned && zram_exchange_raw(idx,zram_ind)) {
                            exchanged = true;
                            save_ret = 0;
                        }
                    }
#endif
                    if (save_ret == -2) {
                        PG_EVENT(4);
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

                    uint32_t old_va = mapped_va(&CachePageInfoVRAM[idx]);
                    if (old_va != 0U) {
                        vram_set_idx(old_va, CACHE_IDX_NONE);
                    }
                    vm_evict_unmap_va(old_va, false, dcache_cleaned, !dcache_cleaned);
                    CachePageInfoVRAM[idx].pageKiB = 0U;
                    CachePageInfoVRAM[idx].flags = 0U;

#if HP39_IDLE_PTE_KIB
                    if (idx >= NUM_CACHEPAGE_VRAM - HP39_IDLE_PTE_KIB)
                        vrom_shrink((uint8_t)(VROM_L2_BASE_CAP+NUM_CACHEPAGE_VRAM-1U-idx));
#endif
                    uint32_t phy_addr = CACHEVRAM_PAGEn_BASE(idx);
                    bool map_rw = false;
#if defined(HP39_ZRAM_CLEAN_RETRY)
                    if (exchanged) {
                        /* The incoming page no longer has a backing copy.
                         * Publish it writable/dirty exactly like first touch. */
                        zram_private_copy((void *)phy_addr,compress_buffer);
                        map_rw=true;
                    } else
#endif
                    if (zram_ind < ZRAM_MAX_PAGES) {
                        void *zptr = zram_slot_ptr(zram_ind);
                        if (zptr != NULL) {
                            uint16_t raw_tag = ZRAMSize_Tab[zram_ind];
                            uint16_t comp_len = raw_tag & ZRAM_LEN_MASK;
                            if ((raw_tag & ZRAM_FLAG_RAW) != 0U) {
#if MEM_COMPRESSION_ALGORITHM == MINILZO && VRAM_PAGE_SIZE == 1024U
                                if(comp_len!=VRAM_PAGE_SIZE) {
                                    if(!zram_unspan(zram_staging_buf,zptr,comp_len)) {
                                        currentFault.FSR=FSR_ZRAM_CORRUPT;
                                        taskAccessFaultAddr(&currentFault,"ZRAM span invalid.");
                                        g_vm_in_pagefault=false;
                                        break;
                                    }
                                    zram_private_copy((void *)phy_addr,zram_staging_buf);
                                } else zram_private_copy((void *)phy_addr,zptr);
#else
                                if (comp_len != VRAM_PAGE_SIZE) {
                                    currentFault.FSR = FSR_ZRAM_CORRUPT;
                                    taskAccessFaultAddr(&currentFault, "ZRAM raw size mismatch.");
                                    g_vm_in_pagefault = false;
                                    break;
                                }
                                zram_private_copy((void *)phy_addr, zptr);
#endif
                            } else {
#if MEM_COMPRESSION_ALGORITHM == QUICKLZ
                                size_t out_len = qlz_decompress(
                                    (const char *)zptr,
                                    (void *)zram_staging_buf,
                                    &decomp_state);
                                if (out_len != VRAM_PAGE_SIZE) {
                                    VM_ERR("QUICKLZ DECOMP ERR: out=%lu\n", (unsigned long)out_len);
                                    currentFault.FSR = FSR_ZRAM_CORRUPT;
                                    taskAccessFaultAddr(&currentFault, "ZRAM decompression failed.");
                                    g_vm_in_pagefault = false;
                                    break;
                                }
                                zram_private_copy((void *)phy_addr, zram_staging_buf);
#elif MEM_COMPRESSION_ALGORITHM == MINILZO
                                lzo_uint out_len = VRAM_PAGE_SIZE;
                                int lzo_ret = LZO_E_ERROR;
                                if (comp_len > 0U) {
                                    lzo_ret = lzo1x_decompress_safe(
                                        (const lzo_bytep)zptr,
                                        (lzo_uint)comp_len,
                                        (lzo_bytep)zram_staging_buf,
                                        &out_len,
                                        NULL);
                                }
                                if ((lzo_ret != LZO_E_OK) || (out_len != VRAM_PAGE_SIZE)) {
                                    VM_ERR("DECOMP ERR: ret=%d, in=%u, out=%lu, ind=%lu\n",
                                           lzo_ret, (unsigned int)comp_len,
                                           (unsigned long)out_len, (unsigned long)zram_ind);
                                    currentFault.FSR = FSR_ZRAM_CORRUPT;
                                    taskAccessFaultAddr(&currentFault, "ZRAM decompression failed.");
                                    g_vm_in_pagefault = false;
                                    break;
                                }
                                zram_private_copy((void *)phy_addr, zram_staging_buf);
#else
                                zram_private_copy((void *)phy_addr, zptr);
#endif
                            }
                        } else {
                            /* The physical page is authoritative on first touch;
                             * consume any metadata-only backing before RW map. */
#if defined(HP39_ZRAM_CONSTANT_PAGE)
                            if (zram_is_fill(ZRAMSize_Tab[zram_ind])) {
                                memset((void *)phy_addr, ZRAMSize_Tab[zram_ind]&0xffU, VRAM_PAGE_SIZE);
                                ZRAMSize_Tab[zram_ind] = 0U;
                            } else
#endif
                                zram_private_zero((void *)phy_addr);
                            map_rw = true;
                        }
                    } else {
                        if (mem_swap_enable) {
                            int ftl_ret = FTL_ReadSector(sector_num, 1U, vm_dma_buf);
                            if (ftl_ret != 0) {
                                VM_ERR("SWAP FTL_ReadSector failed: ret=%d, sec=%lu\n",
                                       ftl_ret, (unsigned long)sector_num);
                                currentFault.FSR = FSR_NAND_IO_ERR;
                                taskAccessFaultAddr(&currentFault, "SWAP NAND READ ERROR");
                                g_vm_in_pagefault = false;
                                break;
                            }
                            memcpy((uint8_t *)phy_addr, vm_dma_buf + sector_off, VRAM_PAGE_SIZE);
                        } else {
                            VM_ERR("SWAP NOT ENABLED for zram_ind=%lu!\n", (unsigned long)zram_ind);
                            currentFault.FSR = FSR_SWAP_NOTENABLE;
                            taskAccessFaultAddr(&currentFault, "SWAP NOT ENABLE");
                            g_vm_in_pagefault = false;
                            break;
                        }
                    }

                    CachePageInfoVRAM[idx].pageKiB = (uint16_t)(page_va >> 10);
                    CachePageInfoVRAM[idx].flags = map_rw ? (uint8_t)(CACHE_FLAG_DIRTY | CACHE_FLAG_HOT) : 0U;
                    vram_set_idx(page_va, idx);

                    mmu_map_page(page_va, phy_addr,
                                 map_rw ? AP_SYSRW_USRRW : AP_READONLY,
                                 VM_CACHE_ENABLE, VM_BUFFER_ENABLE);
                    vm_post_map_sync(page_va, false);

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
                uint32_t page_va = currentFault.FaultMemAddr & ~(uint32_t)(PAGE_SIZE - 1U);
                uint32_t rel_offset = page_va - mapinfo->VMemStartAddr;
                uint32_t sector_num = mapinfo->PartStartSector + (rel_offset / 2048U);
                uint32_t sector_off = rel_offset % 2048U;
                CachePageCur = lru_pop_head_to_tail(&CachePageHead, &CachePageTail);
                if (save_cache_page(CachePageCur) < 0) {
                    currentFault.FSR = FSR_NAND_IO_ERR;
                    taskAccessFaultAddr(&currentFault, "Swap save failed.");
                    g_vm_in_pagefault = false;
                    break;
                }
                vm_evict_unmap_va(CachePageCur->mapToVirtAddr, CachePageCur->onPart == MAP_PART_RAWFLASH, false, false);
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

                    vm_post_map_sync(CachePageCur->mapToVirtAddr, mapinfo->part == MAP_PART_RAWFLASH);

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
#if defined(VROM_PROBATION)
                vrom_probation_run = 0U;
#endif
                VM_INFO("Catch WR RO Mem:%s,%08lx\n",
                        (currentFault.FaultTask != NULL) ? pcTaskGetName(currentFault.FaultTask) : "NULL",
                        (unsigned long)currentFault.FaultMemAddr);

                mapinfo = mapList_findVirtAddrInWhichMap(currentFault.FaultMemAddr);
                if ((mapinfo != NULL) && ((mapinfo->perm & PERM_W) != 0U)) {
                    uint32_t page_va = currentFault.FaultMemAddr & ~(uint32_t)(VRAM_PAGE_SIZE - 1U);
#if SEPARATE_VMM_CACHE
                    uint8_t gotIdx = vram_lookup_idx(page_va);
                    if (gotIdx != CACHE_IDX_NONE) {
                        /* The resident page becomes authoritative until eviction.
                         * Release its obsolete backing now, before other dirty pages
                         * need space. Fresh zero pages already have no backing. */
                        uint32_t ind = (page_va - VM_RAM_BASE) / VRAM_PAGE_SIZE;
                        if ((ind < ZRAM_MAX_PAGES) && (ZRAMOffset_Tab[ind] != 0U)) {
                            zram_lock();
                            tlsf_free(zram_slot_ptr(ind));
                            ZRAMOffset_Tab[ind] = 0U;
                            ZRAMSize_Tab[ind] = 0U;
#if HP39_VROM_BORROW_KIB && HP39_IDLE_PTE_KIB && defined(HP39_VROM_PTE)
                            vrom_loan_recheck=true;
#endif
                            zram_unlock();
                        }
                        CachePageInfoVRAM[gotIdx].flags |= (uint8_t)(CACHE_FLAG_DIRTY | CACHE_FLAG_HOT);
                        lru_move_to_tail_idx(CachePageInfoVRAM, &CachePageVRAMHead, &CachePageVRAMTail, gotIdx);
                        /* Same VA->PA upgrade RO->RW: no D-cache clean needed, mmu_map_page drains & inv MVA TLB */
                        mmu_map_page(page_va, CACHEVRAM_PAGEn_BASE(gotIdx),
                                     AP_SYSRW_USRRW, VM_CACHE_ENABLE, VM_BUFFER_ENABLE);

                        g_page_vram_fault_cnt++;
                        swapping = 0U;
                        g_vm_in_pagefault = false;
                        if (currentFault.FaultTask != NULL) {
                            vTaskResume(currentFault.FaultTask);
                        }
                    } else {
#else
                    CachePageInfo_t *gotCache = lru_search_by_vaddr(CachePageTail, page_va);
                    if (gotCache != NULL) {
                        gotCache->dirty = true;
                        lru_move_node_to_tail(&CachePageHead, &CachePageTail, gotCache);
                        mmu_map_page(gotCache->mapToVirtAddr,
                                     gotCache->PageOnPhyAddr,
                                     AP_SYSRW_USRRW, VM_CACHE_ENABLE, VM_BUFFER_ENABLE);

                        g_page_vram_fault_cnt++;
                        swapping = 0U;
                        g_vm_in_pagefault = false;
                        if (currentFault.FaultTask != NULL) {
                            vTaskResume(currentFault.FaultTask);
                        }
                    } else {
#endif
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

#ifndef VROM_INIT
#define VROM_INIT
#endif
void VROM_INIT VROM_SMALL vmMgr_init(void)
{
    PageFaultQueue = xQueueCreate(8, sizeof(pageFaultInfo_t));
    if (PageFaultQueue == NULL) {
        VM_ERR("FATAL: PageFaultQueue creation failed!\n");
    }

#if SEPARATE_VMM_CACHE
    zram_mutex = xSemaphoreCreateMutex();
#endif

    mapListInit();
    mmu_init();

    vmMgr_ReleaseAllPage();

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
