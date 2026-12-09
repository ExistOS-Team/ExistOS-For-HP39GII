#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "stmp37xxNandConf.h"

#include "mtd_up.h"

static const uint8_t LDLB2[144] = {
	0x03, 0x02, 0x01, 0x00, 0x0B, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0x06, 0x00, 0x00, 0x00, 
	0x2A, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x50, 0x00, 0x00, 0x00, 0x31, 0x00, 0x00, 0x00, 
	0x00, 0x00, 0x00, 0x00, 0x16, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x60, 0x00, 0x00, 0x00, 
	0x31, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x47, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 
	0x70, 0x00, 0x00, 0x00, 0x31, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x78, 0x00, 0x00, 0x00, 
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x47, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
	0xA9, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 
	0x00, 0x00, 0x00, 0x00, 0xF0, 0x03, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 
	0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF8, 0x03, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF
};

#define BOOT_META_VERIFY_CHUNK (256U)

typedef struct {
    const mtdInfo_t *info;
    uint8_t *page;
    uint8_t *meta;
    uint8_t *readback;
    size_t readbackSize;
} BootMetadataBuffers;

static int writeMetadata(const BootMetadataBuffers *buffers, uint32_t block,
                         uint32_t pageOffset)
{
    const mtdInfo_t *info = buffers->info;
    uint32_t page = block * info->PagesPerBlock + pageOffset;

    /* Page zero starts a new block. LDLB2 shares the LDLB block. */
    if ((pageOffset == 0 && MTD_ErasePhyBlock(block) != 0) ||
        MTD_WritePhyPageWithMeta(page, info->MetaSize_B, buffers->page, buffers->meta) != 0) {
        printf("Boot metadata write failed at page %lu\n", (unsigned long)page);
        return -1;
    }

    for (uint32_t offset = 0; offset < info->PageSize_B; offset += (uint32_t)buffers->readbackSize) {
        uint32_t chunk = info->PageSize_B - offset;
        if (chunk > (uint32_t)buffers->readbackSize) {
            chunk = (uint32_t)buffers->readbackSize;
        }
        if (MTD_ReadPhyPage(page, offset, chunk, buffers->readback) != 0 ||
            memcmp(buffers->readback, buffers->page + offset, chunk) != 0) {
            printf("Boot metadata page verify failed at page %lu\n", (unsigned long)page);
            return -1;
        }
    }

    if (MTD_ReadPhyPageMeta(page, info->MetaSize_B, buffers->readback) != 0 ||
        memcmp(buffers->readback, buffers->meta, info->MetaSize_B) != 0) {
        printf("Boot metadata aux verify failed at page %lu\n", (unsigned long)page);
        return -1;
    }
    return 0;
}

static void prepareMetadata(const BootMetadataBuffers *buffers, uint8_t fill)
{
    memset(buffers->page, fill, buffers->info->PageSize_B);
    memset(buffers->meta, 0xff, buffers->info->MetaSize_B);
    memcpy(buffers->meta + 2, "BCB ", 4);
}

static int mkNCB(const BootMetadataBuffers *buffers, uint32_t block)
{
    prepareMetadata(buffers, 0xff);

    NAND_Control_Block *NCB = (NAND_Control_Block *)buffers->page;

    NCB->m_u32Fingerprint1 = 0x504D5453;
    NCB->NAND_Timing.m_u8DataSetup = 0x10;
    NCB->NAND_Timing.m_u8DataHold = 0x0C;
    NCB->NAND_Timing.m_u8AddressSetup = 0x14;
    NCB->NAND_Timing.m_u8DSAMPLE_TIME = 0x06;
    NCB->m_u32DataPageSize = 0x800;
    NCB->m_u32TotalPageSize = 0x840;
    NCB->m_u32SectorsPerBlock = 0x40;
    NCB->m_u32SectorInPageMask = 0;
    NCB->m_u32SectorToPageShift = 0;
    NCB->m_u32NumberOfNANDs = 1;

    NCB->m_u32Fingerprint2 = 0x2042434E;

    NCB->m_u32NumRowBytes = 2;
    NCB->m_u32NumColumnBytes = 2;
    NCB->m_u32TotalInternalDie = 1;
    NCB->m_u32InternalPlanesPerDie = 1;
    NCB->m_u32CellType = 2;
    NCB->m_u32ECCType = 0;
    NCB->m_u32Read1stCode = 0x00;
    NCB->m_u32Read2ndCode = 0x30;
    NCB->m_u32Fingerprint3 = 0x4E494252;

    return writeMetadata(buffers, block, 0);
}

static int mkDBBT(const BootMetadataBuffers *buffers, uint32_t block)
{
    prepareMetadata(buffers, 0);

    DiscoveredBadBlockTable_t *DBBT = (DiscoveredBadBlockTable_t *)buffers->page;

    DBBT->m_u32Fingerprint1 = 0x504D5453;
    DBBT->m_u32Number2KPagesBB_NAND0 = 1;
    DBBT->m_u32Number2KPagesBB_NAND1 = 1;
    DBBT->m_u32Number2KPagesBB_NAND2 = 1;
    DBBT->m_u32Number2KPagesBB_NAND3 = 1;

    DBBT->m_u32Fingerprint2 = 0x54424244;
    DBBT->m_u32Fingerprint3 = 0x44494252;

    memset(buffers->meta + 2, 0, 6);
    return writeMetadata(buffers, block, 0);
}

static int mkLDLB(const BootMetadataBuffers *buffers, uint32_t block, uint32_t fwPageOffset,
                  uint32_t fwPageTotal, uint32_t DBBT1_page, uint32_t DBBT2_page)
{
    prepareMetadata(buffers, 0xff);

    LogicalDriveLayoutBlock_t *LDLB = (LogicalDriveLayoutBlock_t *)buffers->page;

    LDLB->m_u32Fingerprint1 = 0x504D5453;
    LDLB->LDLB_Version.m_u16Major = 1;
    LDLB->LDLB_Version.m_u16Minor = 0;
    LDLB->LDLB_Version.m_u16Sub = 0;

    LDLB->m_u32Fingerprint2 = 0x424C444C;
    LDLB->m_u32Firmware_startingNAND = 0;
    LDLB->m_u32Firmware_startingSector = fwPageOffset;
    LDLB->m_u32Firmware_sectorStride = 0;
    LDLB->m_u32SectorsInFirmware = fwPageTotal;

    LDLB->m_u32Firmware_StartingNAND2 = 0;
    LDLB->m_u32Firmware_StartingSector2 = fwPageOffset;
    LDLB->m_u32Firmware_SectorStride2 = 0;
    LDLB->m_u32SectorsInFirmware2 = fwPageTotal;

    LDLB->FirmwareVersion.m_u16Major = 1;
    LDLB->FirmwareVersion.m_u16Minor = 0;
    LDLB->FirmwareVersion.m_u16Sub = 0;

    LDLB->m_u32DiscoveredBBTableSector = DBBT1_page;
    LDLB->m_u32DiscoveredBBTableSector2 = DBBT2_page;

    LDLB->m_u32Fingerprint3 = 0x4C494252;

    return writeMetadata(buffers, block, 0);
}

static int restoreLDLB2(const BootMetadataBuffers *buffers, uint32_t block)
{
    prepareMetadata(buffers, 0xff);
    memcpy(buffers->page, LDLB2, sizeof(LDLB2));
    return writeMetadata(buffers, block, 1);
}

int mkSTMPNandStructure(uint32_t startBlock, uint32_t pages)
{
    const mtdInfo_t *info = MTD_getDeviceInfo();
    if (!MTD_isDeviceInited() || info == NULL || info->PageSize_B != 2048U ||
        info->PagesPerBlock != 64U || info->MetaSize_B != 19U ||
        startBlock <= 19U || startBlock >= info->Blocks ||
        pages == 0U || pages > (info->Blocks - startBlock) * info->PagesPerBlock) {
        return -1;
    }

    uint8_t *storage = malloc(info->PageSize_B + BOOT_META_VERIFY_CHUNK + info->MetaSize_B);
    if (storage == NULL) {
        return -1;
    }
    BootMetadataBuffers buffers = {
        .info = info,
        .page = storage,
        .meta = storage + info->PageSize_B + BOOT_META_VERIFY_CHUNK,
        .readback = storage + info->PageSize_B,
        .readbackSize = BOOT_META_VERIFY_CHUNK,
    };

    /* Verify the backup copy before touching the primary copy. */
    static const struct {
        uint32_t ncb;
        uint32_t ldlb;
        uint32_t dbbt;
    } copies[] = {{4, 12, 19}, {0, 8, 16}};

    int ret = 0;
    for (size_t i = 0; i < sizeof(copies) / sizeof(copies[0]); ++i) {
        if (mkDBBT(&buffers, copies[i].dbbt) != 0 ||
            mkLDLB(&buffers, copies[i].ldlb, startBlock * info->PagesPerBlock, pages,
                   16U * info->PagesPerBlock, 19U * info->PagesPerBlock) != 0 ||
            restoreLDLB2(&buffers, copies[i].ldlb) != 0 ||
            mkNCB(&buffers, copies[i].ncb) != 0) {
            ret = -1;
            break;
        }
    }

    free(storage);
    return ret;
}
