#ifndef __SYSTEM_CONFIG_H__
#define __SYSTEM_CONFIG_H__

#ifndef __ASSEMBLER__
#include "FreeRTOSConfig.h"
#endif

#define VERSION             "0.2.0"

#define MEMORY_BASE         (0)
#define MEMORY_SIZE         (512 * 1024)

#define SYS_LOG_BUFSIZE     (512)
#define CDC_PATH_LOADER     0
#define CDC_PATH_SYS        1
#define CDC_PATH_SCRCAP     2

/*
 * ARM926EJ-S full-descending mode stacks (8-byte aligned per AAPCS).
 * Top of 512 KB internal SRAM is 0x80000; full-descending stacks decrement
 * SP before storing, so the first push writes to (stack_top - 4).
 */
#define ABT_STACK_ADDR      (MEMORY_BASE + MEMORY_SIZE)
#define UND_STACK_ADDR      (ABT_STACK_ADDR - 0x400)
#define FIQ_STACK_ADDR      (UND_STACK_ADDR - 0x400)
#define IRQ_STACK_ADDR      (FIQ_STACK_ADDR - 0x200)
#define SVC_STACK_ADDR      (IRQ_STACK_ADDR - 0x800)
#define SYS_STACK_ADDR      (SVC_STACK_ADDR - 0x800)

#define HEAP_END            (SYS_STACK_ADDR - 0x800)

#define SEG_SIZE            1048576

#define USE_TINY_PAGE       (1)
#define VMRAM_USE_FTL       (1)
#define USE_HARDWARE_DFLPT  (1)

#define SEPARATE_VMM_CACHE  VMRAM_USE_FTL

#if SEPARATE_VMM_CACHE
    #define NONE     0
    #define MINILZO  1      /* 2 KB Work Buffer */
    #define QUICKLZ  2      /* 60 KB Work Buffer */
    #define MEM_COMPRESSION_ALGORITHM     (MINILZO)
#endif

/*
 * 272 KB total VM backing pool in SRAM:
 *   128 KB VROM cache + 40 KB VRAM cache + 104 KB ZRAM pool (= 312 KB logical ZRAM).
 * Gives ExistOS.sys 312 KB on-chip logical RAM (sufficient for KhiCAS's 96 KB stack
 * + Giac C++ heap without requiring swap) while keeping ~13 KB free OSLoader heap
 * (~10.5 KB in RAM boot) and passing ldr_ld.script's 44 KB SRAM reserve assertion.
 */
#define TOTAL_MEM_PAGE      (272)

#if VMRAM_USE_FTL
    #if USE_TINY_PAGE
        #if USE_HARDWARE_DFLPT
            #if SEPARATE_VMM_CACHE
                #if MEM_COMPRESSION_ALGORITHM
                    #define NUM_CACHEPAGE_VROM             (128)
                    #define NUM_CACHEPAGE_VRAM             (40)
                    #define ZRAM_SIZE                      ((TOTAL_MEM_PAGE - NUM_CACHEPAGE_VROM - NUM_CACHEPAGE_VRAM) * 1024)
                    #define ZRAM_COMPRESSED_SIZE           (ZRAM_SIZE * 3) /* Assume compression ratio ~0.33 */
                #else
                    #define NUM_CACHEPAGE_VROM             (64)
                    #define NUM_CACHEPAGE_VRAM             (64)
                    #define ZRAM_SIZE                      ((TOTAL_MEM_PAGE - NUM_CACHEPAGE_VROM - NUM_CACHEPAGE_VRAM) * 1024)
                    #define ZRAM_COMPRESSED_SIZE           (ZRAM_SIZE) /* 1:1 */
                #endif
            #else
                #define NUM_CACHEPAGE             (280)
            #endif
        #else
            #if SEPARATE_VMM_CACHE
                #define NUM_CACHEPAGE_VROM             (64)
                #define NUM_CACHEPAGE_VRAM             (32)
                #define ZRAM_SIZE                      (128 * 1024)
                #if MEM_COMPRESSION_ALGORITHM
                    #define ZRAM_COMPRESSED_SIZE       (ZRAM_SIZE * 3)
                #else
                    #define ZRAM_COMPRESSED_SIZE       (ZRAM_SIZE)
                #endif
            #else
                #define NUM_CACHEPAGE             (260)
            #endif
        #endif
    #else
        #define NUM_CACHEPAGE             (79) /* 79 * 4 = 316 KB */
    #endif
#else
    #if USE_TINY_PAGE
        #define NUM_CACHEPAGE             (32)
        #define VM_RAM_SIZE_NONE_FTL      (256 * 1024)
    #else
        #define NUM_CACHEPAGE             (32)
        #define VM_RAM_SIZE_NONE_FTL      (168 * 1024)
    #endif
#endif

#if USE_TINY_PAGE
    #define PAGE_SIZE           (1024)
#else
    #define PAGE_SIZE           (4096)
#endif

#define VM_ROM_BASE             (0x00100000)
#define VM_ROM_SIZE             (1048576 * 6)
#define VM_ROM_SEG              (VM_ROM_BASE >> 20)
#define VM_ROM_NUM_SEG          (VM_ROM_SIZE / SEG_SIZE)

#define VM_RAM_BASE             (0x02000000)
#define VM_RAM_SIZE             (1048576 * 3)
#define VM_RAM_SEG              (VM_RAM_BASE >> 20)
#define VM_RAM_NUM_SEG          (VM_RAM_SIZE / SEG_SIZE)

#define VM_SYS_ROM_BASE         (0x03000000)
#define VM_SYS_ROM_SIZE         (1048576 * 4)
#define VM_SYS_ROM_SEG          (VM_SYS_ROM_BASE >> 20)
#define VM_SYS_ROM_NUM_SEG      (VM_SYS_ROM_SIZE / SEG_SIZE)

#define SIZE_SWAPAREA_MB        (VM_RAM_SIZE / 1048576)
#define PAGES_SWAPFILE          (SIZE_SWAPAREA_MB * 1048576 / PAGE_SIZE)

#define VM_CACHE_ENABLE         (true)
#define VM_BUFFER_ENABLE        (true)

#define TOTAL_VM_SEG            ((VM_SYS_ROM_SIZE + VM_ROM_SIZE + VM_RAM_SIZE) / SEG_SIZE)

#define CPU_DIVIDE_NORMAL       1
#define CPU_DIVIDE_PWRSAVE      3
#define CPU_DIVIDE_IDLE_INTIAL  10

/*
 * Flash is divided in sectors of size 2K; a block is 64 sectors (128K).
 * Flash spans blocks 0..1023 (pages 0..65535).
 * edb writes pages 16 by 16 (32K).
 */
#define FLASH_LOADER_BLOCK      22  /* page 22*64 = 1408 (*2K) */
#define FLASH_CONFIG_BLOCK      23
#define FLASH_SYSTEM_BLOCK      31  /* page 31*64 = 1984 (*2K) */
#define FLASH_DATA_BLOCK        160 /* page 10240 (*2K), also named DATA_START_BLOCK */

#define FLASH_FTL_DATA_SECTOR   4096 /* 8MB Start */

#define MSC_CONF_OSLOADER_EDB   0
#define MSC_CONF_SYS_DATA       1

#define VM_STATUS_SUSPEND       1
#define VM_STATUS_RUNNING       2
#define VM_STATUS_UNCONSCIOUS   3

#endif /* __SYSTEM_CONFIG_H__ */
