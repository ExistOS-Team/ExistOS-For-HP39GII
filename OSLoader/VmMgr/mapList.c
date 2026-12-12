#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "FreeRTOS.h"

#include "mapList.h"
#include "../debug.h"

static MapList_t *s_maplist = NULL;

void mapListInit(void)
{
    MapList_t *cur = s_maplist;
    while (cur != NULL) {
        MapList_t *next = cur->next;
        vPortFree(cur);
        cur = next;
    }
    s_maplist = NULL;
}

uint32_t mapList_AddPartitionMap(int part, uint32_t perm, uint32_t VMemStartAddr, uint32_t PartStartSector, uint32_t memSize)
{
    if (memSize == 0U) {
        return 1U;
    }

    /* Reject address range wrap-around */
    if ((VMemStartAddr + (memSize - 1U)) < VMemStartAddr) {
        return 1U;
    }

    MapList_t *tmp = (MapList_t *)pvPortMalloc(sizeof(MapList_t));
    if (tmp == NULL) {
        return 1U;
    }

    tmp->next = NULL;
    tmp->memSize = memSize;
    tmp->part = part;
    tmp->PartStartSector = PartStartSector;
    tmp->perm = perm;
    tmp->VMemStartAddr = VMemStartAddr;

    if (s_maplist == NULL) {
        s_maplist = tmp;
    } else {
        MapList_t *chain = s_maplist;
        while (chain->next != NULL) {
            chain = chain->next;
        }
        chain->next = tmp;
    }

    return 0U;
}

MapList_t *mapList_findVirtAddrInWhichMap(uint32_t Addr)
{
    MapList_t *chain = s_maplist;
    while (chain != NULL) {
        if ((chain->memSize > 0U) &&
            (Addr >= chain->VMemStartAddr) &&
            ((Addr - chain->VMemStartAddr) < chain->memSize)) {
            return chain;
        }
        chain = chain->next;
    }
    return NULL;
}
