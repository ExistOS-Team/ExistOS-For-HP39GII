#include <string.h>
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include "FreeRTOS.h"
#include "task.h"

#include "VROMLoader.h"

static VROMMapInfo_t *vmmap_list = NULL;

extern bool g_system_in_emulator;

void VROMLoader_Initialize(void) {
    printf("Running in Emulator:%d\n", g_system_in_emulator ? 1 : 0);
}

static int VROMMapCheck(uint32_t memAddress, uint32_t mapSize) {
    if (mapSize == 0U || (UINT32_MAX - memAddress) < mapSize) {
        return 1;
    }

    uint32_t req_end = memAddress + mapSize;
    VROMMapInfo_t *map = vmmap_list;
    while (map != NULL) {
        uint32_t map_end = map->map_vm_addr + map->map_size;
        if ((memAddress < map_end) && (map->map_vm_addr < req_end)) {
            return 1;
        }
        map = map->next;
    }
    return 0;
}

int VROMLoaderCreateFileMap(FIL *f, uint32_t inFileStart, uint32_t memAddress, uint32_t mapSize) {
    if (f == NULL || mapSize == 0U || (UINT32_MAX - memAddress) < mapSize) {
        return -1;
    }

    VROMMapInfo_t *node = (VROMMapInfo_t *)pvPortMalloc(sizeof(VROMMapInfo_t));
    if (node == NULL) {
        return -1;
    }
    memset(node, 0, sizeof(VROMMapInfo_t));
    node->map_f = f;
    node->map_file_start = inFileStart;
    node->map_vm_addr = memAddress;
    node->map_size = mapSize;
    node->next = NULL;

    taskENTER_CRITICAL();
    if (VROMMapCheck(memAddress, mapSize) != 0) {
        taskEXIT_CRITICAL();
        vPortFree(node);
        return -1;
    }

    if (vmmap_list == NULL) {
        vmmap_list = node;
    } else {
        VROMMapInfo_t *tail = vmmap_list;
        while (tail->next != NULL) {
            tail = tail->next;
        }
        tail->next = node;
    }
    taskEXIT_CRITICAL();

    if (g_system_in_emulator) {
        UINT br = 0;
        FRESULT fr = f_lseek(f, inFileStart);
        if (fr == FR_OK) {
            fr = f_read(f, (void *)memAddress, mapSize, &br);
        }
        if (fr == FR_OK && br < mapSize) {
            memset((uint8_t *)memAddress + br, 0, mapSize - br);
        }
        (void)f_lseek(f, 0);
        if (fr != FR_OK) {
            (void)VROMLoaderDeleteMap(memAddress);
            return -1;
        }
    }

    return 0;
}

static VROMMapInfo_t *findMappedMap(uint32_t addr) {
    VROMMapInfo_t *map = vmmap_list;
    while (map != NULL) {
        if ((addr >= map->map_vm_addr) && (addr < (map->map_vm_addr + map->map_size))) {
            return map;
        }
        map = map->next;
    }
    return NULL;
}

int VROMLoaderDeleteMap(uint32_t vaddr) {
    VROMMapInfo_t *to_free = NULL;

    taskENTER_CRITICAL();
    VROMMapInfo_t *map = vmmap_list;
    VROMMapInfo_t *prev = NULL;

    while (map != NULL) {
        if ((vaddr >= map->map_vm_addr) && (vaddr < (map->map_vm_addr + map->map_size))) {
            if (prev == NULL) {
                vmmap_list = map->next;
            } else {
                prev->next = map->next;
            }
            to_free = map;
            break;
        }
        prev = map;
        map = map->next;
    }
    taskEXIT_CRITICAL();

    if (to_free != NULL) {
        vPortFree(to_free);
        return 0;
    }
    return -1;
}

int VROMIRQLoad(uint32_t vaddr) {
    uint32_t page_base = vaddr & ~(MEM_PAGE_SIZE - 1U);
    VROMMapInfo_t *map = findMappedMap(page_base);
    if (map == NULL || map->map_f == NULL) {
        return -1;
    }

    uint32_t offset = page_base - map->map_vm_addr;
    uint32_t remaining = map->map_size - offset;
    UINT to_read = (remaining < MEM_PAGE_SIZE) ? (UINT)remaining : (UINT)MEM_PAGE_SIZE;
    UINT br = 0;

    FRESULT fr = f_lseek(map->map_f, map->map_file_start + offset);
    if (fr != FR_OK) {
        memset((uint8_t *)page_base, 0, MEM_PAGE_SIZE);
        return -1;
    }

    fr = f_read(map->map_f, (uint8_t *)page_base, to_read, &br);
    if (fr != FR_OK) {
        memset((uint8_t *)page_base, 0, MEM_PAGE_SIZE);
        return -1;
    }

    if (br < MEM_PAGE_SIZE) {
        memset((uint8_t *)page_base + br, 0, MEM_PAGE_SIZE - br);
    }

    return 0;
}
