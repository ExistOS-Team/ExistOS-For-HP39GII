#ifndef __VMMGR_H__
#define __VMMGR_H__

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>

#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"

#include "mmu.h"
#include "SystemConfig.h"

#define PERM_None                   (0U)
#define PERM_R                      (1U)
#define PERM_W                      (1U << 1)

#define FSR_DATA_UNALIGN            1U
#define FSR_DATA_ACCESS_UNMAP_DAB   2U
#define FSR_DATA_ACCESS_UNMAP_PAB   3U
#define FSR_DATA_WR_RDONLY          4U
#define FSR_INST_FETCH              5U
#define FSR_ZRAM_OOM                6U
#define FSR_SWAP_NOTENABLE          7U
#define FSR_NAND_IO_ERR             8U
#define FSR_ZRAM_CORRUPT            9U
#define FSR_UNKNOWN                 0xFU
#define FSR_UNDEF_INST              (0xFEU)

typedef struct pageFaultInfo_t {
    TaskHandle_t FaultTask;
    uint32_t FaultMemAddr;
    uint32_t FSR;
    uint32_t FaultPC;
} pageFaultInfo_t;

extern QueueHandle_t PageFaultQueue;
extern volatile bool g_vm_in_pagefault;

extern void VM_Unconscious(TaskHandle_t task, const char *res, uint32_t address, uint32_t FSR);

void vmMgr_init(void);
void vmMgr_task(void);
#ifdef HP39_ABT_SOFT
bool vm_try_abt_vrom(uint32_t address);
#endif
bool vmMgrInited(void);
void vmMgr_mapSwap(void);

uint32_t vmMgr_LoadPageGetPAddr(uint32_t vaddr);
uint8_t *VMMGR_GetCacheAddress(void);
bool vmMgr_CheckAddrVaild(uint32_t addr);
bool vmMgr_checkAddressValid(uint32_t address, uint32_t perm);
bool vmMgr_checkUserRangeValid(uint32_t addr, uint32_t len, uint32_t perm);
void vmMgr_ReleaseAllPage(void);

void zram_info(uint32_t *free, uint32_t *total);

#endif /* __VMMGR_H__ */
