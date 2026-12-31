#include <stddef.h>
#include <stdint.h>

#include "mapList.h"

static MapList_t s_maplist[MAPLIST_MAX_ENTRIES];
static uint32_t s_maplist_cnt = 0U;

void mapListInit(void)
{
    s_maplist_cnt = 0U;
}

uint32_t mapList_AddPartitionMap(int part, uint32_t perm, uint32_t VMemStartAddr, uint32_t PartStartSector, uint32_t memSize)
{
    if ((memSize == 0U) || (s_maplist_cnt >= MAPLIST_MAX_ENTRIES)) {
        return 1U;
    }

    /* Reject address range wrap-around */
    if ((VMemStartAddr + (memSize - 1U)) < VMemStartAddr) {
        return 1U;
    }

    MapList_t *entry = &s_maplist[s_maplist_cnt++];
    entry->memSize = memSize;
    entry->part = part;
    entry->PartStartSector = PartStartSector;
    entry->perm = perm;
    entry->VMemStartAddr = VMemStartAddr;

    return 0U;
}

MapList_t *mapList_findVirtAddrInWhichMap(uint32_t Addr)
{
    for (uint32_t i = 0U; i < s_maplist_cnt; i++) {
        MapList_t *entry = &s_maplist[i];
        if ((entry->memSize > 0U) &&
            (Addr >= entry->VMemStartAddr) &&
            ((Addr - entry->VMemStartAddr) < entry->memSize)) {
            return entry;
        }
    }
    return NULL;
}
