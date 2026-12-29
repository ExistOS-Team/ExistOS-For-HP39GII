#include "SystemConfig.h"
#include "FreeRTOS.h"

#include "board_up.h"

#include "mtd_up.h"
#include "nand.h"
#include "../debug.h"

static QueueHandle_t MTD_Operates_Queue;
static SemaphoreHandle_t MTD_OpaDoneSem = NULL;

static mtdInfo_t mtdinfo;
static MTD_Operates curOpa;
static volatile bool deviceInited = false;

static volatile uint32_t ECCResult = 0;

static volatile bool mtd_opa_done = false;

uint32_t g_mtd_write_cnt = 0;
uint32_t g_mtd_read_cnt = 0;
uint32_t g_mtd_erase_cnt = 0;
uint32_t g_mtd_ecc_cnt = 0;
uint32_t g_mtd_ecc_fatal_cnt = 0;

uint32_t last_read_page = 0xFFFFFFFFU;
static int last_read_status = 0;

#if defined(HP39_FTL_META)
#include "journal.h"
/* Sole owner: MTD_Task, after dequeue. A hit never jumps a writer and
 * never changes the legacy page buffer. This is regular page payload,
 * not ECC/OOB or filesystem data. Zero can't name a metadata slice. */
enum { META_SLOTS = 7 };
static struct {
    uint32_t keys[META_SLOTS];
    unsigned next;
    uint8_t bytes[META_SLOTS][DHARA_META_SIZE];
} ftl_meta __attribute__((section(".ftl_meta_bss"), aligned(4)));

static void forget_meta(void)
{
    memset(ftl_meta.keys, 0, sizeof(ftl_meta.keys));
}

static uint32_t meta_key(const MTD_Operates *r)
{
    if (!r->needToMoveData || !r->buf || mtdinfo.PageSize_B != 2048U ||
        r->page > (UINT32_MAX >> 11) || r->len != DHARA_META_SIZE ||
        r->offset < DHARA_HEADER_SIZE + DHARA_COOKIE_SIZE ||
        r->offset > 2048U - DHARA_META_SIZE)
        return 0;
    return (r->page << 11) | r->offset;
}
#endif

void MTD_InterfaceInit()
{
    portMTDInterfaceInit();
}


uint8_t MTD_PageBuffer[2048] __attribute__((aligned(32)));

static bool uncorrectable_ecc(uint32_t result)
{
    return (result & 0xF) == 0xE || ((result >> 8) & 0xF) == 0xE ||
           ((result >> 16) & 0xF) == 0xE || ((result >> 24) & 0xF) == 0xE;
}

bool MTD_isDeviceInited()
{
    return deviceInited;
}

mtdInfo_t *MTD_getDeviceInfo()
{
    return &mtdinfo;
}

bool MTD_upOpaFin(uint32_t eccResult)
{
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    ECCResult = eccResult;
    mtd_opa_done = true;
    if (MTD_OpaDoneSem != NULL) {
        xSemaphoreGiveFromISR(MTD_OpaDoneSem, &xHigherPriorityTaskWoken);
        portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
    }
    return (xHigherPriorityTaskWoken != pdFALSE);
}

#if defined(HP39_MTD_READCOPY132)
/* Ordinary memory only; caller preserves memcpy non-overlap contract.
 * Word type may alias bytes; ARMv5 must see actual word alignment. */
typedef uint32_t mtd_alias_word __attribute__((may_alias));
static volatile uint8_t mtd_copy_enabled __attribute__((section(".data.mtd_copy_enabled"),used)) = HP39_MTD_COPY_BYTE;
static __attribute__((noinline)) void mtd_read_copy132(
    void *dst,const void *src,uint32_t length) {
    if(mtd_copy_enabled==1U && length==132U && (((uintptr_t)dst | (uintptr_t)src)&3U)==0U) {
        mtd_alias_word *d=dst;
        const mtd_alias_word *s=src;
        for(unsigned i=0;i<33U;i++)d[i]=s[i];
    } else {
        memcpy(dst,src,length);
    }
}
#define MTD_CACHE_COPY(d,s,n) mtd_read_copy132((d),(s),(n))
#define MTD_CLEAN_COPY(d,s,n,status) do { if((status)==0U) mtd_read_copy132((d),(s),(n)); else memcpy((d),(s),(n)); } while(0)
#else
#define MTD_CACHE_COPY(d,s,n) memcpy((d),(s),(n))
#define MTD_CLEAN_COPY(d,s,n,status) memcpy((d),(s),(n))
#endif

uint32_t retry_cnt;
void MTD_Task()
{
    while (MTD_Operates_Queue == NULL || MTD_OpaDoneSem == NULL) {
        vTaskDelay(1);
    }

    while (1) {

        if (xQueueReceive(MTD_Operates_Queue, &curOpa, portMAX_DELAY) == pdTRUE) {
#if defined(HP39_FTL_META)
            uint32_t key = 0;
            if (curOpa.opa == MTD_PHY_FTL_META) {
                curOpa.opa = MTD_PHY_READ;
                key = meta_key(&curOpa);
            } else if (curOpa.opa != MTD_PHY_READ || !curOpa.buf) {
                /* Includes raw mutations, verify, spare reads and probes. */
                forget_meta();
            }
#endif
            if ((curOpa.opa == MTD_PHY_READ) &&
                curOpa.needToMoveData &&
                (curOpa.buf != NULL) &&
                (last_read_page != 0xFFFFFFFFU) &&
                (last_read_page == curOpa.page)) {
                if (curOpa.offset < mtdinfo.PageSize_B) {
                    uint32_t copy_len = curOpa.len;
                    if (copy_len > (mtdinfo.PageSize_B - curOpa.offset)) {
                        copy_len = mtdinfo.PageSize_B - curOpa.offset;
                    }
                    if (copy_len > 0U) {
                        /* Last-page uses completed cached bytes; ECCResult can
                         * describe a different direct read. Do not use it here. */
                        MTD_CACHE_COPY(curOpa.buf,MTD_PageBuffer+curOpa.offset,copy_len);
                    }
                }
                xTaskNotify(curOpa.task, (uint32_t)last_read_status, eSetValueWithOverwrite);
                continue;
            }

#if defined(HP39_FTL_META)
            if (key) {
                unsigned i;
                for (i = 0; i < META_SLOTS; ++i)
                    if (ftl_meta.keys[i] == key) break;
                if (i != META_SLOTS) {
                    MTD_CACHE_COPY(curOpa.buf,ftl_meta.bytes[i],DHARA_META_SIZE);
                    xTaskNotify(curOpa.task, 0, eSetValueWithOverwrite);
                    continue;
                }
            }
#endif
            retry_cnt = 2;
retry:
            MTD_INFO("MTD REC OPA\n");
            mtd_opa_done = false;
            ECCResult = 0x0E0E0E0E;
            /* Drain any stale completion token before starting hardware op */
            (void)xSemaphoreTake(MTD_OpaDoneSem, 0);

            switch (curOpa.opa) {

            case MTD_FTL_BAD_MARKER: {
                last_read_page = 0xFFFFFFFFU;
                uint8_t *spare = portMTDGetMetaData();
                memset(MTD_PageBuffer, 0, mtdinfo.PageSize_B);
                memset(spare, 0, mtdinfo.MetaSize_B);
                memcpy(spare, &curOpa.offset, sizeof(curOpa.offset));
                portMTDWritePageMeta(curOpa.page, MTD_PageBuffer, spare);
                break;
            }
            case MTD_FTL_RELOCATE:
                /* The service owns this page exclusively until both phases
                 * finish. A direct normal read may have left an older tag. */
                last_read_page = 0xFFFFFFFFU;
                portMTDReadPage(curOpa.page, MTD_PageBuffer);
                break;

            case MTD_PHY_READ:

                MTD_INFO_READ("QUEUE READ, page:%lu, buf:%p, len:%lu, needMove:%d\n",
                              (unsigned long)curOpa.page, curOpa.buf, (unsigned long)curOpa.len, curOpa.needToMoveData);

                if (curOpa.needToMoveData) {
                    last_read_page = 0xFFFFFFFFU;
                    MTD_INFO_READ("Move Dat Read,page:%lu,%p\n", (unsigned long)curOpa.page, MTD_PageBuffer);
                    portMTDReadPage(curOpa.page, MTD_PageBuffer);
                } else {
                    if (curOpa.buf == NULL) {
                        last_read_page = 0xFFFFFFFFU;
                    }
                    portMTDReadPage(curOpa.page, curOpa.buf);
                }

                break;

            case MTD_PHY_READ_META:
                last_read_page = 0xFFFFFFFFU;
                MTD_INFO_READ("MTD READ META:page:%lu\n", (unsigned long)curOpa.page);
                portMTDReadPage(curOpa.page, NULL);
                break;

            case MTD_PHY_VERIFY:
                last_read_page = 0xFFFFFFFFU;
                memset(MTD_PageBuffer, 0xFF, mtdinfo.PageSize_B);
                memset(portMTDGetMetaData(), 0xFF, mtdinfo.MetaSize_B);
                portMTDReadPage(curOpa.page, MTD_PageBuffer);
                break;

            case MTD_PHY_ERASE:
                last_read_page = 0xFFFFFFFFU;
                MTD_INFO_ERASE("MTD ERASE:b %lu\n", (unsigned long)curOpa.page);
                portMTDEraseBlock(curOpa.page);
                break;

            case MTD_PHY_WRITE:
                last_read_page = 0xFFFFFFFFU;
                MTD_INFO_WRITE("MTD WRITE, page:%lu,data:%p, move:%d\n",
                               (unsigned long)curOpa.page, curOpa.buf, curOpa.needToMoveData);
                if (curOpa.needToMoveData && curOpa.buf != NULL) {
                    memcpy(MTD_PageBuffer, curOpa.buf, mtdinfo.PageSize_B);
                    portMTDWritePage(curOpa.page, MTD_PageBuffer);
                } else {
                    portMTDWritePage(curOpa.page, curOpa.buf);
                }

                break;

            case MTD_FTL_PROGRAM:
            case MTD_PHY_WRITE_META: {
                last_read_page = 0xFFFFFFFFU;
                uint32_t copyLen = curOpa.len;
                if (copyLen > mtdinfo.MetaSize_B) {
                    copyLen = mtdinfo.MetaSize_B;
                }
                MTD_INFO_WRITE("MTD WRITE META, page:%lu,data:%p, len:%lu\n",
                               (unsigned long)curOpa.page, curOpa.metaDat, (unsigned long)copyLen);
                memset(portMTDGetMetaData(), 0xFF, mtdinfo.MetaSize_B);
                if (curOpa.metaDat != NULL && copyLen > 0) {
                    memcpy(portMTDGetMetaData(), curOpa.metaDat, copyLen);
                }

                if (curOpa.needToMoveData && curOpa.buf != NULL) {
                    memcpy(MTD_PageBuffer, curOpa.buf, mtdinfo.PageSize_B);
                    portMTDWritePageMeta(curOpa.page, MTD_PageBuffer, portMTDGetMetaData());
                } else {
                    portMTDWritePageMeta(curOpa.page, curOpa.buf, portMTDGetMetaData());
                }
                break;
            }

            default:
                MTD_WARN("UNEXPECTED MTD REC OPA:%d\n", curOpa.opa);
                if (curOpa.task != NULL) {
                    xTaskNotify(curOpa.task, (uint32_t)-1, eSetValueWithOverwrite);
                }
                continue;
            }

            if (xSemaphoreTake(MTD_OpaDoneSem, pdMS_TO_TICKS(500)) != pdTRUE) {
                INFO("MTD Waiting Timeout! %lu\n", (unsigned long)retry_cnt);
                INFO("Cur opa:%d\n", curOpa.opa);
                INFO("Cur opa.page:%lu\n", (unsigned long)curOpa.page);
                INFO("Cur opa.offset:%lu\n", (unsigned long)curOpa.offset);
                INFO("Cur opa.needToMoveData:%d\n", curOpa.needToMoveData);
                INFO("Cur opa.buf:%p\n", curOpa.buf);

                last_read_page = 0xFFFFFFFFU;
#if defined(HP39_FTL_META)
                forget_meta();
                key = 0;
#endif
                portMTDReset();

                if (retry_cnt > 0) {
                    retry_cnt--;
                    goto retry;
                } else {
                    mtd_opa_done = true;
                    ECCResult = 0x0E0E0E0E;
                }
            }

            uint32_t eccRes = ECCResult;
#if defined(HP39_FTL_META)
            if (eccRes != 0) {
                /* No admission of corrected, erased or failed reads. */
                forget_meta();
            } else if (key) {
                unsigned slot = ftl_meta.next;
                MTD_CACHE_COPY(ftl_meta.bytes[slot],MTD_PageBuffer+curOpa.offset,DHARA_META_SIZE);
                ftl_meta.keys[slot] = key;
                ftl_meta.next = slot + 1U == META_SLOTS ? 0U : slot + 1U;
            }
#endif

            /* Never program after a failed read. On success, program the
             * same dedicated DMA page without a second queue wait or heap
             * allocation. The normal write branch builds clean spare bytes
             * and handles its own initial attempt and two retries. */
            if (curOpa.opa == MTD_FTL_RELOCATE) {
                if (uncorrectable_ecc(eccRes)) {
                    ++g_mtd_ecc_fatal_cnt;
                    xTaskNotify(curOpa.task, (uint32_t)-1, eSetValueWithOverwrite);
                    continue;
                }
                if (eccRes == 0x0F0F0F0F)
                    memset(MTD_PageBuffer, 0xFF, mtdinfo.PageSize_B);
                else if (eccRes)
                    ++g_mtd_ecc_cnt;
                curOpa.opa = MTD_FTL_PROGRAM;
                curOpa.page = curOpa.copyDstPage;
                curOpa.buf = MTD_PageBuffer;
                curOpa.metaDat = (uint8_t *)&curOpa.offset;
                curOpa.len = sizeof(curOpa.offset);
                ++g_mtd_write_cnt;
                retry_cnt = 2;
                goto retry;
            }

            switch (curOpa.opa) {
            case MTD_PHY_READ_META: {
                uint32_t metaLen = curOpa.len;
                if (metaLen > mtdinfo.MetaSize_B) {
                    metaLen = mtdinfo.MetaSize_B;
                }
                if (curOpa.buf != NULL && metaLen > 0) {
                    memcpy(curOpa.buf, portMTDGetMetaData(), metaLen);
                }
            }
            /* fallthrough */
            case MTD_PHY_READ:
                if (curOpa.needToMoveData && curOpa.buf != NULL) {
                    if (curOpa.offset >= mtdinfo.PageSize_B) {
                        MTD_WARN("MTD READ invalid offset.page:%lu len:%lu offset:%lu\n",
                                 (unsigned long)curOpa.page, (unsigned long)curOpa.len, (unsigned long)curOpa.offset);
                        curOpa.len = 0;
                    } else {
                        if (curOpa.len > mtdinfo.PageSize_B - curOpa.offset) {
                            MTD_WARN("MTD READ DATA Corrupted.page:%lu len:%lu offset:%lu\n",
                                     (unsigned long)curOpa.page, (unsigned long)curOpa.len, (unsigned long)curOpa.offset);
                            curOpa.len = mtdinfo.PageSize_B - curOpa.offset;
                        }
                        if (curOpa.len > 0) {
                            MTD_INFO("Read Move Data,dst:%p,src:%p,len:%lu\n",
                                     curOpa.buf, MTD_PageBuffer + curOpa.offset, (unsigned long)curOpa.len);
                            MTD_CLEAN_COPY(curOpa.buf,MTD_PageBuffer+curOpa.offset,curOpa.len,eccRes);
                        }
                    }
                }

                if (uncorrectable_ecc(eccRes)) {
                    g_mtd_ecc_fatal_cnt++;
                    last_read_page = 0xFFFFFFFFU;
                    MTD_WARN("BAD BLOCK:%lu\n", (unsigned long)curOpa.page);
                    xTaskNotify(curOpa.task, (uint32_t)-1, eSetValueWithOverwrite);
                } else if (eccRes == 0x0F0F0F0F) {
                    last_read_page = 0xFFFFFFFFU;
                    xTaskNotify(curOpa.task, 1, eSetValueWithOverwrite);
                    MTD_INFO_READ("EMPTY PAGE\n");
                } else {
                    if (eccRes != 0) {
                        g_mtd_ecc_cnt++;
                    }
                    if ((curOpa.opa == MTD_PHY_READ) && curOpa.needToMoveData) {
                        last_read_page = curOpa.page;
                        last_read_status = 0;
                    }
                    xTaskNotify(curOpa.task, 0, eSetValueWithOverwrite);
                }
                break;

            case MTD_PHY_VERIFY: {
                int ret = -1;
                if (uncorrectable_ecc(eccRes)) {
                    g_mtd_ecc_fatal_cnt++;
                } else {
                    if (eccRes == 0x0F0F0F0F) {
                        /* ECC reports an erased page. Compare its logical contents. */
                        memset(MTD_PageBuffer, 0xFF, mtdinfo.PageSize_B);
                        memset(portMTDGetMetaData(), 0xFF, mtdinfo.MetaSize_B);
                    } else if (eccRes != 0) {
                        g_mtd_ecc_cnt++;
                    }
                    if (memcmp(MTD_PageBuffer, curOpa.buf, mtdinfo.PageSize_B) == 0 &&
                        (curOpa.len == 0 || memcmp(portMTDGetMetaData(), curOpa.metaDat, curOpa.len) == 0)) {
                        ret = 0;
                    }
                }
                last_read_page = 0xFFFFFFFFU;
                xTaskNotify(curOpa.task, (uint32_t)ret, eSetValueWithOverwrite);
                break;
            }

            case MTD_PHY_ERASE:
            case MTD_PHY_WRITE_META:
            case MTD_PHY_WRITE:
            case MTD_FTL_PROGRAM:
            case MTD_FTL_BAD_MARKER:
                xTaskNotify(curOpa.task, eccRes == 0 ? 0 :
                    (curOpa.opa == MTD_FTL_PROGRAM) ?
                    (uint32_t)-2 : (uint32_t)-1, eSetValueWithOverwrite);
                break;

            default:
                break;
            }
        }
    }
}
/*
static EventBits_t MTD_getLock()
{
    uint32_t bit;
    EventBits_t GroupBits;
    EventBits_t curBits;

    taskENTER_CRITICAL();
    
    GroupBits = xEventGroupGetBits(MTDLockEventGroup);

    curBits = (GroupBits >> MTDLockBit) & 1;
    while(curBits == 1)
    {
        GroupBits = xEventGroupGetBits(MTDLockEventGroup);
        MTDLockBit++;
        if(MTDLockBit > 23)
        {
            MTDLockBit = 0;
        }
        curBits = (GroupBits >> MTDLockBit) & 1;
    }

    bit = MTDLockBit;
    xEventGroupClearBits(MTDLockEventGroup, 1 << bit);

    MTDLockBit++;
    if(MTDLockBit > 23)
    {
        MTDLockBit = 0;
    }
    
    taskEXIT_CRITICAL();
    return bit;

}

static uint32_t *MTD_GetStatusBuf()
{
    int32_t *StatusBuf;
    taskENTER_CRITICAL();

    StatusBuf = &MTDStatusBuf[pMTDStatus];
    while(*StatusBuf != -5){
        pMTDStatus++;
        if(pMTDStatus >= (sizeof(MTDStatusBuf)/sizeof(int32_t))){
            pMTDStatus = 0;
        }
        StatusBuf = &MTDStatusBuf[pMTDStatus];
    }

    *StatusBuf = 0;

    pMTDStatus++;
    if(pMTDStatus >= (sizeof(MTDStatusBuf)/sizeof(int32_t))){
        pMTDStatus = 0;
    }
    //MTD_INFO("pMTDStatus:%d\n",pMTDStatus);
    taskEXIT_CRITICAL();
    return StatusBuf;
}

*/

/* One synchronous queue contract for normal reads, writes, erase and FTL
 * housekeeping. Before admission no operation owns the buffer; after
 * admission the caller must not return until the worker releases it. */
static __attribute__((noinline)) int mtd_submit(MTD_Operates *q)
{
    uint32_t status = (uint32_t)-1;
    q->task = xTaskGetCurrentTaskHandle();
    xTaskNotifyStateClear(NULL);
    if (xQueueSend(MTD_Operates_Queue, q, portMAX_DELAY) != pdPASS) return -1;
    while (xTaskNotifyWait(0, UINT32_MAX, &status, portMAX_DELAY) != pdTRUE) {}
    return (int32_t)status;
}

#if defined(HP39_FTL_META)
/* Both public read routes share the queue setup, preserving the op that
 * alone enables metadata-slice caching. */
static __attribute__((noinline)) int mtd_read(
    uint32_t page, uint32_t offset, uint32_t len, uint8_t *buffer, MTD_OPAS op)
#else
int MTD_ReadPhyPage(uint32_t page, uint32_t offset, uint32_t len, uint8_t *buffer)
#endif
{
    MTD_Operates newOpa = {0};

    while (!deviceInited) {
        vTaskDelay(1);
    }

    if (buffer != NULL && offset >= mtdinfo.PageSize_B) {
        return -1;
    }

#if defined(HP39_FTL_META)
    newOpa.opa = op;
#else
    newOpa.opa = MTD_PHY_READ;
#endif
    newOpa.page = page;
    newOpa.offset = offset;
    newOpa.buf = buffer;
    newOpa.len = len;
    newOpa.needToMoveData = false;

    if ((offset != 0) || (len != mtdinfo.PageSize_B) || (((uint32_t)buffer & 3U) != 0)) {
        newOpa.needToMoveData = true;
    }
    if (buffer == NULL) {
        newOpa.needToMoveData = false;
    }

    MTD_INFO("POST READ CMD, queue num:%lx\n", uxQueueGetQueueNumber(MTD_Operates_Queue));

    g_mtd_read_cnt++;
    return mtd_submit(&newOpa);
}

#if defined(HP39_FTL_META)
int MTD_ReadPhyPage(uint32_t page, uint32_t offset, uint32_t len, uint8_t *buffer)
{
    return mtd_read(page, offset, len, buffer, MTD_PHY_READ);
}

int MTD_ReadFtlMeta(uint32_t page, uint32_t offset, uint8_t *buffer)
{
    return mtd_read(page, offset, DHARA_META_SIZE, buffer, MTD_PHY_FTL_META);
}
#endif

int MTD_VerifyPhyPage(uint32_t page, uint8_t *data, uint32_t meta_len, uint8_t *meta)
{
    if (!deviceInited || data == NULL || (meta_len != 0 && meta == NULL) ||
        meta_len > mtdinfo.MetaSize_B || mtdinfo.PageSize_B != sizeof(MTD_PageBuffer) ||
        mtdinfo.PagesPerBlock == 0 || page / mtdinfo.PagesPerBlock >= mtdinfo.Blocks) {
        return -1;
    }

    MTD_Operates request = {
        .opa = MTD_PHY_VERIFY,
        .page = page,
        .buf = data,
        .metaDat = meta,
        .len = meta_len,
    };
    ++g_mtd_read_cnt;
    return mtd_submit(&request);
}

int MTD_WritePhyPage(uint32_t page, uint8_t *buffer)
{
    MTD_Operates newOpa = {0};

    while (!deviceInited) {
        vTaskDelay(1);
    }

    newOpa.opa = MTD_PHY_WRITE;
    newOpa.page = page;
    newOpa.buf = buffer;
    newOpa.needToMoveData = (buffer != NULL && (((uint32_t)buffer & 3U) != 0));

    g_mtd_write_cnt++;
    return mtd_submit(&newOpa);
}

int MTD_ErasePhyBlock(uint32_t block)
{
    MTD_Operates newOpa = {0};

    while (!deviceInited) {
        vTaskDelay(1);
    }

    newOpa.opa = MTD_PHY_ERASE;
    newOpa.page = block;

    g_mtd_erase_cnt++;
    return mtd_submit(&newOpa);
}

int MTD_EraseAllBLock(void)
{
    int ret = 0;

    while (!deviceInited) {
        vTaskDelay(1);
    }

    for (uint32_t i = 0; i < mtdinfo.Blocks; i++) {
        ret = MTD_ErasePhyBlock(i);
        MTD_WARN("Erase Block:%lu ret:%d\n", (unsigned long)i, ret);
        if (ret != 0) {
            return ret;
        }
    }
    return ret;
}

int MTD_ReadPhyPageMeta(uint32_t page, uint32_t len, uint8_t *buffer)
{
    MTD_Operates newOpa = {0};

    while (!deviceInited) {
        vTaskDelay(1);
    }

    newOpa.opa = MTD_PHY_READ_META;
    newOpa.page = page;
    newOpa.offset = 0;
    newOpa.buf = buffer;
    newOpa.len = (len > mtdinfo.MetaSize_B) ? mtdinfo.MetaSize_B : len;
    newOpa.needToMoveData = false;

    g_mtd_read_cnt++;
    return mtd_submit(&newOpa);
}

int MTD_WritePhyPageWithMeta(uint32_t page, uint32_t meta_len, uint8_t *buffer, uint8_t *meta)
{
    MTD_Operates newOpa = {0};

    while (!deviceInited) {
        vTaskDelay(1);
    }

    newOpa.opa = MTD_PHY_WRITE_META;
    newOpa.page = page;
    newOpa.len = (meta_len > mtdinfo.MetaSize_B) ? mtdinfo.MetaSize_B : meta_len;
    newOpa.buf = buffer;
    newOpa.metaDat = meta;
    newOpa.needToMoveData = (buffer != NULL && (((uint32_t)buffer & 3U) != 0));

    g_mtd_write_cnt++;
    return mtd_submit(&newOpa);
}

/* Only the MTD worker owns MTD_PageBuffer and its spare during these
 * compound FTL operations. No borrowed page/metadata pointer crosses
 * the queue, and no requests are interleaved between read and program. */
static int mtd_ftl_operation(MTD_OPAS op, uint32_t src, uint32_t dst, uint32_t marker)
{
    if (!deviceInited || mtdinfo.PageSize_B != sizeof(MTD_PageBuffer) ||
        mtdinfo.MetaSize_B < sizeof(marker)) return -1;
    MTD_Operates req = {.opa = op, .page = src, .copyDstPage = dst,
        .offset = marker};
    if (op == MTD_FTL_BAD_MARKER) ++g_mtd_write_cnt;
    else ++g_mtd_read_cnt;
    return mtd_submit(&req);
}
int MTD_RelocateFtlPage(uint32_t src, uint32_t dst, uint32_t marker)
{
    if (src == dst) return -1;
    return mtd_ftl_operation(MTD_FTL_RELOCATE, src, dst, marker);
}
int MTD_WriteFtlBadMarker(uint32_t page, uint32_t marker)
{
    return mtd_ftl_operation(MTD_FTL_BAD_MARKER, page, 0, marker);
}

int MTD_CopyPhyPage(uint32_t srcPage, uint32_t dstPage)
{
    MTD_Operates newOpa = {0};

    while (!deviceInited) {
        vTaskDelay(1);
    }

    newOpa.opa = MTD_PHY_COPY;
    newOpa.page = srcPage;
    newOpa.copyDstPage = dstPage;

    g_mtd_read_cnt++;
    g_mtd_write_cnt++;
    return mtd_submit(&newOpa);
}

void MTD_DeviceInit()
{
    MTD_Operates_Queue = xQueueCreate(4, sizeof(MTD_Operates));
    MTD_OpaDoneSem = xSemaphoreCreateBinary();
    printf("MTD_Operates_Queue:%p\n", MTD_Operates_Queue);
    if (MTD_Operates_Queue == NULL || MTD_OpaDoneSem == NULL) {
        printf("MTD_DeviceInit: queue/sem alloc failed\n");
        return;
    }

    portMTDDeviceInit(&mtdinfo);
    deviceInited = true;
}
