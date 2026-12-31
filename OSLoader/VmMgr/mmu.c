#include "FreeRTOS.h"
#include "task.h"

#include "regsdigctl.h"

#include "SystemConfig.h"
#include "mmu.h"
#include <stdbool.h>
#include <stddef.h>

#include "../debug.h"

#define L1PTE_NUM           (2049U)
#define L1PTE_MAX_SEG       (4096U)
#define CACHE_LINE_SIZE     (32U)

#if USE_HARDWARE_DFLPT
    #define DFLPT_BASE          (0x800C0000U)
    #define MAX_SEG_SUPPORTED   (8U)
    #define HW_MPTE_SLOT_MIN    (1U)
    #define HW_MPTE_SLOT_MAX    (7U)
    #define INC_HW_MPTE_Ptr()   do { HW_MPTE_Ptr++; if (HW_MPTE_Ptr > HW_MPTE_SLOT_MAX) { HW_MPTE_Ptr = HW_MPTE_SLOT_MIN; } } while (0)

    static volatile uint32_t *const L1PTE = (volatile uint32_t *)DFLPT_BASE;
    static uint32_t HW_MPTE_Ptr = HW_MPTE_SLOT_MIN;

    struct MPTE_Table_t {
        uint32_t seg;
        uint32_t val;
    };

    #if (VROM_PAGE_SIZE == 1024U)
        #define VROM_L2_WORDS_PER_SEG (1024U) /* Fine L2 (4 KB each, 4 KB aligned) */
    #else
        #define VROM_L2_WORDS_PER_SEG (256U)  /* Coarse L2 (1 KB each, 1 KB aligned) */
    #endif

    static struct {
        uint32_t vram_l2[VM_RAM_NUM_SEG * 1024U];                 /* Fine L2 (4 KB each, 4 KB aligned) */
        uint32_t vrom_l2[VM_ROM_NUM_SEG * VROM_L2_WORDS_PER_SEG]; /* Fine or Coarse L2 (4 KB aligned) */
        uint32_t seg0_l2[256U];                                   /* Seg-0 Coarse L2 (1 KB, 1 KB aligned) */
        struct MPTE_Table_t mpte[MAX_SEG_SUPPORTED];
    } mmu_tables __attribute__((section(".vm_nocache_bss"), aligned(4096)));

    #define VRAM_L2_TABLE(i)    ((uint32_t)(&mmu_tables.vram_l2[(i) * 1024U]))
    #define VROM_L2_TABLE(i)    ((uint32_t)(&mmu_tables.vrom_l2[(i) * VROM_L2_WORDS_PER_SEG]))
    #define SEG0_L2_TABLE       (mmu_tables.seg0_l2)
    #define MPTE_Table          (mmu_tables.mpte)
#else
    static uint32_t L1PTE[L1PTE_NUM] __attribute__((section(".vm_nocache_bss"), aligned(16384))); /* Must be 16KB aligned */
    #define DFLPT_BASE          ((uint32_t)L1PTE)
    static uint32_t L2PTE_BLOCK[TOTAL_VM_SEG * (USE_TINY_PAGE ? 1024U : 256U)] __attribute__((section(".vm_nocache_bss"), aligned(USE_TINY_PAGE ? 4096 : 1024)));
    static uint32_t SEG0_L2_TABLE[256U] __attribute__((section(".vm_nocache_bss"), aligned(1024)));
#endif

#if !USE_HARDWARE_DFLPT
#if USE_TINY_PAGE
    #define SEGn_L2TAB_BASE(x)  ((uint32_t)(&L2PTE_BLOCK[(x) * 1024U]))
#else
    #define SEGn_L2TAB_BASE(x)  ((uint32_t)(&L2PTE_BLOCK[(x) * 256U]))
#endif
#endif

#define VADDR_TO_L1SEGn(addr)   ((uint32_t)(addr) >> 20)
#define GetPTEMapType(x)        ((x) & 0x3U)

void mmu_clean_invalidated_cache_index(uint32_t index)
{
    __asm volatile("mcr p15, 0, %0, c7, c14, 2" : : "r"(index) : "memory");
}

/* The pager walks 32 lines per pass. Keep the exact MVA sequence,
 * including clipped end-of-address-space ranges; batching must not
 * change D/I ordering or write-buffer drains. Both ptr and end are
 * unsigned, so the last 1 KiB may end at zero. */
#if defined(HP39_MMU_LINES)
#define MMU_PAGE_LINES(op) do {                                              \
    if (last_line - ptr == 31U * CACHE_LINE_SIZE) {                          \
        const uint32_t end = ptr + 32U * CACHE_LINE_SIZE;                    \
        do {                                                                 \
            __asm volatile(op : : "r"(ptr) : "memory");                      \
            __asm volatile(op : : "r"(ptr + CACHE_LINE_SIZE) : "memory");    \
            __asm volatile(op : : "r"(ptr + 2U * CACHE_LINE_SIZE) : "memory");\
            __asm volatile(op : : "r"(ptr + 3U * CACHE_LINE_SIZE) : "memory");\
            ptr += 4U * CACHE_LINE_SIZE;                                     \
        } while (ptr != end);                                                \
        return;                                                              \
    }                                                                        \
} while (0)
#else
#define MMU_PAGE_LINES(op) ((void)0)
#endif

#if defined(HP39_MMU_LINES)
/* The overwhelmingly frequent call is one aligned 1-KiB pager page.
 * Keep all 32 CP15 operations verbatim, using a single two-pass unroll.
 * No extra translation, cache state assumption, or omitted maintenance
 * occurs. The clipped/unaligned path below remains unchanged. */
#define MMU_ALIGNED_1K(op) do { \
    if(size==1024U && !(buffer&1023U)) { \
        uint32_t p=buffer,end=buffer+1024U; \
        __asm__ volatile("1:\n\t" \
          op "\n\t" "add %[p],%[p],#32\n\t" \
          op "\n\t" "add %[p],%[p],#32\n\t" \
          op "\n\t" "add %[p],%[p],#32\n\t" \
          op "\n\t" "add %[p],%[p],#32\n\t" \
          op "\n\t" "add %[p],%[p],#32\n\t" \
          op "\n\t" "add %[p],%[p],#32\n\t" \
          op "\n\t" "add %[p],%[p],#32\n\t" \
          op "\n\t" "add %[p],%[p],#32\n\t" \
          op "\n\t" "add %[p],%[p],#32\n\t" \
          op "\n\t" "add %[p],%[p],#32\n\t" \
          op "\n\t" "add %[p],%[p],#32\n\t" \
          op "\n\t" "add %[p],%[p],#32\n\t" \
          op "\n\t" "add %[p],%[p],#32\n\t" \
          op "\n\t" "add %[p],%[p],#32\n\t" \
          op "\n\t" "add %[p],%[p],#32\n\t" \
          op "\n\t" "add %[p],%[p],#32\n\t" \
          "cmp %[p],%[end]\n\t" "bne 1b" \
          : [p] "+&r"(p) : [end] "r"(end) : "cc","memory"); \
        return; \
    } \
} while(0)
#else
#define MMU_ALIGNED_1K(op) ((void)0)
#endif
void mmu_clean_invalidated_dcache(uint32_t buffer, uint32_t size)
{
    if (size == 0U) {
        return;
    }

    MMU_ALIGNED_1K("mcr p15, 0, %0, c7, c14, 1");

    uint32_t ptr = buffer & ~(CACHE_LINE_SIZE - 1U);
    uint32_t last = ((size - 1U) > (0xFFFFFFFFU - buffer)) ? 0xFFFFFFFFU : (buffer + (size - 1U));
    uint32_t last_line = last & ~(CACHE_LINE_SIZE - 1U);

    MMU_PAGE_LINES("mcr p15, 0, %0, c7, c14, 1");
    for (;;) {
        __asm volatile("mcr p15, 0, %0, c7, c14, 1" : : "r"(ptr) : "memory");
        if (ptr == last_line) {
            break;
        }
        ptr += CACHE_LINE_SIZE;
    }
}

void mmu_clean_dcache(uint32_t buffer, uint32_t size)
{
    if (size == 0U) {
        return;
    }

    uint32_t ptr = buffer & ~(CACHE_LINE_SIZE - 1U);
    uint32_t last = ((size - 1U) > (0xFFFFFFFFU - buffer)) ? 0xFFFFFFFFU : (buffer + (size - 1U));
    uint32_t last_line = last & ~(CACHE_LINE_SIZE - 1U);

    for (;;) {
        __asm volatile("mcr p15, 0, %0, c7, c10, 1" : : "r"(ptr) : "memory");
        if (ptr == last_line) {
            break;
        }
        ptr += CACHE_LINE_SIZE;
    }
}

void mmu_drain_buffer(void)
{
    uint32_t reg = 0U;
    __asm volatile("mcr p15, 0, %0, c7, c10, 4" : : "r"(reg) : "memory");
}

void mmu_invalidate_dcache(uint32_t buffer, uint32_t size)
{
    if (size == 0U) {
        return;
    }

    MMU_ALIGNED_1K("mcr p15, 0, %0, c7, c6, 1");

    uint32_t ptr = buffer & ~(CACHE_LINE_SIZE - 1U);
    uint32_t last = ((size - 1U) > (0xFFFFFFFFU - buffer)) ? 0xFFFFFFFFU : (buffer + (size - 1U));
    uint32_t last_line = last & ~(CACHE_LINE_SIZE - 1U);

    MMU_PAGE_LINES("mcr p15, 0, %0, c7, c6, 1");
    for (;;) {
        __asm volatile("mcr p15, 0, %0, c7, c6, 1" : : "r"(ptr) : "memory");
        if (ptr == last_line) {
            break;
        }
        ptr += CACHE_LINE_SIZE;
    }
}

void mmu_clean_invalidate_dcache_all(void)
{
    uint32_t zero = 0U;
    /*
     * ARM926EJ-S Test, Clean, and Invalidate DCache loop:
     * Repeats until Z flag is set (no dirty lines remain and DCache invalidated),
     * then drains the write buffer.
     */
    __asm volatile(
        "1:\n\t"
        "mrc p15, 0, r15, c7, c14, 3\n\t"
        "bne 1b\n\t"
        "mcr p15, 0, %0, c7, c10, 4\n\t"
        :
        : "r"(zero)
        : "cc", "memory"
    );
}

void mmu_invalidate_tlb(void)
{
    uint32_t value = 0U;
    __asm volatile("mcr p15, 0, %0, c8, c7, 0" : : "r"(value) : "memory");
}

void mmu_invalidate_tlb_mva(uint32_t mva)
{
    uint32_t aligned = mva & ~0x3FFU;
    __asm volatile("mcr p15, 0, %0, c8, c7, 1" : : "r"(aligned) : "memory");
}

void mmu_invalidate_icache(void)
{
    uint32_t value = 0U;
    __asm volatile("mcr p15, 0, %0, c7, c5, 0" : : "r"(value) : "memory");
}

void mmu_invalidate_icache_mva(uint32_t mva)
{
    uint32_t line = mva & ~(CACHE_LINE_SIZE - 1U);
    __asm volatile("mcr p15, 0, %0, c7, c5, 1" : : "r"(line) : "memory");
}

void mmu_invalidate_icache_range(uint32_t buffer, uint32_t size)
{
    if (size == 0U) {
        return;
    }

    MMU_ALIGNED_1K("mcr p15, 0, %0, c7, c5, 1");

    uint32_t ptr = buffer & ~(CACHE_LINE_SIZE - 1U);
    uint32_t last = ((size - 1U) > (0xFFFFFFFFU - buffer)) ? 0xFFFFFFFFU : (buffer + (size - 1U));
    uint32_t last_line = last & ~(CACHE_LINE_SIZE - 1U);

    MMU_PAGE_LINES("mcr p15, 0, %0, c7, c5, 1");
    for (;;) {
        __asm volatile("mcr p15, 0, %0, c7, c5, 1" : : "r"(ptr) : "memory");
        if (ptr == last_line) {
            break;
        }
        ptr += CACHE_LINE_SIZE;
    }
}

void mmu_invalidate_dcache_all(void)
{
    uint32_t value = 0U;
    __asm volatile("mcr p15, 0, %0, c7, c6, 0" : : "r"(value) : "memory");
}

void mmu_set_rs(uint32_t rs)
{
    uint32_t c1_r;
    __asm volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(c1_r) : : "memory");
    c1_r &= ~(0x3U << 8);
    c1_r |= ((rs & 0x3U) << 8);
    c1_r |= 0x78U; /* Preserve ARM926EJ-S CP15 c1 SBO bits [6:3] */
    __asm volatile("mcr p15, 0, %0, c1, c0, 0" : : "r"(c1_r) : "memory");
}

void __attribute__((target("arm"),noinline)) mmu_SetDomainPermCheck(uint32_t domain, bool check)
{
    if (domain >= 16U) {
        return;
    }

    uint32_t c3;
    __asm volatile("mrc p15, 0, %0, c3, c0, 0" : "=r"(c3) : : "memory");

    c3 &= ~(0x3U << (domain * 2U));
    if (check) {
        c3 |= (0x1U << (domain * 2U)); /* Client: enforce AP permissions */
    } else {
        c3 |= (0x3U << (domain * 2U)); /* Manager: bypass AP permissions */
    }

    __asm volatile("mcr p15, 0, %0, c3, c0, 0" : : "r"(c3) : "memory");
}

void mmu_enable(uint32_t base)
{
    uint32_t tmp;

    __asm volatile("mcr p15, 0, %0, c2, c0, 0" : : "r"(base) : "memory");

    mmu_invalidate_dcache_all();
    mmu_invalidate_icache();
    mmu_invalidate_tlb();
    mmu_drain_buffer();

    __asm volatile(
        "mrc p15, 0, %0, c1, c0, 0\n\t"
        "orr %0, %0, #0x0005\n\t"   /* Enable MMU (bit 0) and D-Cache (bit 2) */
        "orr %0, %0, #0x1000\n\t"   /* Enable I-Cache (bit 12) */
        "orr %0, %0, #0x0078\n\t"   /* Preserve ARM926EJ-S SBO bits [6:3] */
        "mcr p15, 0, %0, c1, c0, 0\n\t"
        "nop\n\t"
        "nop\n\t"
        : "=&r"(tmp)
        :
        : "memory"
    );
}

#if USE_HARDWARE_DFLPT
static inline void SetMPTELoc(uint32_t mpte, uint32_t seg)
{
    VM_INFO("mv mpte %lu to seg %lu\n", (unsigned long)mpte, (unsigned long)seg);
    BF_WRn(DIGCTL_MPTEn_LOC, mpte, LOC, seg);
}

static inline uint32_t GetMPTELoc(uint32_t mpte)
{
    return BF_RDn(DIGCTL_MPTEn_LOC, mpte, LOC);
}
#endif

/* One-time L1 construction, not the pager's runtime L2 fast path. Keep
 * cold setup compact; CP15 helpers and exception entries remain in ARM. */
static void __attribute__((target("thumb"),optimize("Os"),noinline)) SetL1PTE(uint32_t pte, uint32_t interpret, uint32_t targetAddr, uint32_t domain,
                     uint32_t AP, bool cache, bool buffer)
{
    if (pte >= L1PTE_MAX_SEG) {
        INFO("ERROR: L1PTE segment out of range: %lu\n", (unsigned long)pte);
        return;
    }

#if USE_HARDWARE_DFLPT
    uint32_t table_idx = MAX_SEG_SUPPORTED;
    bool managed = (pte != 0x800U) && (pte != 0U);

    if (managed) {
        VM_INFO("ADD L1PTE:%08lx\n", (unsigned long)pte);
        for (uint32_t i = 0U; i < MAX_SEG_SUPPORTED; i++) {
            if ((MPTE_Table[i].seg == 0xFFFFFFFFUL) || (MPTE_Table[i].seg == pte)) {
                MPTE_Table[i].seg = pte;
                table_idx = i;
                break;
            }
        }
        if (table_idx >= MAX_SEG_SUPPORTED) {
            INFO("ERROR: MPTE_Table full for seg %lu\n", (unsigned long)pte);
            return;
        }

        bool already_loaded = false;
        for (uint32_t slot = HW_MPTE_SLOT_MIN; slot <= HW_MPTE_SLOT_MAX; slot++) {
            if (GetMPTELoc(slot) == pte) {
                already_loaded = true;
                break;
            }
        }
        if (!already_loaded) {
            SetMPTELoc(HW_MPTE_Ptr, pte);
            INC_HW_MPTE_Ptr();
        }
    }
#else
    if (pte >= L1PTE_NUM) {
        INFO("ERROR: L1PTE segment exceeds table size: %lu\n", (unsigned long)pte);
        return;
    }
#endif

    uint32_t desc = 0U;
    switch (interpret) {
    case L1PTE_INTERPRET_INVALID:
        desc = 0U;
        break;
    case L1PTE_INTERPRET_COARSE:
        desc  = L1PTE_INTERPRET_COARSE;
        desc |= targetAddr & 0xFFFFFC00U;
        desc |= (domain & 0xFU) << 5;
        desc |= (1U << 4);
        break;
    case L1PTE_INTERPRET_SECTION:
        desc  = L1PTE_INTERPRET_SECTION;
        desc |= targetAddr & 0xFFF00000U;
        desc |= (AP & 0x3U) << 10;
        desc |= (domain & 0xFU) << 5;
        desc |= (1U << 4);
        if (cache) {
            desc |= (1U << 3);
        }
        if (buffer) {
            desc |= (1U << 2);
        }
        break;
    case L1PTE_INTERPRET_FINE:
        desc  = L1PTE_INTERPRET_FINE;
        desc |= targetAddr & 0xFFFFF000U;
        desc |= (domain & 0xFU) << 5;
        desc |= (1U << 4);
        break;
    default:
        INFO("ERROR: Unexpected L1 Interpret:%lu\n", (unsigned long)interpret);
        return;
    }

    L1PTE[pte] = desc;

#if USE_HARDWARE_DFLPT
    if (managed && (table_idx < MAX_SEG_SUPPORTED)) {
        MPTE_Table[table_idx].val = desc;
    }
#endif

    VM_INFO("WR PTE: seg:%lu, %08lx\n", (unsigned long)pte, (unsigned long)desc);
}

static volatile uint32_t *mmu_get_l2_table(uint32_t seg, uint32_t *out_l1_type)
{
    if ((seg == 0U) || (seg >= L1PTE_MAX_SEG)) {
        return NULL;
    }

#if USE_HARDWARE_DFLPT
#if (VM_ROM_NUM_SEG + VM_RAM_NUM_SEG) <= (HW_MPTE_SLOT_MAX - HW_MPTE_SLOT_MIN + 1U)
    /* All VM ROM + VM RAM segments permanently fit in HW MPTE slots 1..5
     * without eviction, so resolve their L2 tables in O(1) with zero MMIO reads. */
    const uint32_t rom_seg0 = VADDR_TO_L1SEGn(VM_ROM_BASE);
    if ((seg >= rom_seg0) && (seg < (rom_seg0 + VM_ROM_NUM_SEG))) {
        if (out_l1_type != NULL) {
            *out_l1_type = (VROM_PAGE_SIZE == 1024U) ? L1PTE_INTERPRET_FINE : L1PTE_INTERPRET_COARSE;
        }
        return (volatile uint32_t *)VROM_L2_TABLE(seg - rom_seg0);
    }
    const uint32_t ram_seg0 = VADDR_TO_L1SEGn(VM_RAM_BASE);
    if ((seg >= ram_seg0) && (seg < (ram_seg0 + VM_RAM_NUM_SEG))) {
        if (out_l1_type != NULL) {
            *out_l1_type = L1PTE_INTERPRET_FINE;
        }
        return (volatile uint32_t *)VRAM_L2_TABLE(seg - ram_seg0);
    }
#endif
    uint32_t table_idx = MAX_SEG_SUPPORTED;
    for (uint32_t i = 0U; i < MAX_SEG_SUPPORTED; i++) {
        if (MPTE_Table[i].seg == seg) {
            table_idx = i;
            break;
        }
    }
    if (table_idx >= MAX_SEG_SUPPORTED) {
        return NULL;
    }

    bool loaded = false;
    for (uint32_t slot = HW_MPTE_SLOT_MIN; slot <= HW_MPTE_SLOT_MAX; slot++) {
        if (GetMPTELoc(slot) == seg) {
            loaded = true;
            break;
        }
    }
    if (!loaded) {
        SetMPTELoc(HW_MPTE_Ptr, seg);
        INC_HW_MPTE_Ptr();
        L1PTE[seg] = MPTE_Table[table_idx].val;
    }
#else
    if (seg >= L1PTE_NUM) {
        return NULL;
    }
#endif

    uint32_t l1_val = L1PTE[seg];
    uint32_t l1_type = GetPTEMapType(l1_val);
    uint32_t l2_base = 0U;

    if (l1_type == L1PTE_INTERPRET_FINE) {
        l2_base = l1_val & ~0xFFFU;
    } else if (l1_type == L1PTE_INTERPRET_COARSE) {
        l2_base = l1_val & ~0x3FFU;
    } else {
        return NULL;
    }

    if (l2_base == 0U) {
        return NULL;
    }

    if (out_l1_type != NULL) {
        *out_l1_type = l1_type;
    }
    return (volatile uint32_t *)l2_base;
}

void mmu_dumpMapInfo(void)
{
    for (uint32_t i = 0U; i < L1PTE_NUM; i++) {
        uint32_t l1_val = L1PTE[i];
        if (l1_val == 0U) {
            continue;
        }

        switch (GetPTEMapType(l1_val)) {
        case L1PTE_INTERPRET_SECTION:
            INFO("L1PTE:  VirtAddr:%08lx ~ %08lx  MapTo  %08lx ~ %08lx\n",
                 (unsigned long)(i * SEG_SIZE),
                 (unsigned long)((i + 1U) * SEG_SIZE - 1U),
                 (unsigned long)(l1_val & 0xFFF00000U),
                 (unsigned long)((l1_val & 0xFFF00000U) | (SEG_SIZE - 1U)));
            break;

        case L1PTE_INTERPRET_COARSE: {
            uint32_t l2_base = l1_val & ~0x3FFU;
            if (l2_base == 0U) {
                break;
            }
            volatile uint32_t *l2 = (volatile uint32_t *)l2_base;
            INFO("L1PTE:  Seg %lu(%08lx) Coarse L2 Table:%08lx:\n",
                 (unsigned long)i, (unsigned long)(i * SEG_SIZE), (unsigned long)l2_base);
            for (uint32_t j = 0U; j < 256U; j++) {
                uint32_t entry = l2[j];
                if (entry != 0U) {
                    INFO("\tL2PTE:  VirtAddr:%08lx ~ %08lx MapTo %08lx ~ %08lx, AP:%lx, buffer:%lu, cache:%lu, VAL:%08lx\n",
                         (unsigned long)(i * SEG_SIZE + j * 4096U),
                         (unsigned long)(i * SEG_SIZE + (j + 1U) * 4096U - 1U),
                         (unsigned long)(entry & 0xFFFFF000U),
                         (unsigned long)((entry & 0xFFFFF000U) | 0xFFFU),
                         (unsigned long)((entry >> 4) & 0xFFU),
                         (unsigned long)((entry >> 2) & 1U),
                         (unsigned long)((entry >> 3) & 1U),
                         (unsigned long)entry);
                }
            }
            break;
        }

        case L1PTE_INTERPRET_FINE: {
            uint32_t l2_base = l1_val & ~0xFFFU;
            if (l2_base == 0U) {
                break;
            }
            volatile uint32_t *l2 = (volatile uint32_t *)l2_base;
            INFO("L1PTE:  Seg %lu(%08lx) Fine L2 Table:%08lx:\n",
                 (unsigned long)i, (unsigned long)(i * SEG_SIZE), (unsigned long)l2_base);
            for (uint32_t j = 0U; j < 1024U; j++) {
                uint32_t entry = l2[j];
                if (entry != 0U) {
                    INFO("\tL2PTE:  VirtAddr:%08lx ~ %08lx MapTo %08lx ~ %08lx, AP:%lx, buffer:%lu, cache:%lu, VAL:%08lx\n",
                         (unsigned long)(i * SEG_SIZE + j * 1024U),
                         (unsigned long)(i * SEG_SIZE + (j + 1U) * 1024U - 1U),
                         (unsigned long)(entry & 0xFFFFFC00U),
                         (unsigned long)((entry & 0xFFFFFC00U) | 0x3FFU),
                         (unsigned long)((entry >> 4) & 0x3U),
                         (unsigned long)((entry >> 2) & 1U),
                         (unsigned long)((entry >> 3) & 1U),
                         (unsigned long)entry);
                }
            }
            break;
        }

        default:
            break;
        }
    }
}

void mmu_unmap_page(uint32_t vaddr)
{
    uint32_t seg = VADDR_TO_L1SEGn(vaddr);
    if (seg == 0U) {
        INFO("Can not unmap seg 0!\n");
        return;
    }

    uint32_t l1_type = 0U;
    volatile uint32_t *l2 = mmu_get_l2_table(seg, &l1_type);
    if (l2 == NULL) {
        VM_ERR("mmu_unmap_page: invalid L1/L2 entry for vaddr %08lx (seg %lu)\n",
               (unsigned long)vaddr, (unsigned long)seg);
        return;
    }

    if (l1_type == L1PTE_INTERPRET_FINE) {
        l2[(vaddr >> 10) & 0x3FFU] = 0U;
    } else {
        l2[(vaddr >> 12) & 0xFFU] = 0U;
    }

    mmu_drain_buffer();
    mmu_invalidate_tlb_mva(vaddr);
}

void mmu_unmap_all_vm(void)
{
#if USE_HARDWARE_DFLPT
    memset(mmu_tables.vram_l2, 0, sizeof(mmu_tables.vram_l2));
    memset(mmu_tables.vrom_l2, 0, sizeof(mmu_tables.vrom_l2));
#else
    memset(L2PTE_BLOCK, 0, sizeof(L2PTE_BLOCK));
#endif
    mmu_drain_buffer();
    mmu_invalidate_tlb();
}

void mmu_map_page(uint32_t vaddr, uint32_t paddr,
                  uint32_t AP, bool cache, bool buffer)
{
    uint32_t seg = VADDR_TO_L1SEGn(vaddr);
    if (seg == 0U) {
        INFO("Can not remap seg 0!\n");
        return;
    }

    uint32_t l1_type = 0U;
    volatile uint32_t *l2 = mmu_get_l2_table(seg, &l1_type);
    if (l2 == NULL) {
        VM_ERR("mmu_map_page: invalid L1/L2 entry for vaddr %08lx (seg %lu)\n",
               (unsigned long)vaddr, (unsigned long)seg);
        return;
    }

    uint32_t val = 0U;

    if (l1_type == L1PTE_INTERPRET_FINE) {
        val  = (paddr & ~0x3FFU);
        val |= (AP & 0x3U) << 4;
        val |= ((cache ? 1U : 0U) << 3);
        val |= ((buffer ? 1U : 0U) << 2);
        val |= 3U; /* ARMv5 Fine L2 Tiny Page (1 KB) */
        l2[(vaddr >> 10) & 0x3FFU] = val;
    } else {
        val  = (paddr & ~0xFFFU);
        val |= (AP & 0x3U) << 4;
        val |= (AP & 0x3U) << 6;
        val |= (AP & 0x3U) << 8;
        val |= (AP & 0x3U) << 10;
        val |= ((cache ? 1U : 0U) << 3);
        val |= ((buffer ? 1U : 0U) << 2);
        val |= 2U; /* ARMv5 Coarse L2 Small Page (4 KB) */
        l2[(vaddr >> 12) & 0xFFU] = val;
    }

    VM_INFO("map page L2PTE:VAL:%08lx\n", (unsigned long)val);

    mmu_drain_buffer();
    mmu_invalidate_tlb_mva(vaddr);
}

#if USE_HARDWARE_DFLPT
#ifdef EXISTOS_MMU_DUMP
static void dump_MPTE(void)
{
    for (uint32_t i = 0U; i < 8U; i++) {
        printf("MPTE %lu, at seg:%lu\n", (unsigned long)i, (unsigned long)GetMPTELoc(i));
    }
}

static void dump_DFLPT_rec(void)
{
    for (uint32_t j = 0U; j < MAX_SEG_SUPPORTED; j++) {
        printf("ind:%lu, seg:%lu, val:%08lx\n",
               (unsigned long)j, (unsigned long)MPTE_Table[j].seg, (unsigned long)MPTE_Table[j].val);
    }
}
#endif

int reload_DFLPT_seg(uint32_t vseg)
{
    if ((vseg == 0U) || (vseg >= L1PTE_MAX_SEG)) {
        return 0;
    }

    for (uint32_t i = HW_MPTE_SLOT_MIN; i <= HW_MPTE_SLOT_MAX; i++) {
        if (vseg == GetMPTELoc(i)) {
            return 1;
        }
    }

    for (uint32_t j = 0U; j < MAX_SEG_SUPPORTED; j++) {
        if (MPTE_Table[j].seg == vseg) {
            SetMPTELoc(HW_MPTE_Ptr, vseg);
            INC_HW_MPTE_Ptr();
            L1PTE[vseg] = MPTE_Table[j].val;
            mmu_drain_buffer();
            mmu_invalidate_tlb();
            return 2;
        }
    }

    return 0;
}
#else
int reload_DFLPT_seg(uint32_t vseg)
{
    (void)vseg;
    return 0;
}
#endif

bool mmu_is_user_range_mapped(uint32_t addr, uint32_t len, bool need_write)
{
    if ((len == 0U) || (addr < (uint32_t)MEMORY_SIZE)) {
        return false;
    }

    uint32_t end = addr + (len - 1U);
    if (end < addr) {
        return false;
    }

    uint32_t cur = addr;
    for (;;) {
        uint32_t seg = VADDR_TO_L1SEGn(cur);
        if ((seg == 0U) || (seg >= L1PTE_MAX_SEG)) {
            return false;
        }

        const volatile uint32_t *l2 = NULL;
        uint32_t l1_type = 0U;

#if USE_HARDWARE_DFLPT && ((VM_ROM_NUM_SEG + VM_RAM_NUM_SEG) <= (HW_MPTE_SLOT_MAX - HW_MPTE_SLOT_MIN + 1U))
        /* Mirror mmu_get_l2_table(): VM ROM + VM RAM permanently reside in
         * HW MPTE slots 1..5, so check their L2 tables directly without MMIO reads. */
        const uint32_t rom_seg0 = VADDR_TO_L1SEGn(VM_ROM_BASE);
        const uint32_t ram_seg0 = VADDR_TO_L1SEGn(VM_RAM_BASE);
        if ((seg >= rom_seg0) && (seg < (rom_seg0 + VM_ROM_NUM_SEG))) {
            l1_type = (VROM_PAGE_SIZE == 1024U) ? L1PTE_INTERPRET_FINE : L1PTE_INTERPRET_COARSE;
            l2 = (const volatile uint32_t *)VROM_L2_TABLE(seg - rom_seg0);
        } else if ((seg >= ram_seg0) && (seg < (ram_seg0 + VM_RAM_NUM_SEG))) {
            l1_type = L1PTE_INTERPRET_FINE;
            l2 = (const volatile uint32_t *)VRAM_L2_TABLE(seg - ram_seg0);
        } else
#endif
        {
#if USE_HARDWARE_DFLPT
            bool loaded = false;
            for (uint32_t slot = HW_MPTE_SLOT_MIN; slot <= HW_MPTE_SLOT_MAX; slot++) {
                if (GetMPTELoc(slot) == seg) {
                    loaded = true;
                    break;
                }
            }
            if (!loaded) {
                return false;
            }
#else
            if (seg >= L1PTE_NUM) {
                return false;
            }
#endif

            uint32_t l1_val = L1PTE[seg];
            l1_type = GetPTEMapType(l1_val);
            if (l1_type == L1PTE_INTERPRET_FINE) {
                l2 = (const volatile uint32_t *)(l1_val & ~0xFFFU);
            } else if (l1_type == L1PTE_INTERPRET_COARSE) {
                l2 = (const volatile uint32_t *)(l1_val & ~0x3FFU);
            } else {
                return false;
            }
        }

        if (l2 == NULL) {
            return false;
        }

        uint32_t next;
        if (l1_type == L1PTE_INTERPRET_FINE) {
            uint32_t pte = l2[(cur >> 10) & 0x3FFU];
            if ((pte & 3U) != 3U) {
                return false;
            }
            if (need_write && (((pte >> 4) & 3U) != AP_SYSRW_USRRW)) {
                return false;
            }
            next = (cur & ~0x3FFU) + 1024U;
        } else if (l1_type == L1PTE_INTERPRET_COARSE) {
            uint32_t pte = l2[(cur >> 12) & 0xFFU];
            if ((pte & 3U) != 2U) {
                return false;
            }
            if (need_write && (((pte >> 4) & 3U) != AP_SYSRW_USRRW)) {
                return false;
            }
            next = (cur & ~0xFFFU) + 4096U;
        } else {
            return false;
        }

        if ((next <= cur) || (next > end)) {
            break;
        }
        cur = next;
    }

    return true;
}

void __attribute__((target("thumb"),optimize("Os"))) mmu_init(void)
{
    extern uint8_t __data_start__[];
    extern uint8_t __cached_bss_start__[];
    extern uint8_t __cached_bss_end__[];

#if USE_HARDWARE_DFLPT
    memset(mmu_tables.vram_l2, 0, sizeof(mmu_tables.vram_l2));
    memset(mmu_tables.vrom_l2, 0, sizeof(mmu_tables.vrom_l2));
#else
    memset(L2PTE_BLOCK, 0, sizeof(L2PTE_BLOCK));
#endif
    memset(SEG0_L2_TABLE, 0, sizeof(SEG0_L2_TABLE));

#if USE_HARDWARE_DFLPT
    HW_MPTE_Ptr = HW_MPTE_SLOT_MIN;
    SetMPTELoc(0U, 0U);
    memset(MPTE_Table, 0xFF, sizeof(MPTE_Table));
#else
    memset(L1PTE, 0, sizeof(L1PTE));
#endif

    /*
     * Map Seg 0 (512 KB internal SRAM: 0x00000000..0x0007FFFF) via Coarse L2 (4 KB pages).
     * Enable I/D-Cache (C=1, B=1) ONLY on:
     *   - complete 4 KB pages strictly inside immutable .init.text/.text/.rodata
     *     (< __data_start__ rounded down; read-only cache lines are never dirty,
     *     preserving USB DMA-read coherency while caching veneers & libgcc div),
     *   - CPU-only .cached_bss (ZRAM, MiniLZO buffers, VM metadata tables).
     * Keep .data, DMA buffers, CachePageTotal, mmu_tables, and heap
     * non-cacheable (C=0, B=0) for 100% DMA & VIVT coherency.
     */
    uint32_t text_cached_end = ((uint32_t)(uintptr_t)__data_start__) & ~0xFFFU;
    uint32_t cbss_start = ((uint32_t)(uintptr_t)__cached_bss_start__) & ~0xFFFU;
    uint32_t cbss_end = ((uint32_t)(uintptr_t)__cached_bss_end__) & ~0xFFFU;
    uint32_t seg0_ap = ((AP_SYSRW_USROR & 0x3U) << 4) |
                       ((AP_SYSRW_USROR & 0x3U) << 6) |
                       ((AP_SYSRW_USROR & 0x3U) << 8) |
                       ((AP_SYSRW_USROR & 0x3U) << 10);
    for (uint32_t p = 0U; p < (MEMORY_SIZE / 4096U); p++) {
        uint32_t addr = p * 4096U;
        bool cached = (addr < text_cached_end) || ((addr >= cbss_start) && (addr < cbss_end));
        uint32_t entry = (addr & 0xFFFFF000U) | seg0_ap | 2U; /* ARMv5 Small Page (4 KB) */
        if (cached) {
            entry |= (1U << 3) | (1U << 2); /* C=1, B=1 */
        }
        SEG0_L2_TABLE[p] = entry;
    }

    SetL1PTE(0U,      L1PTE_INTERPRET_COARSE,  (uint32_t)SEG0_L2_TABLE, OSLOADER_MEMORY_DOMAIN, AP_SYSRW_USROR,   false, false);
    SetL1PTE(0x800U,  L1PTE_INTERPRET_SECTION, 0x80000000U,             HARDWARE_MEMORY_DOMAIN, AP_SYSRW_USRNONE, false, false);

#if USE_HARDWARE_DFLPT
    for (uint32_t i = 0U; i < VM_ROM_NUM_SEG; i++) {
        SetL1PTE(VADDR_TO_L1SEGn(VM_ROM_BASE + i * SEG_SIZE),
                 (VROM_PAGE_SIZE == 1024U) ? L1PTE_INTERPRET_FINE : L1PTE_INTERPRET_COARSE,
                 VROM_L2_TABLE(i),
                 VM_ROM_DOMAIN, AP_SYSRW_USROR, true, true);
    }

    for (uint32_t i = 0U; i < VM_RAM_NUM_SEG; i++) {
        SetL1PTE(VADDR_TO_L1SEGn(VM_RAM_BASE + i * SEG_SIZE),
                 L1PTE_INTERPRET_FINE,
                 VRAM_L2_TABLE(i),
                 VM_RAM_DOMAIN, AP_SYSRW_USROR, true, true);
    }
#else
    uint32_t j = 0U;
    for (uint32_t i = 0U; i < VM_ROM_NUM_SEG; i++) {
        if (j >= TOTAL_VM_SEG) {
            break;
        }
#if USE_TINY_PAGE
        SetL1PTE(VADDR_TO_L1SEGn(VM_ROM_BASE + i * SEG_SIZE),
                 L1PTE_INTERPRET_FINE,
                 SEGn_L2TAB_BASE(j++),
                 VM_ROM_DOMAIN, AP_SYSRW_USROR, true, true);
#else
        SetL1PTE(VADDR_TO_L1SEGn(VM_ROM_BASE + i * SEG_SIZE),
                 L1PTE_INTERPRET_COARSE,
                 SEGn_L2TAB_BASE(j++),
                 VM_ROM_DOMAIN, AP_SYSRW_USROR, true, true);
#endif
    }

    for (uint32_t i = 0U; i < VM_RAM_NUM_SEG; i++) {
        if (j >= TOTAL_VM_SEG) {
            break;
        }
#if USE_TINY_PAGE
        SetL1PTE(VADDR_TO_L1SEGn(VM_RAM_BASE + i * SEG_SIZE),
                 L1PTE_INTERPRET_FINE,
                 SEGn_L2TAB_BASE(j++),
                 VM_RAM_DOMAIN, AP_SYSRW_USROR, true, true);
#else
        SetL1PTE(VADDR_TO_L1SEGn(VM_RAM_BASE + i * SEG_SIZE),
                 L1PTE_INTERPRET_COARSE,
                 SEGn_L2TAB_BASE(j++),
                 VM_RAM_DOMAIN, AP_SYSRW_USROR, true, true);
#endif
    }
#endif

#if VM_SYS_ROM_NUM_SEG > 0
    for (uint32_t i = 0U; i < VM_SYS_ROM_NUM_SEG; i++) {
        if (j >= TOTAL_VM_SEG) {
            break;
        }
#if USE_TINY_PAGE
        SetL1PTE(VADDR_TO_L1SEGn(VM_SYS_ROM_BASE + i * SEG_SIZE),
                 L1PTE_INTERPRET_FINE,
                 SEGn_L2TAB_BASE(j++),
                 VM_ROM_DOMAIN, AP_SYSRW_USRRW, true, true);
#else
        SetL1PTE(VADDR_TO_L1SEGn(VM_SYS_ROM_BASE + i * SEG_SIZE),
                 L1PTE_INTERPRET_COARSE,
                 SEGn_L2TAB_BASE(j++),
                 VM_ROM_DOMAIN, AP_SYSRW_USROR, true, true);
#endif
    }
#endif

    mmu_SetDomainPermCheck(HARDWARE_MEMORY_DOMAIN, true);
    mmu_SetDomainPermCheck(OSLOADER_MEMORY_DOMAIN, true);
    mmu_SetDomainPermCheck(VM_RAM_DOMAIN, true);
    mmu_SetDomainPermCheck(VM_ROM_DOMAIN, true);

    mmu_set_rs(2U);

    mmu_enable(DFLPT_BASE);

#if USE_HARDWARE_DFLPT
    VM_INFO("L2 PTE Size:%lu\n", (unsigned long)(sizeof(mmu_tables.vram_l2) + sizeof(mmu_tables.vrom_l2)));
#else
    VM_INFO("L2 PTE Size:%lu\n", (unsigned long)sizeof(L2PTE_BLOCK));
#endif

#if USE_HARDWARE_DFLPT && defined(EXISTOS_MMU_DUMP)
    dump_DFLPT_rec();
    dump_MPTE();
#endif
}
