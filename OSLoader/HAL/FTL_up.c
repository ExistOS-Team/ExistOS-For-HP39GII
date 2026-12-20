#include "FTL_up.h"
#include "../debug.h"
#include "mtd_up.h"

static mtdInfo_t *pMtdinfo;

static uint8_t PageBuffer[2048] __attribute__((aligned(32)));
//static uint8_t CopyBuffer[2048] __attribute__((aligned(4)));

static struct dhara_nand nandDevice;
static struct dhara_map FTLmap;
#if defined(HP39_FTL_META)
/* Only the single FTL worker calls the private map. Never cache during
 * recovery, synchronization, writes (including GC), trim or clear. */
static bool reading_sector;
#endif
//#define PR_FTL_TIMING_STATUS
#ifdef PR_FTL_TIMING_STATUS
#include "regsdigctl.h"
static uint32_t ftl_rdt;
static uint32_t ftl_wrt;
#endif

PartitionInfo_t *PartitionInfo;

static int _log2(int x) // log2(x)
{
    int res = 0;
    int r = x;
    while (r > 1) {
        r = r / 2;
        ++res;
    }
    return res;
}

int dhara_nand_is_bad(const struct dhara_nand *n, dhara_block_t b) {
    uint8_t meta_buf[4];
    uint32_t meta_val = 0;
    int ret;
    (void)n;

    ret = MTD_ReadPhyPageMeta((DATA_START_BLOCK + b) * pMtdinfo->PagesPerBlock,
                              sizeof(meta_buf), meta_buf);
    if (ret < 0) {
        printf("Found BAD Block (ECC/IO err):%lu\n", (unsigned long)(DATA_START_BLOCK + b));
        return 1;
    }

    memcpy(&meta_val, meta_buf, sizeof(meta_val));
    if (meta_val == DATA_BLOCK) {
        return 0;
    }

    if (meta_buf[0] != 0xFF) {
        printf("Found BAD Block:%lu\n", (unsigned long)(DATA_START_BLOCK + b));
        return 1;
    }

    return 0;
}

void dhara_nand_mark_bad(const struct dhara_nand *n, dhara_block_t b) {
    uint32_t page_size = pMtdinfo->PageSize_B;
    uint32_t meta_size = pMtdinfo->MetaSize_B;
    uint32_t bad_marker = BAD_BLOCK;
    uint8_t *tempbuf;
    uint8_t *tempmeta;
    (void)n;

    printf("MARK BAD BLOCK:%lu\n", (unsigned long)(DATA_START_BLOCK + b));
    tempbuf = pvPortMalloc(page_size);
    if (tempbuf == NULL) {
        return;
    }
    tempmeta = pvPortMalloc(meta_size);
    if (tempmeta == NULL) {
        vPortFree(tempbuf);
        return;
    }

    memset(tempbuf, 0x00, page_size);
    memset(tempmeta, 0x00, meta_size);
    memcpy(tempmeta, &bad_marker, sizeof(bad_marker));

    /* Erase block first before programming bad-block marker on page 0 */
    (void)MTD_ErasePhyBlock(DATA_START_BLOCK + b);
    (void)MTD_WritePhyPageWithMeta(
        (DATA_START_BLOCK + b) * pMtdinfo->PagesPerBlock,
        meta_size,
        tempbuf,
        tempmeta);

    vPortFree(tempbuf);
    vPortFree(tempmeta);
}

int dhara_nand_erase(const struct dhara_nand *n, dhara_block_t b,
                     dhara_error_t *err) {
    int ret;
    (void)n;

    ret = MTD_ErasePhyBlock(DATA_START_BLOCK + b);
    dhara_set_error(err, DHARA_E_NONE);
    if (ret != 0) {
        dhara_set_error(err, DHARA_E_BAD_BLOCK);
        printf("ERASE ERR\n");
        return -1;
    }
    return 0;
}

int dhara_nand_prog(const struct dhara_nand *n, dhara_page_t p,
                    const uint8_t *data,
                    dhara_error_t *err) {
    int ret;
    uint32_t metadata = DATA_BLOCK;
    (void)n;

    ret = MTD_WritePhyPageWithMeta(
        p + (DATA_START_BLOCK * pMtdinfo->PagesPerBlock),
        sizeof(metadata),
        (uint8_t *)data,
        (uint8_t *)&metadata);

    dhara_set_error(err, DHARA_E_NONE);
    if (ret != 0) {
        dhara_set_error(err, DHARA_E_BAD_BLOCK);
        printf("PROG ERR\n");
        return -1;
    }

    return 0;
}

int dhara_nand_is_free(const struct dhara_nand *n, dhara_page_t p) {
    int ret;
    ret = MTD_ReadPhyPage(p + (DATA_START_BLOCK * pMtdinfo->PagesPerBlock),
                          0, (1U << n->log2_page_size), NULL);
    return (ret == 1);
}

int dhara_nand_read(const struct dhara_nand *n, dhara_page_t p,
                    size_t offset, size_t length,
                    uint8_t *data,
                    dhara_error_t *err) {
    int ret;
    (void)n;

#if defined(HP39_FTL_META)
    if (reading_sector && length == DHARA_META_SIZE) {
        ret = MTD_ReadFtlMeta(p + DATA_START_BLOCK * pMtdinfo->PagesPerBlock, offset, data);
    } else
#endif
    {
        ret = MTD_ReadPhyPage(p + DATA_START_BLOCK * pMtdinfo->PagesPerBlock,
                              offset, length, data);
    }

    dhara_set_error(err, DHARA_E_NONE);
    if (ret < 0) {
        dhara_set_error(err, DHARA_E_ECC);
        printf("READ ERR\n");
        return -1;
    }
    return 0;
}

int dhara_nand_copy(const struct dhara_nand *n,
                    dhara_page_t src, dhara_page_t dst,
                    dhara_error_t *err) {
    int ret;
    uint32_t metadata = DATA_BLOCK;
    uint8_t *CopyBuffer;
    (void)n;

    dhara_set_error(err, DHARA_E_NONE);

    CopyBuffer = pvPortMalloc(pMtdinfo->PageSize_B);
    if (CopyBuffer == NULL) {
        dhara_set_error(err, DHARA_E_ECC);
        return -1;
    }

    ret = MTD_ReadPhyPage(src + (DATA_START_BLOCK * pMtdinfo->PagesPerBlock),
                          0, pMtdinfo->PageSize_B, CopyBuffer);
    if (ret < 0) {
        vPortFree(CopyBuffer);
        dhara_set_error(err, DHARA_E_ECC);
        printf("COPY RD ERR\n");
        return -1;
    }

    ret = MTD_WritePhyPageWithMeta(
        dst + (DATA_START_BLOCK * pMtdinfo->PagesPerBlock),
        sizeof(metadata),
        CopyBuffer,
        (uint8_t *)&metadata);

    vPortFree(CopyBuffer);

    if (ret != 0) {
        dhara_set_error(err, DHARA_E_BAD_BLOCK);
        printf("COPY WR ERR\n");
        return -1;
    }

    return 0;
}

//===================================================================================

static QueueHandle_t FTL_Operates_Queue;
// static EventGroupHandle_t FTLLockEventGroup;

// static int32_t FTLStatusBuf[32];
// static int32_t pFTLStatus = 0;

// static int32_t FTLLockBit = 0;

static volatile bool inited = false;

static uint32_t max_ftl_pages;

static FTL_Operates curOpa;

bool FTL_inited() {
    return inited;
}

char *testdat;

void FTL_ClearAllSector() {
    FTL_Operates newOpa = {0};
    uint32_t retVal = 0;

    if (!FTL_inited()) {
        return;
    }

    newOpa.opa = FTL_CLEAR_ALL;
    newOpa.task = xTaskGetCurrentTaskHandle();
    xTaskNotifyStateClear(NULL);
    xQueueSend(FTL_Operates_Queue, &newOpa, portMAX_DELAY);
    xTaskNotifyWait(0, 0xFFFFFFFF, &retVal, portMAX_DELAY);
}

int FTL_MapInit() {
    dhara_error_t err;
    int ret;
    dhara_map_init(&FTLmap, &nandDevice, PageBuffer, GC_RATIO);
    err = DHARA_E_NONE;
    ret = dhara_map_resume(&FTLmap, &err);
    INFO("Resume FTL: %d\n", ret);

    max_ftl_pages = dhara_map_capacity(&FTLmap);
    INFO("FTL capacity %lu/%lu (%lu K/ %lu K)\n",
         (unsigned long)dhara_map_size(&FTLmap),
         (unsigned long)max_ftl_pages,
         (unsigned long)(dhara_map_size(&FTLmap) * pMtdinfo->PageSize_B / 1024),
         (unsigned long)(dhara_map_capacity(&FTLmap) * pMtdinfo->PageSize_B / 1024));

    return ret;
}

int FTL_init() {
    int ret;

    FTL_Operates_Queue = xQueueCreate(8, sizeof(FTL_Operates));
    if (FTL_Operates_Queue == NULL) {
        return -1;
    }

    while (!MTD_isDeviceInited()) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    pMtdinfo = MTD_getDeviceInfo();
    if (pMtdinfo == NULL || pMtdinfo->Blocks <= DATA_START_BLOCK ||
        pMtdinfo->PageSize_B == 0 || pMtdinfo->PagesPerBlock == 0) {
        return -1;
    }

    nandDevice.num_blocks = pMtdinfo->Blocks - DATA_START_BLOCK;
    nandDevice.log2_page_size = _log2(pMtdinfo->PageSize_B);
    nandDevice.log2_ppb = _log2(pMtdinfo->PagesPerBlock);

    INFO("FTL num_blocks:%u\n", nandDevice.num_blocks);
    INFO("FTL log2_page_size:%u\n", nandDevice.log2_page_size);
    INFO("FTL log2_ppb:%u\n", nandDevice.log2_ppb);

    ret = FTL_MapInit();

    inited = true;

    return ret;
}

/* A timeout cannot revoke a buffer already owned by the worker. Slot 0
 * leases the single LLAPI staging page through completion. Slots 1..9
 * cover a full queue and one executing bufferless barrier/trim. Other
 * clients (VM, MSC) retain their synchronous, borrowed-buffer contract. */
typedef struct {
    TaskHandle_t waiter;
    bool busy;
    bool done;
    int16_t result; /* Dhara returns 0 or -1 */
} FtlReply;
static volatile FtlReply replies[10];
static volatile uint8_t outstanding_timeouts;
static uint8_t api_page[2048] __attribute__((aligned(4)));

static int bounded_request(FTL_OPAS op, uint32_t sector, uint8_t *data)
{
    const bool page = op == FTL_SECTOR_READ || op == FTL_SECTOR_WRITE;
    TaskHandle_t self = xTaskGetCurrentTaskHandle();
    unsigned i = page ? 0 : 1;
    taskENTER_CRITICAL();
    while (i < 10 && replies[i].busy && !page) ++i;
    if (outstanding_timeouts || i == 10 || replies[i].busy) {
        taskEXIT_CRITICAL();
        return -1;
    }
    volatile FtlReply *reply = &replies[i];
    reply->busy = true;
    reply->done = false;
    reply->waiter = self;
    taskEXIT_CRITICAL();

    if (op == FTL_SECTOR_WRITE) memcpy(api_page, data, sizeof(api_page));
    /* NULL task tags a ticket. The worker decodes num before doing I/O. */
    FTL_Operates req = {.opa = op, .sector = sector, .num = i,
                        .buf = page ? api_page : NULL, .task = NULL};
    xTaskNotifyStateClear(NULL);
    int result = -1;
    if (xQueueSend(FTL_Operates_Queue, &req, pdMS_TO_TICKS(250)) == pdPASS) {
        uint32_t wake;
        (void)xTaskNotifyWait(0, UINT32_MAX, &wake, pdMS_TO_TICKS(5000));
        taskENTER_CRITICAL();
        if (!reply->done) {
            ++outstanding_timeouts;
            reply->waiter = NULL; /* worker owns release; never notify a later call */
            taskEXIT_CRITICAL();
            return -1;
        }
        result = reply->result;
        taskEXIT_CRITICAL();
        if (!result && op == FTL_SECTOR_READ) memcpy(data, api_page, sizeof(api_page));
    }
    taskENTER_CRITICAL();
    reply->busy = false;
    taskEXIT_CRITICAL();
    return result;
}

int FTL_ApiPage(bool write, uint32_t sector, uint8_t *data)
{
    if (!FTL_inited() || !data || sector >= max_ftl_pages ||
        pMtdinfo->PageSize_B != sizeof(api_page)) return -1;
    return bounded_request(write ? FTL_SECTOR_WRITE : FTL_SECTOR_READ, sector, data);
}

static void complete_request(volatile FtlReply *reply, int result)
{
    if (!reply) {
        xTaskNotify(curOpa.task, (uint32_t)result, eSetValueWithOverwrite);
        return;
    }
    taskENTER_CRITICAL();
    if (reply->waiter) {
        reply->result = result;
        reply->done = true;
        xTaskNotify(reply->waiter, (uint32_t)result, eSetValueWithOverwrite);
    } else {
        --outstanding_timeouts;
        reply->busy = false;
    }
    taskEXIT_CRITICAL();
}

void FTL_task() {
    dhara_error_t err;
    int ret = 0;

    while (FTL_Operates_Queue == NULL) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    while (1) {
        if (xQueueReceive(FTL_Operates_Queue, &curOpa, portMAX_DELAY) == pdTRUE) {
            ret = 0;
            err = DHARA_E_NONE;

            volatile FtlReply *reply = NULL;
            if (!curOpa.task) {
                if (curOpa.num >= 10) continue;
                reply = &replies[curOpa.num];
                curOpa.num = 1;
            }
            switch (curOpa.opa) {
            case FTL_SECTOR_READ:
                for (uint32_t i = 0; i < curOpa.num; i++) {
                    #ifdef PR_FTL_TIMING_STATUS
                    ftl_rdt = HW_DIGCTL_MICROSECONDS_RD();
                    #endif
#if defined(HP39_FTL_META)
                    reading_sector = true;
#endif
                    ret = dhara_map_read(&FTLmap, curOpa.sector++, curOpa.buf, &err);
#if defined(HP39_FTL_META)
                    reading_sector = false;
#endif
                    #ifdef PR_FTL_TIMING_STATUS
                    INFO("frd=%ld\n", HW_DIGCTL_MICROSECONDS_RD() - ftl_rdt);
                    #endif
                    curOpa.buf += pMtdinfo->PageSize_B;
                    if (ret) {
                        FTL_WARN("FTL READ FAIL:%d,%s\n", ret, dhara_strerror(err));
                        break;
                    }
                }
                complete_request(reply, ret);
                break;

            case FTL_SECTOR_WRITE:
                for (uint32_t i = 0; i < curOpa.num; i++) {
                    #ifdef PR_FTL_TIMING_STATUS
                    ftl_wrt = HW_DIGCTL_MICROSECONDS_RD();
                    #endif
                    ret = dhara_map_write(&FTLmap, curOpa.sector++, curOpa.buf, &err);
                    #ifdef PR_FTL_TIMING_STATUS
                    INFO("fwr=%ld\n", HW_DIGCTL_MICROSECONDS_RD() - ftl_wrt);
                    #endif
                    curOpa.buf += pMtdinfo->PageSize_B;
                    if (ret) {
                        FTL_WARN("FTL WRITE FAIL:%d,%s\n", ret, dhara_strerror(err));
                        break;
                    }
                }
                complete_request(reply, ret);
                break;

            case FTL_SECTOR_TRIM:
                ret = dhara_map_trim(&FTLmap, curOpa.sector, &err);
                complete_request(reply, ret);
                break;

            case FTL_SYNC:
                ret = dhara_map_sync(&FTLmap, &err);
                if (ret) {
                    FTL_WARN("FTL SYNC FAIL:%d,%s\n", ret, dhara_strerror(err));
                }
                complete_request(reply, ret);
                break;

            case FTL_CLEAR_ALL:
                dhara_map_clear(&FTLmap);
                xTaskNotify(curOpa.task, 0, eSetValueWithOverwrite);
                break;

            default:
                if (curOpa.task != NULL) {
                    xTaskNotify(curOpa.task, (uint32_t)-1, eSetValueWithOverwrite);
                }
                break;
            }
        }
    }
}

int FTL_GetSectorCount() {
    if (!FTL_inited()) {
        return 0;
    }
    return (int)dhara_map_capacity(&FTLmap);
}

int FTL_GetSectorSize() {
    if (!FTL_inited() || pMtdinfo == NULL) {
        return 0;
    }
    return (int)pMtdinfo->PageSize_B;
}

int FTL_ReadSector(uint32_t sector, uint32_t num, uint8_t *buf) {
    FTL_Operates newOpa = {0};
    int retVal = -1;
    uint32_t cap;

    if (!FTL_inited()) {
        INFO("FTL Not Inited.\n");
        return -1;
    }

    cap = dhara_map_capacity(&FTLmap);
    if (buf == NULL || sector > cap || num > cap - sector) {
        INFO("FTL read out of range: sector=%lu, num=%lu, cap=%lu\n",
             (unsigned long)sector, (unsigned long)num, (unsigned long)cap);
        return -1;
    }

    if (num == 0) {
        return 0;
    }

    newOpa.opa = FTL_SECTOR_READ;
    newOpa.sector = sector;
    newOpa.num = num;
    newOpa.buf = buf;
    newOpa.task = xTaskGetCurrentTaskHandle();
    xTaskNotifyStateClear(NULL);
    xQueueSend(FTL_Operates_Queue, &newOpa, portMAX_DELAY);

    xTaskNotifyWait(0, 0xFFFFFFFF, (uint32_t *)&retVal, portMAX_DELAY);

    return retVal;
}

int FTL_WriteSector(uint32_t sector, uint32_t num, uint8_t *buf) {
    FTL_Operates newOpa = {0};
    int retVal = -1;
    uint32_t cap;

    if (!FTL_inited()) {
        return -1;
    }

    cap = dhara_map_capacity(&FTLmap);
    if (buf == NULL || sector > cap || num > cap - sector) {
        return -1;
    }

    if (num == 0) {
        return 0;
    }

    newOpa.opa = FTL_SECTOR_WRITE;
    newOpa.sector = sector;
    newOpa.num = num;
    newOpa.buf = buf;
    newOpa.task = xTaskGetCurrentTaskHandle();
    xTaskNotifyStateClear(NULL);
    xQueueSend(FTL_Operates_Queue, &newOpa, portMAX_DELAY);

    xTaskNotifyWait(0, 0xFFFFFFFF, (uint32_t *)&retVal, portMAX_DELAY);

    return retVal;
}

int FTL_TrimSector(uint32_t sector) {
    if (!FTL_inited() || sector >= max_ftl_pages) return -1;
    return bounded_request(FTL_SECTOR_TRIM, sector, NULL);
}

int FTL_Sync(void) {
    if (!FTL_inited()) return -1;
    return bounded_request(FTL_SYNC, 0, NULL);
}

PartitionInfo_t *FTL_GetPartitionInfo() {
    return PartitionInfo;
}

/*
bool FTL_ScanPartition()
{
  uint8_t *buf;
  uint32_t SectorStart[4];
  uint32_t Sectors[4];

    if(PartitionInfo == NULL){
        PartitionInfo = pvPortMalloc(sizeof(PartitionInfo_t));
      }
    memset(PartitionInfo, 0, sizeof(PartitionInfo_t));
  buf = pvPortMalloc(FTL_GetSectorSize());
  FTL_ReadSector(0, 1, buf);

  if((buf[0x1FE] != 0x55) || (buf[0x1FF] != 0xAA)){
    return false;
  }

  for(int i = 0; i < 4 ; i++){
    memcpy(&SectorStart[i],(void *) (((uint32_t)&buf[0x1c6]) + 0x10 * i)  , 4);
    memcpy(&Sectors[i],(void *) (((uint32_t)&buf[0x1ca]) + 0x10 * i)  , 4);
  }
  for(int i = 0; i < 4 ; i++){
    if((SectorStart[i] < FTL_GetSectorCount()) && (Sectors[i] > 0)){
      INFO("DISK PART[%d], Start Sector:%u, Size:%ld\n",i,SectorStart[i], Sectors[i] * FTL_GetSectorSize());
      PartitionInfo->Partitions++;
      PartitionInfo->Sectors[i] = Sectors[i];
      PartitionInfo->SectorStart[i] = SectorStart[i];
    }
  }

  if(PartitionInfo->Partitions > 1){
    return true;
  }
  return false;
}
*/
