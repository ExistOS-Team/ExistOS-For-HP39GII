/*
 * The MIT License (MIT)
 *
 * Copyright (c) 2019 Ha Thach (tinyusb.org)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 */

#include <string.h>

#include "tusb.h"

#include "FTL_up.h"
#include "mtd_up.h"
#include "boot/services/services.h"

#if CFG_TUD_MSC

#ifndef CDC_BINMODE_BUFSIZE
#define CDC_BINMODE_BUFSIZE (32768U)
#endif

#ifndef SCSI_CMD_SYNCHRONIZE_CACHE_10
#define SCSI_CMD_SYNCHRONIZE_CACHE_10 (0x35U)
#endif

#define MSC_EDB_BLOCK_COUNT (256U)
#define MSC_EDB_BLOCK_SIZE  (512U)
#define MSC_EDB_TOTAL_BYTES (MSC_EDB_BLOCK_COUNT * MSC_EDB_BLOCK_SIZE)
#define MSC_SYS_BLOCK_SIZE  (2048U)

const uint8_t msc_rec_disk_pbr[] =
    {
        0xEB, 0x3C, 0x90, 0x4D, 0x53, 0x44, 0x4F, 0x53, 0x35, 0x2E, 0x30, 0x00, 0x02, 0x40, 0x04, 0x00,
        0x02, 0x00, 0x02, /*sectors*/ 0x00, 0x01, /**/ 0xF8, 0x02, 0x00, 0x3F, 0x00, 0xFF, 0x00, 0x3F, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x80, 0x00, 0x29, 0x60, 0x4C, 0xE9, 0x1C, 0x45, 0x4F, 0x53, 0x5F, 0x52,
        0x45, 0x43, 0x44, 0x53, 0x4B, 0x20, 0x46, 0x41, 0x54, 0x31, 0x32, 0x20, 0x20, 0x20, 0x00, 0x00,
        /*... 0x55, 0xAA*/
};

/*
sector    item
0         Boot
1-3       Resv
4-5       FAT1
6-7       FAT2
8-39      ROOT  //cluster 1
40-103    cluster 2 //CMD
104-167   cluster 3 //DAT
168-231   cluster 4
...
*/

const uint8_t msc_rec_disk_root[] =
    {
        // first entry is volume label
        'E',
        'O',
        'S',
        'R',
        'E',
        'C',
        'D',
        'I',
        'S',
        'K',
        ' ',
        0x08,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x4F,
        0x6D,
        0x65,
        0x43,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,

        'C',
        'M',
        'D',
        '_',
        'P',
        'O',
        'R',
        'T',
        ' ',
        ' ',
        ' ',
        ' ',
        0x08,
        0xAE,
        0x15,
        0xAB,
        0xAE,
        0x54,
        0xAE,
        0x54,
        0x00,
        0x00,
        0xA3,
        0xAC,
        0xAE,
        0x54,
        /*cluster*/ 0x02,
        0x00,
        /*File size*/ 0x00,
        0x80,
        0x00,
        0x00,

        'D',
        'A',
        'T',
        '_',
        'P',
        'O',
        'R',
        'T',
        ' ',
        ' ',
        ' ',
        ' ',
        0x08,
        0xAE,
        0x15,
        0xAB,
        0xAE,
        0x54,
        0xAE,
        0x54,
        0x00,
        0x00,
        0xA3,
        0xAC,
        0xAE,
        0x54,
        /*cluster*/ 0x03,
        0x00,
        /*File size*/ 0x00,
        0x80,
        0x00,
        0x00,
};

const uint8_t msc_rec_disk_fat[] =
    {
        0xF8, 0xFF, 0xFF, /*Resv*/ 0xFF, 0xFF, 0xFF, 0x0F};

uint8_t MscCmdBuf[32] __attribute__((section(".usb_work_bss")));

static void msc_copy_slice(uint8_t *dst, uint32_t dst_off, uint32_t dst_len,
                           const uint8_t *src, uint32_t src_start, uint32_t src_len) {
    uint32_t dst_end = dst_off + dst_len;
    uint32_t src_end = src_start + src_len;
    uint32_t lo = (dst_off > src_start) ? dst_off : src_start;
    uint32_t hi = (dst_end < src_end) ? dst_end : src_end;
    if (lo < hi) {
        memcpy(dst + (lo - dst_off), src + (lo - src_start), hi - lo);
    }
}

// Invoked when received SCSI_CMD_INQUIRY
// Application fill vendor id, product id and revision with string up to 8, 16, 4 characters respectively
void tud_msc_inquiry_cb(uint8_t lun, uint8_t vendor_id[8], uint8_t product_id[16], uint8_t product_rev[4]) {
    (void)lun;

    const char vid[8] = "ExistOS ";
    const char pid[16] = "Mass Storage    ";
    const char rev[4] = "1.0 ";

    memcpy(vendor_id, vid, 8);
    memcpy(product_id, pid, 16);
    memcpy(product_rev, rev, 4);
}

extern uint32_t CurMount;
extern volatile uint32_t g_MSC_Configuration;

/* TinyUSB invokes backing-store callbacks synchronously from its USB task. */
static volatile bool msc_data_accepting;
static volatile bool msc_data_active;
static volatile bool msc_data_exported;

bool msc_in_flight(void) {
    return msc_data_active;
}

bool msc_busy(void) {
    /* Export ownership outlives admission until STOP drains and syncs. */
    return msc_data_exported || msc_data_accepting || msc_data_active;
}

bool msc_data_requested(void) { return msc_data_accepting; }

void msc_start_data_io(void) {
    taskENTER_CRITICAL();
    msc_data_exported = true;
    msc_data_accepting = true;
    taskEXIT_CRITICAL();
}

bool msc_stop_data_io(bool force) {
    taskENTER_CRITICAL();
    msc_data_accepting = false;
    taskEXIT_CRITICAL();

    usb_service_notify_5v(false);
    for (unsigned n = 0; msc_data_active && n < pdMS_TO_TICKS(5000); ++n) {
        vTaskDelay(1);
    }
    /* A synchronous callback still owns its borrowed buffer on timeout.
     * Never reopen the local filesystem while a transfer is in flight.
     * When force is set and no transfer is active, release export ownership
     * even if FTL_Sync() failed on aged/broken NAND. */
    if (msc_data_active) {
        usb_service_notify_5v(false);
        return false;
    }
    if (!force && FTL_Sync() != 0) {
        usb_service_notify_5v(false);
        return false;
    }
    msc_data_exported = false;
    usb_service_notify_5v(false);
    return true;
}

static bool msc_begin_data_io(uint8_t lun) {
    taskENTER_CRITICAL();
    bool admitted = msc_data_accepting;
    if (admitted) {
        msc_data_active = true;
    }
    taskEXIT_CRITICAL();
    if (!admitted) {
        tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x04, 0x00);
    }
    return admitted;
}

bool tud_msc_is_writable_cb(uint8_t lun) {
    (void)lun;
    return (g_MSC_Configuration == MSC_CONF_SYS_DATA && msc_data_accepting) ||
           (g_MSC_Configuration == MSC_CONF_OSLOADER_EDB && usb_maintenance_enabled());
}

// Invoked when received Test Unit Ready command.
// return true allowing host to read/write this LUN e.g SD card inserted
bool tud_msc_test_unit_ready_cb(uint8_t lun) {
    if (g_MSC_Configuration == MSC_CONF_SYS_DATA) {
        if (!msc_data_accepting) {
            tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x04, 0x00);
            return false;
        }
#ifndef RAW_FLASH_ACCESS
        if (!FTL_inited()) {
            tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x04, 0x00);
            return false;
        }
#endif
    }

    (void)lun;
    return true;
}

// Invoked when received SCSI_CMD_READ_CAPACITY_10 and SCSI_CMD_READ_FORMAT_CAPACITY to determine the disk size
// Application update block count and block size
void tud_msc_capacity_cb(uint8_t lun, uint32_t *block_count, uint16_t *block_size) {
    (void)lun;

    switch (g_MSC_Configuration) {
    case MSC_CONF_OSLOADER_EDB:
        *block_count = MSC_EDB_BLOCK_COUNT;
        *block_size = MSC_EDB_BLOCK_SIZE;
        break;
    case MSC_CONF_SYS_DATA:
#ifndef RAW_FLASH_ACCESS
        if (!FTL_inited()) {
            *block_count = 0;
            *block_size = 0;
        } else {
            int total_sectors = FTL_GetSectorCount();
            int sector_size = FTL_GetSectorSize();
            if (total_sectors <= FLASH_FTL_DATA_SECTOR || sector_size <= 0 || sector_size > 65535) {
                *block_count = 0;
                *block_size = 0;
            } else {
                *block_count = (uint32_t)(total_sectors - FLASH_FTL_DATA_SECTOR);
                *block_size = (uint16_t)sector_size;
            }
        }
#else
        *block_count = 65536;
        *block_size = MSC_SYS_BLOCK_SIZE;
#endif
        break;
    default:
        *block_count = 0;
        *block_size = 0;
        break;
    }
}

static bool sync_msc_data(uint8_t lun) {
    if (g_MSC_Configuration != MSC_CONF_SYS_DATA) {
        return true;
    }
    if (!FTL_inited()) {
        tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x04, 0x00);
        return false;
    }
    if (!msc_begin_data_io(lun)) {
        return false;
    }
    int ret = FTL_Sync();
    msc_data_active = false;
    if (ret != 0) {
        tud_msc_set_sense(lun, SCSI_SENSE_MEDIUM_ERROR, 0x0C, 0x00);
        return false;
    }
    return true;
}

// START STOP UNIT with start = 0 requests a flush before stop or eject.
bool tud_msc_start_stop_cb(uint8_t lun, uint8_t power_condition, bool start, bool load_eject) {
    (void)power_condition;
    (void)load_eject;
    return start || sync_msc_data(lun);
}

extern char *binBuf;

/* Keep host read/write bounds and sense codes identical; a full sector
 * still transfers directly, and a partial write still uses read/modify/write. */
#ifndef RAW_FLASH_ACCESS
static int32_t __attribute__((noinline, noclone))
msc_sys_rw(uint8_t lun, uint32_t lba, uint32_t offset, uint8_t *buffer,
           uint32_t bufsize, bool write) {
    int total_sectors;
    if (!FTL_inited() || (total_sectors = FTL_GetSectorCount()) <= FLASH_FTL_DATA_SECTOR) {
        tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x04, 0x00);
        return -1;
    }
    if (lba >= (uint32_t)(total_sectors - FLASH_FTL_DATA_SECTOR)) {
        tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x21, 0x00);
        return -1;
    }
    uint32_t sector = FLASH_FTL_DATA_SECTOR + lba;
    uint8_t error = 0x11;
    int rc;
    if (offset == 0U && bufsize == MSC_SYS_BLOCK_SIZE) {
        if (write) {
            error = 0x0C;
            rc = FTL_WriteSector(sector, 1, buffer);
        } else {
            rc = FTL_ReadSector(sector, 1, buffer);
        }
    } else if (offset < MSC_SYS_BLOCK_SIZE && bufsize <= MSC_SYS_BLOCK_SIZE - offset) {
        uint8_t *bounce = pvPortMalloc(MSC_SYS_BLOCK_SIZE);
        if (!bounce) {
            tud_msc_set_sense(lun, SCSI_SENSE_HARDWARE_ERROR, 0x00, 0x00);
            return -1;
        }
        rc = FTL_ReadSector(sector, 1, bounce);
        if (!rc) {
            if (write) {
                memcpy(bounce + offset, buffer, bufsize);
                error = 0x0C;
                rc = FTL_WriteSector(sector, 1, bounce);
            } else {
                memcpy(buffer, bounce + offset, bufsize);
            }
        }
        vPortFree(bounce);
    } else {
        tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x24, 0x00);
        return -1;
    }
    if (rc) {
        tud_msc_set_sense(lun, SCSI_SENSE_MEDIUM_ERROR, error, 0x00);
        return -1;
    }
    return (int32_t)bufsize;
}
#else
static int32_t msc_sys_rw(uint8_t lun, uint32_t lba, uint32_t offset,
                         uint8_t *buffer, uint32_t bufsize, bool write) {
    bool bad = lba >= 65536U ||
               (write ? (offset != 0U || bufsize != MSC_SYS_BLOCK_SIZE) :
                        (offset >= MSC_SYS_BLOCK_SIZE || bufsize > MSC_SYS_BLOCK_SIZE - offset));
    if (bad) {
        tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x21, 0x00);
        return -1;
    }
    if (write ? MTD_WritePhyPage(lba, buffer) != 0 :
                MTD_ReadPhyPage(lba, offset, bufsize, buffer) < 0) {
        tud_msc_set_sense(lun, SCSI_SENSE_MEDIUM_ERROR, write ? 0x0C : 0x11, 0x00);
        return -1;
    }
    return (int32_t)bufsize;
}
#endif

static uint32_t __attribute__((noinline, noclone))
msc_edb_start(uint8_t lun, uint32_t lba, uint32_t offset, uint32_t bufsize) {
    if (lba < MSC_EDB_BLOCK_COUNT && offset <= MSC_EDB_TOTAL_BYTES &&
        bufsize <= MSC_EDB_TOTAL_BYTES) {
        uint32_t start = lba * MSC_EDB_BLOCK_SIZE + offset;
        if (start < MSC_EDB_TOTAL_BYTES && bufsize <= MSC_EDB_TOTAL_BYTES - start)
            return start;
    }
    tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x21, 0x00);
    return UINT32_MAX;
}

// Callback invoked when received READ10 command.
// Copy disk's data to buffer (up to bufsize) and return number of copied bytes.
static int32_t msc_edb_read(uint8_t lun, uint32_t lba, uint32_t offset,
                            uint8_t *buffer, uint32_t bufsize) {
        uint32_t start_pos = msc_edb_start(lun, lba, offset, bufsize);
        if (start_pos == UINT32_MAX) return -1;

    memset(buffer, 0, bufsize);
    static const uint8_t boot_sig[2] = {0x55, 0xAA};
    static const struct { const uint8_t *src; uint16_t start, length; } spans[] = {
        {msc_rec_disk_pbr, 0, sizeof(msc_rec_disk_pbr)},
        {boot_sig, 510, sizeof(boot_sig)},
        {msc_rec_disk_fat, 4U*MSC_EDB_BLOCK_SIZE, sizeof(msc_rec_disk_fat)},
        {msc_rec_disk_fat, 6U*MSC_EDB_BLOCK_SIZE, sizeof(msc_rec_disk_fat)},
        {msc_rec_disk_root, 8U*MSC_EDB_BLOCK_SIZE, sizeof(msc_rec_disk_root)},
        {MscCmdBuf, 40U*MSC_EDB_BLOCK_SIZE, sizeof(MscCmdBuf)}
    };
    if (start_pos < 40U*MSC_EDB_BLOCK_SIZE + sizeof(MscCmdBuf)) {
        for (unsigned i = 0; i < sizeof(spans)/sizeof(spans[0]); ++i) {
            if (start_pos + bufsize <= spans[i].start) break;
            if (start_pos < spans[i].start + spans[i].length)
                msc_copy_slice(buffer, start_pos, bufsize, spans[i].src, spans[i].start, spans[i].length);
        }
    }
    if (binBuf != NULL) {
        /* Keep the original partial-last-sector guard for any alternate
         * buffer configuration, and never leave the fixed DAT cluster. */
        uint32_t len = CDC_BINMODE_BUFSIZE < 64U*MSC_EDB_BLOCK_SIZE ?
                       CDC_BINMODE_BUFSIZE : 64U*MSC_EDB_BLOCK_SIZE;
        if (start_pos + bufsize > 104U*MSC_EDB_BLOCK_SIZE + len)
            len -= len % MSC_EDB_BLOCK_SIZE;
        msc_copy_slice(buffer, start_pos, bufsize, (const uint8_t *)binBuf,
                       104U*MSC_EDB_BLOCK_SIZE, len);
    }
    return (int32_t)bufsize;
}

void parseCDCCommand(char *cmd);
void MscSetCmd(char *cmd) {
    memset(MscCmdBuf, 0, sizeof(MscCmdBuf));
    if (cmd != NULL) {
        size_t len = strnlen(cmd, sizeof(MscCmdBuf) - 1U);
        memcpy(MscCmdBuf, cmd, len);
    }
}

// Callback invoked when received WRITE10 command.
// Process data in buffer to disk's storage and return number of written bytes
static int32_t msc_edb_write(uint8_t lun, uint32_t lba, uint32_t offset,
                             uint8_t *buffer, uint32_t bufsize) {
        if (!usb_maintenance_enabled()) {
            tud_msc_set_sense(lun, SCSI_SENSE_DATA_PROTECT, 0x27, 0x00);
            return -1;
        }
        if (msc_edb_start(lun, lba, offset, bufsize) == UINT32_MAX) return -1;

        if (lba == 40U && offset == 0U) {
            size_t len = strnlen((const char *)buffer, bufsize - 1U);
            while (len > 0U && (buffer[len - 1U] == '\n' || buffer[len - 1U] == '\r')) {
                --len;
            }
            buffer[len] = '\0';
            parseCDCCommand((char *)buffer);
        } else if (lba >= 104U && lba <= 167U) {
            if (binBuf != NULL) {
                uint32_t byte_off = MSC_EDB_BLOCK_SIZE * (lba - 104U) + offset;
                if (byte_off < CDC_BINMODE_BUFSIZE && bufsize <= (CDC_BINMODE_BUFSIZE - byte_off)) {
                    memcpy(&binBuf[byte_off], buffer, bufsize);
                } else {
                    tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x21, 0x00);
                    return -1;
                }
            }
        }
    return (int32_t)bufsize;
}

static int32_t __attribute__((noinline, noclone))
msc_rw(uint8_t lun, uint32_t lba, uint32_t offset, uint8_t *buffer,
       uint32_t bufsize, bool write) {
    uint32_t mode = g_MSC_Configuration;
    bool data = mode == MSC_CONF_SYS_DATA;
    if (data && !msc_begin_data_io(lun)) {
        return -1;
    }
    int32_t ret = -1;
    if (buffer == NULL) {
        tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x24, 0x00);
    } else if (bufsize == 0U) {
        ret = 0;
    } else if (data) {
        ret = msc_sys_rw(lun, lba, offset, buffer, bufsize, write);
    } else if (mode == MSC_CONF_OSLOADER_EDB) {
        ret = write ? msc_edb_write(lun, lba, offset, buffer, bufsize) :
                      msc_edb_read(lun, lba, offset, buffer, bufsize);
    } else {
        tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x04, 0x00);
    }
    if (data) msc_data_active = false;
    return ret;
}

int32_t tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset, void *buffer, uint32_t bufsize) {
    return msc_rw(lun, lba, offset, buffer, bufsize, false);
}

int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset, uint8_t *buffer, uint32_t bufsize) {
    return msc_rw(lun, lba, offset, buffer, bufsize, true);
}

// Callback invoked when received an SCSI command not in built-in list below
// - READ_CAPACITY10, READ_FORMAT_CAPACITY, INQUIRY, MODE_SENSE6, REQUEST_SENSE
// - READ10 and WRITE10 has their own callbacks
int32_t tud_msc_scsi_cb(uint8_t lun, uint8_t const scsi_cmd[16], void *buffer, uint16_t bufsize) {
    (void)buffer;
    (void)bufsize;

    switch (scsi_cmd[0]) {
    case SCSI_CMD_PREVENT_ALLOW_MEDIUM_REMOVAL:
        return 0;

    case SCSI_CMD_SYNCHRONIZE_CACHE_10:
        return sync_msc_data(lun) ? 0 : -1;

    default:
        tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x20, 0x00);
        return -1;
    }
}

#endif
