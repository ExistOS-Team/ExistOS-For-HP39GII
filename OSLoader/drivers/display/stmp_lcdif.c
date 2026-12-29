#include "SystemConfig.h"
#include "board_up.h"
#include "clkctrl_up.h"
#include "rtc_up.h"
#include "llapi_code.h"
#include "display_up.h"
#include "task.h"

#include "regsapbh.h"
#include "regsclkctrl.h"
#include "regsdigctl.h"
#include "regslcdif.h"
#include "regspinctrl.h"
#include "regspower.h"

#include "../debug.h"

#include "hw_irq.h"
#include "interrupt_up.h"

// Screen Size (8 + {127) * 256}
#define DISPLAY_INVERSE (1)

#define SCREEN_START_Y (8) // 0 - 126
#define SCREEN_END_Y (136)

#define SCREEN_START_X (0)
#define SCREEN_END_X (255 / 3) // 0 - 255

#define SCREEN_WIDTH (256U)
#define SCREEN_HEIGHT (127U)

#define LCDIF_RESET_TIMEOUT_US (10000U)
#define LCDIF_DMA_TIMEOUT_MS   (50U)

typedef struct LCDIF_DMADesc {
    struct LCDIF_DMADesc *pNext;
    union {
        struct
        {
            union {
                struct
                {
                    uint8_t DMA_Command : 2;
                    uint8_t DMA_Chain : 1;
                    uint8_t DMA_IRQOnCompletion : 1;
                    uint8_t DMA_NANDLock : 1;
                    uint8_t DMA_NANDWaitForReady : 1;
                    uint8_t DMA_Semaphore : 1;
                    uint8_t DMA_WaitForEndCommand : 1;
                };
                uint8_t Bits;
            };
            uint8_t Reserved : 4;
            uint8_t DMA_PIOWords : 4;
            uint16_t DMA_XferBytes : 16;
        };
        uint32_t DMA_CommandBits;
    };
    uint32_t pDMABuffer;
    hw_lcdif_ctrl_t PioWord;

} LCDIF_DMADesc;

typedef struct LCDIF_Timing_t {
    unsigned char DataSetup_ns;
    unsigned char DataHold_ns;
    unsigned char CmdSetup_ns;
    unsigned char CmdHold_ns;
    uint32_t minOpaTime_us;
    uint32_t minReadBackTime_us;
} LCDIF_Timing_t;

static struct LCDIF_Timing_t defaultTiming =
    {
        .DataSetup_ns = 50 + 10,
        .DataHold_ns = 0 + 0,
        .CmdSetup_ns = 15 + 10,
        .CmdHold_ns = 15 + 10,
        .minOpaTime_us = 10,
        .minReadBackTime_us = 30};

static uint64_t LCDIFFreq;

static LCDIF_DMADesc chains_wr __attribute__((aligned(32)));
static LCDIF_DMADesc chains_emitIRQ __attribute__((aligned(32)));

static volatile bool opaFinish;
static volatile uint32_t lcdif_err_cnt;

#if defined(HP39_LCD_STRIPS) && HP39_LCD_STRIPS == 2
/* The original uncached 2 x 288 bytes become the first strip. Keep the
 * 288-byte API for unrelated display operations. The second strip uses
 * ordinary uncached BSS, independently checked not to advance the heap. */
static union { uint8_t row[2][288]; uint8_t strip[576]; } lineMemory
    __attribute__((section(".vm_dma_bss"),aligned(32)));
#if defined(HP39_FTL_META)
__attribute__((section(".lcd_strip_bss")))
#endif
static uint8_t secondStrip[520] __attribute__((aligned(32)));
#define lineBuffer (lineMemory.row[0])
#elif !defined(HP39_LCD_STRIPS) || HP39_LCD_STRIPS == 1
static uint8_t lineBuffers[2][288] __attribute__((section(".vm_dma_bss"), aligned(32)));
#define lineBuffer (lineBuffers[0])
#else
#error invalid HP39_LCD_STRIPS value
#endif
static uint32_t lcdif_dma_buf[8] __attribute__((aligned(32)));

void portDispInterfaceInit(void) {
    BF_CS8(
        PINCTRL_MUXSEL2,
        BANK1_PIN07, 0,
        BANK1_PIN06, 0,
        BANK1_PIN05, 0,
        BANK1_PIN04, 0,
        BANK1_PIN03, 0,
        BANK1_PIN02, 0,
        BANK1_PIN01, 0,
        BANK1_PIN00, 0);

    BF_CS5(
        PINCTRL_MUXSEL3,
        BANK1_PIN20, 0,
        BANK1_PIN19, 0,
        BANK1_PIN18, 0,
        BANK1_PIN17, 0,
        BANK1_PIN16, 0);

    LCDIFFreq = 24000000;

    BF_CLR(CLKCTRL_PIX, CLKGATE);
}

static bool LCDIF_checkSendFinish(void) {
    return BF_RD(LCDIF_STAT, TXFIFO_EMPTY) && (HW_LCDIF_CTRL.B.RUN == 0U);
}

static bool LCDIF_checkReceiveFinish(void) {
    return BF_RD(LCDIF_STAT, RXFIFO_EMPTY);
}

static bool LCDIF_checkDMAFin(void) {
    return (HW_APBH_CHn_SEMA(0).B.PHORE == 0) &&
           (HW_APBH_CHn_DEBUG2(0).B.AHB_BYTES == 0) &&
           (HW_APBH_CHn_DEBUG2(0).B.APB_BYTES == 0);
}

static void LCDIF_EnableDMAChannel(bool enable) {
    if (enable) {
        BF_CLRV(APBH_CTRL0, CLKGATE_CHANNEL, 0x1);
    } else {
        BF_SETV(APBH_CTRL0, CLKGATE_CHANNEL, 0x1);
    }
}

static void LCDIF_ResetDMAChannel(void) {
    BF_SETV(APBH_CTRL0, RESET_CHANNEL, 0x1);
    uint32_t timeout = LCDIF_RESET_TIMEOUT_US;
    while ((HW_APBH_CTRL0.B.RESET_CHANNEL & 0x1U) && (timeout-- > 0U)) {
        portDelayus(1);
    }
}

static void LCDIF_SetTiming(void) {
    BF_CS4(LCDIF_TIMING,
           DATA_SETUP, nsToCycles(defaultTiming.DataSetup_ns, 1000000000UL / LCDIFFreq, 1),
           DATA_HOLD, nsToCycles(defaultTiming.DataHold_ns, 1000000000UL / LCDIFFreq, 1),
           CMD_SETUP, nsToCycles(defaultTiming.CmdSetup_ns, 1000000000UL / LCDIFFreq, 1),
           CMD_HOLD, nsToCycles(defaultTiming.CmdHold_ns, 1000000000UL / LCDIFFreq, 1));
}

static void LCDIF_DMAChainsInit(void) {
    memset(&chains_wr, 0, sizeof(chains_wr));
    memset(&chains_emitIRQ, 0, sizeof(chains_emitIRQ));

    chains_wr.pNext = NULL;
    chains_wr.DMA_Semaphore = 1;
    chains_wr.DMA_Command = BV_FLD(APBH_CHn_CMD, COMMAND, DMA_READ);
    chains_wr.DMA_Chain = 0;
    chains_wr.DMA_IRQOnCompletion = 0;
    chains_wr.DMA_NANDLock = 0;
    chains_wr.DMA_NANDWaitForReady = 0;
    chains_wr.DMA_PIOWords = 1;
    chains_wr.pDMABuffer = 0;
    chains_wr.DMA_XferBytes = 0;

    chains_wr.PioWord.B.COUNT = 0;
    chains_wr.PioWord.B.WORD_LENGTH = 1; // 8bit mode
    chains_wr.PioWord.B.DATA_SELECT = 0; // 0:command mode   1:data mode
    chains_wr.PioWord.B.RUN = 1;
    chains_wr.PioWord.B.BYPASS_COUNT = 0;
    chains_wr.PioWord.B.READ_WRITEB = 0; // 0:write mode  1:read mode

    chains_emitIRQ.pNext = NULL;
    chains_emitIRQ.DMA_Semaphore = 1;
    chains_emitIRQ.DMA_Command = BV_FLD(APBH_CHn_CMD, COMMAND, NO_DMA_XFER);
    chains_emitIRQ.DMA_Chain = 0;
    chains_emitIRQ.DMA_IRQOnCompletion = 1;
    chains_emitIRQ.DMA_NANDLock = 0;
    chains_emitIRQ.DMA_NANDWaitForReady = 0;
    chains_emitIRQ.DMA_PIOWords = 0;
    chains_emitIRQ.pDMABuffer = 0;
    chains_emitIRQ.DMA_XferBytes = 0;
}

static void LCDIF_RecoverStall(void) {
    lcdif_err_cnt++;
    LCDIF_ResetDMAChannel();
    HW_LCDIF_CTRL_CLR(BM_LCDIF_CTRL_RUN);
    BF_SET(LCDIF_CTRL1, FIFO_CLEAR);
    portDelayus(1);
    BF_CLR(LCDIF_CTRL1, FIFO_CLEAR);
    BF_CLR(APBH_CTRL1, CH0_AHB_ERROR_IRQ);
    BF_CLR(APBH_CTRL1, CH0_CMDCMPLT_IRQ);
    BF_CLR(LCDIF_CTRL1, OVERFLOW_IRQ);
    BF_CLR(LCDIF_CTRL1, UNDERFLOW_IRQ);
}

static bool LCDIF_WaitIdleFast(void) {
    uint32_t start = HW_DIGCTL_MICROSECONDS_RD();
    uint32_t polls = 1000000U;
    while (!LCDIF_checkDMAFin() || !LCDIF_checkSendFinish()) {
        if (--polls == 0U ||
            (uint32_t)(HW_DIGCTL_MICROSECONDS_RD() - start) >= (LCDIF_DMA_TIMEOUT_MS * 1000U)) {
            LCDIF_RecoverStall();
            return false;
        }
    }
    return true;
}

static void LCDIF_StartDAT_Async(uint8_t *dat, uint32_t len) {
    chains_wr.DMA_Command = BV_FLD(APBH_CHn_CMD, COMMAND, DMA_READ);
    chains_wr.PioWord.B.DATA_SELECT = 1; // data mode
    chains_wr.PioWord.B.READ_WRITEB = 0; // write mode
    chains_wr.pDMABuffer = (uint32_t)dat;
    chains_wr.DMA_XferBytes = (uint16_t)len;
    chains_wr.PioWord.B.COUNT = (uint16_t)len;

    __asm volatile("" ::: "memory");
    BF_WRn(APBH_CHn_NXTCMDAR, 0, CMD_ADDR, (reg32_t)&chains_wr);
    BW_APBH_CHn_SEMA_INCREMENT_SEMA(0, 1);
}

static void LCDIF_WriteCMD(uint8_t *dat, uint32_t len) {
    if (dat == NULL || len == 0U || len > 0xFFFFU) {
        return;
    }

    if (driverWaitTrueF(LCDIF_checkSendFinish, pdMS_TO_TICKS(LCDIF_DMA_TIMEOUT_MS)) ||
        driverWaitTrueF(LCDIF_checkDMAFin, pdMS_TO_TICKS(LCDIF_DMA_TIMEOUT_MS))) {
        LCDIF_RecoverStall();
        return;
    }

    chains_wr.DMA_Command = BV_FLD(APBH_CHn_CMD, COMMAND, DMA_READ);
    chains_wr.PioWord.B.DATA_SELECT = 0; // 0:command mode   1:data mode
    chains_wr.PioWord.B.READ_WRITEB = 0; // 0:write mode     1:read mode
    chains_wr.pDMABuffer = (uint32_t)dat;
    chains_wr.DMA_XferBytes = (uint16_t)len;
    chains_wr.PioWord.B.COUNT = (uint16_t)len;

    __asm volatile("" ::: "memory");
    BF_WRn(APBH_CHn_NXTCMDAR, 0, CMD_ADDR, (reg32_t)&chains_wr);
    BW_APBH_CHn_SEMA_INCREMENT_SEMA(0, 1);

    if (driverWaitTrueF(LCDIF_checkDMAFin, pdMS_TO_TICKS(LCDIF_DMA_TIMEOUT_MS)) ||
        driverWaitTrueF(LCDIF_checkSendFinish, pdMS_TO_TICKS(LCDIF_DMA_TIMEOUT_MS))) {
        LCDIF_RecoverStall();
        return;
    }
}

static void LCDIF_WriteDAT(uint8_t *dat, uint32_t len) {
    if (dat == NULL || len == 0U || len > 0xFFFFU) {
        return;
    }

    if (driverWaitTrueF(LCDIF_checkSendFinish, pdMS_TO_TICKS(LCDIF_DMA_TIMEOUT_MS)) ||
        driverWaitTrueF(LCDIF_checkDMAFin, pdMS_TO_TICKS(LCDIF_DMA_TIMEOUT_MS))) {
        LCDIF_RecoverStall();
        return;
    }

    chains_wr.DMA_Command = BV_FLD(APBH_CHn_CMD, COMMAND, DMA_READ);
    chains_wr.PioWord.B.DATA_SELECT = 1; // 0:command mode   1:data mode
    chains_wr.PioWord.B.READ_WRITEB = 0; // 0:write mode     1:read mode
    chains_wr.pDMABuffer = (uint32_t)dat;
    chains_wr.DMA_XferBytes = (uint16_t)len;
    chains_wr.PioWord.B.COUNT = (uint16_t)len;

    __asm volatile("" ::: "memory");
    BF_WRn(APBH_CHn_NXTCMDAR, 0, CMD_ADDR, (reg32_t)&chains_wr);
    BW_APBH_CHn_SEMA_INCREMENT_SEMA(0, 1);

    if (driverWaitTrueF(LCDIF_checkDMAFin, pdMS_TO_TICKS(LCDIF_DMA_TIMEOUT_MS)) ||
        driverWaitTrueF(LCDIF_checkSendFinish, pdMS_TO_TICKS(LCDIF_DMA_TIMEOUT_MS))) {
        LCDIF_RecoverStall();
        return;
    }
}

static void LCDIF_ReadDAT(uint8_t *dat, uint32_t len) {
    if (dat == NULL || len == 0U || len > 0xFFFFU) {
        return;
    }

    if (driverWaitTrueF(LCDIF_checkReceiveFinish, pdMS_TO_TICKS(LCDIF_DMA_TIMEOUT_MS)) ||
        driverWaitTrueF(LCDIF_checkDMAFin, pdMS_TO_TICKS(LCDIF_DMA_TIMEOUT_MS))) {
        LCDIF_RecoverStall();
        return;
    }

    chains_wr.DMA_Command = BV_FLD(APBH_CHn_CMD, COMMAND, DMA_WRITE);
    chains_wr.PioWord.B.DATA_SELECT = 1; // 0:command mode   1:data mode
    chains_wr.PioWord.B.READ_WRITEB = 1; // 0:write mode     1:read mode
    chains_wr.pDMABuffer = (uint32_t)dat;
    chains_wr.DMA_XferBytes = (uint16_t)len;
    chains_wr.PioWord.B.COUNT = (uint16_t)len;

    __asm volatile("" ::: "memory");
    BF_WRn(APBH_CHn_NXTCMDAR, 0, CMD_ADDR, (reg32_t)&chains_wr);
    BW_APBH_CHn_SEMA_INCREMENT_SEMA(0, 1);

    if (driverWaitTrueF(LCDIF_checkReceiveFinish, pdMS_TO_TICKS(LCDIF_DMA_TIMEOUT_MS)) ||
        driverWaitTrueF(LCDIF_checkDMAFin, pdMS_TO_TICKS(LCDIF_DMA_TIMEOUT_MS))) {
        LCDIF_RecoverStall();
        return;
    }
}

static void LCDIF_CMD8(uint8_t x) {
    uint8_t *buf = (uint8_t *)lcdif_dma_buf;
    buf[0] = x;
    LCDIF_WriteCMD(buf, 1);
}

static void LCDIF_DAT8(uint8_t x) {
    uint8_t *buf = (uint8_t *)lcdif_dma_buf;
    buf[0] = x;
    LCDIF_WriteDAT(buf, 1);
}

static void LCDIF_DAT32(uint32_t x) {
    lcdif_dma_buf[0] = x;
    LCDIF_WriteDAT((uint8_t *)lcdif_dma_buf, 4);
}

#define BigEnd16(x) ((((uint16_t)(x) & 0x00FFU) << 8) | (((uint16_t)(x) & 0xFF00U) >> 8))

void portDISP_ISR(void) {
    if (BF_RD(APBH_CTRL1, CH0_AHB_ERROR_IRQ) ||
        BF_RD(LCDIF_CTRL1, OVERFLOW_IRQ) ||
        BF_RD(LCDIF_CTRL1, UNDERFLOW_IRQ)) {
        lcdif_err_cnt++;
    }

    BF_CLR(APBH_CTRL1, CH0_AHB_ERROR_IRQ);
    BF_CLR(LCDIF_CTRL1, OVERFLOW_IRQ);
    BF_CLR(LCDIF_CTRL1, UNDERFLOW_IRQ);
    BF_CLR(APBH_CTRL1, CH0_CMDCMPLT_IRQ);

    opaFinish = true;
}

void portDispClean(void) {
    uint16_t start_x = SCREEN_START_X;
    uint16_t start_y = 0;
    uint16_t end_x = SCREEN_END_X;
    uint16_t end_y = SCREEN_END_Y;

    LCDIF_CMD8(0x2A);
    LCDIF_DAT32(BigEnd16(start_x) | (BigEnd16(end_x) << 16));
    LCDIF_CMD8(0x2B);
    LCDIF_DAT32(BigEnd16(start_y) | (BigEnd16(end_y) << 16));
    LCDIF_CMD8(0x2C);

    /* Use the same DMA-safe two-row span as the ordinary wide path. */
#if defined(HP39_LCD_STRIPS) && HP39_LCD_STRIPS == 2
    uint8_t *const blank = lineMemory.strip;
    const unsigned span = 516U;
    _Static_assert(sizeof(lineMemory.strip) >= 516U, "two blank rows");
#else
    uint8_t *const blank = lineBuffer;
    const unsigned span = 258U;
#endif
    memset(blank, DISPLAY_INVERSE ? 0xFF : 0x00, span);

    uint32_t total = ((uint32_t)(end_x - start_x + 1U) * (uint32_t)(end_y - start_y + 1U)) * 3U;
    uint32_t sent = 0;
    while (sent < total) {
        uint32_t chunk = total - sent;
        if (chunk > span) chunk = span;
        LCDIF_WriteDAT(blank, chunk);
        sent += chunk;
    }
}

int save_bat = 0;
int save_ind_bit = 0;
void portDispSetIndicate(int indicateBit, int batteryBit) {
    uint32_t sx = 0, ex = 86, sy = 0, ey = 24;
    uint8_t setbit, setBat;

    if (indicateBit == -1) {
        setbit = (uint8_t)save_ind_bit;
    } else {
        setbit = (uint8_t)indicateBit;
        save_ind_bit = indicateBit;
    }

    if (batteryBit == -1) {
        setBat = (uint8_t)save_bat;
    } else {
        save_bat = batteryBit;
        setBat = (uint8_t)batteryBit;
    }

    LCDIF_CMD8(0x2A);
    LCDIF_DAT32(BigEnd16(sx) | (BigEnd16(ex) << 16));

    LCDIF_CMD8(0x2B);
    LCDIF_DAT32(BigEnd16(sy) | (BigEnd16(ey) << 16));

    LCDIF_CMD8(0x2C);

    /* Build 86-byte pattern once and replicate 3x into 258-byte DMA bursts (8 * 258 = 24 * 86) */
    memset(lineBuffer, 0xFF, 86U);
    lineBuffer[84] = 0x00;                                      /* Battery Box */
    lineBuffer[76] = ((setBat >> 0) & 1U) ? 0x00 : 0xFF;        /* Battery 1st */
    lineBuffer[77] = ((setBat >> 1) & 1U) ? 0x00 : 0xFF;        /* Battery 2nd */
    lineBuffer[75] = ((setBat >> 2) & 1U) ? 0x00 : 0xFF;        /* Battery 3rd */
    lineBuffer[78] = ((setBat >> 3) & 1U) ? 0x00 : 0xFF;        /* Battery 4th */
    lineBuffer[10] = ((setbit >> 2) & 1U) ? 0x00 : 0xFF;        /* A..Z */
    lineBuffer[28] = ((setbit >> 5) & 1U) ? 0x00 : 0xFF;        /* TX */
    lineBuffer[37] = ((setbit >> 0) & 1U) ? 0x00 : 0xFF;        /* Left */
    lineBuffer[44] = ((setbit >> 3) & 1U) ? 0x00 : 0xFF;        /* a..z */
    lineBuffer[50] = ((setbit >> 6) & 1U) ? 0x00 : 0xFF;        /* RX */
    lineBuffer[64] = ((setbit >> 1) & 1U) ? 0x00 : 0xFF;        /* Right */
    lineBuffer[82] = ((setbit >> 4) & 1U) ? 0x00 : 0xFF;        /* Busy */
    memcpy(&lineBuffer[86], lineBuffer, 86U);
    memcpy(&lineBuffer[172], lineBuffer, 86U);

    for (uint32_t i = 0U; i < 8U; i++) {
        LCDIF_WriteDAT(lineBuffer, 258U);
    }
}

void portDispReadBackVRAM(uint32_t x_start, uint32_t y_start, uint32_t x_end, uint32_t y_end, uint8_t *buf) {
    if (buf == NULL ||
        x_start > x_end || x_end >= SCREEN_WIDTH ||
        y_start > y_end || y_end >= SCREEN_HEIGHT) {
        return;
    }

    uint32_t xstart = x_start;
    uint32_t xend = x_end;
    uint32_t ystart = y_start + SCREEN_START_Y;
    uint32_t yend = y_end + SCREEN_START_Y;
    uint32_t width = xend - xstart + 1U;
    uint32_t read_len = ((xend / 3U) - (xstart / 3U) + 1U) * 3U;
    if (read_len > (sizeof(lineBuffer) - 1U)) {
        return;
    }

    uint32_t p = 0;
    for (uint32_t line_i = ystart; line_i <= yend; line_i++) {
        LCDIF_CMD8(0x2A);
        LCDIF_DAT32(BigEnd16(xstart / 3U) | (BigEnd16(xend / 3U) << 16));
        LCDIF_CMD8(0x2B);
        LCDIF_DAT32(BigEnd16(line_i) | (BigEnd16(line_i) << 16));
        LCDIF_CMD8(0x2E);
        LCDIF_ReadDAT(lineBuffer, read_len);

        memcpy(&buf[p], &lineBuffer[xstart % 3U], width);
        p += width;
    }
}

uint32_t dummy;
void portDispFlushAreaBuf(uint32_t x_start, uint32_t y_start, uint32_t x_end, uint32_t y_end, uint8_t *buf) {
    if (buf == NULL ||
        x_start > x_end || x_end >= SCREEN_WIDTH ||
        y_start > y_end || y_end >= SCREEN_HEIGHT) {
        return;
    }

    uint32_t xstart = x_start;
    uint32_t xend = x_end;
    uint32_t ystart = y_start + SCREEN_START_Y;
    uint32_t yend = y_end + SCREEN_START_Y;
    uint32_t x_off = xstart % 3U;
    uint32_t width = xend - xstart + 1U;
    uint32_t tx_len = x_off + width;
    if (tx_len > (sizeof(lineBuffer) - 1U)) {
        return;
    }

    LCDIF_CMD8(0x2A);
    LCDIF_DAT32(BigEnd16(xstart / 3U) | (BigEnd16(xend / 3U) << 16));

    uint32_t p = 0;
    lineBuffer[sizeof(lineBuffer) - 1U] = 0x5A;
    for (uint32_t line_i = ystart; line_i <= yend; line_i++) {
        LCDIF_CMD8(0x2B);
        LCDIF_DAT32(BigEnd16(line_i) | (BigEnd16(line_i) << 16));

        if (x_off != 0U) {
            LCDIF_CMD8(0x2E);
            LCDIF_ReadDAT(lineBuffer, 3);
        }
        memcpy(&lineBuffer[x_off], &buf[p], width);
        p += width;

        LCDIF_CMD8(0x2C);
        LCDIF_WriteDAT(lineBuffer, tx_len);
    }
    if (lineBuffer[sizeof(lineBuffer) - 1U] != 0x5A) {
        INFO("LineBuffer Error.\n");
    }
}

void portDispFillArea(uint32_t x_start, uint32_t y_start, uint32_t x_end, uint32_t y_end, uint8_t color) {
    if (x_start > x_end || x_end >= SCREEN_WIDTH ||
        y_start > y_end || y_end >= SCREEN_HEIGHT) {
        return;
    }

    uint32_t ystart = y_start + SCREEN_START_Y;
    uint32_t yend = y_end + SCREEN_START_Y;
    uint32_t x_off = x_start % 3U;
    uint32_t width = x_end - x_start + 1U;
    uint32_t tx_len = x_off + width;
    if (tx_len > (sizeof(lineBuffer) - 1U)) {
        return;
    }

    LCDIF_CMD8(0x2A);
    LCDIF_DAT32(BigEnd16(x_start / 3U) | (BigEnd16(x_end / 3U) << 16));

    memset(&lineBuffer[x_off], color, width);
    for (uint32_t line_i = ystart; line_i <= yend; line_i++) {
        LCDIF_CMD8(0x2B);
        LCDIF_DAT32(BigEnd16(line_i) | (BigEnd16(line_i) << 16));

        if (x_off != 0U) {
            LCDIF_CMD8(0x2E);
            LCDIF_ReadDAT(lineBuffer, 3);
            memset(&lineBuffer[x_off], color, width);
        }

        LCDIF_CMD8(0x2C);
        LCDIF_WriteDAT(lineBuffer, tx_len);
    }
}

static void lcdif_bo_pace_if_needed(bool *disp_throttled) {
    const uint32_t bo_mask = BM_POWER_STS_VDDD_BO | BM_POWER_STS_VDDA_BO |
                             BM_POWER_STS_VDDIO_BO | BM_POWER_STS_BATT_BO;
    if (!portPowerOn5VSupply() && (HW_POWER_STS_RD() & bo_mask) != 0U) {
        *disp_throttled = true;
        clkctrl_set_display_floor(4U);
        if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
            vTaskDelay(1);
        } else {
            portDelayus(200);
        }
    }
}

#if defined(HP39_LCD_STRIPS)
/* Expand four consecutive pixels at once. Read only requested source
 * bytes. dst may have any alignment in a multi-row strip. Store whole
 * words only on aligned addresses, without aliasing byte array types. */
#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error little-endian display path required
#endif
#if defined(__arm__)
__attribute__((target("arm"),optimize("Os"),noinline))
#endif
static void lcd_expand(const uint8_t *row, unsigned x, unsigned end, uint8_t *d)
{
    /* First align output and, at worst, leave three scalar pixels at
     * either edge. The complete framebuffer stride is 128 bytes. */
    while (x < end && ((uintptr_t)d & 3U)) {
        unsigned p = row[x >> 1];
        *d++ = (uint8_t)(((x & 1U) ? (p & 15U) : (p >> 4))*17U);
        ++x;
    }
    const uint8_t *r = row + (x >> 1);
    const uint8_t *stop = r + ((end-x) & ~3U)/2U;
    uint32_t mask = 0x0f0f0f0fU;
#if defined(__arm__)
    /* Keep a single register mask instead of four BIC immediates per
     * transfer in the size-optimized ARMv5 build. */
    __asm__("" : "+r"(mask));
#endif
    if (!(x & 1U)) {
        /* Four independent pixel groups per loop. No unaligned word
         * loads and no table accesses on the display service hot path. */
        while (stop-r >= 8) {
#pragma GCC unroll 4
            for (unsigned i=0; i<8; i+=2) {
                uint32_t w = r[i] | ((uint32_t)r[i+1] << 16);
                uint32_t lanes = ((w >> 4) | (w << 8)) & mask;
                uint32_t word = lanes | (lanes << 4);
                __builtin_memcpy(__builtin_assume_aligned(d+2*i,4), &word, 4);
            }
            d+=16;
            r+=8;
        }
        while (r != stop) {
            uint32_t w = r[0] | ((uint32_t)r[1] << 16);
            uint32_t lanes = ((w >> 4) | (w << 8)) & mask;
            uint32_t word = lanes | (lanes << 4);
            __builtin_memcpy(__builtin_assume_aligned(d,4), &word, 4);
            d += 4;
            r += 2;
        }
    } else if (r != stop) {
        unsigned lead = r[0];
        do {
            // In an odd-origin run the final source byte supplies the
            // first low nibble of the next word. Keep it in a register.
            const unsigned middle = r[1], next = r[2];
            const uint32_t w = lead | (middle << 4) | (middle << 16) | (next << 20);
            const uint32_t lanes = w & mask;
            const uint32_t word = lanes | (lanes << 4);
            __builtin_memcpy(__builtin_assume_aligned(d,4), &word, 4);
            lead = next;
            d += 4;
            r += 2;
        } while (r != stop);
    }
    x = end - ((end-x)&3U);
    while (x < end) {
        unsigned p = row[x >> 1];
        *d++ = (uint8_t)(((x & 1U) ? (p & 15U) : (p >> 4))*17U);
        ++x;
    }
}

/* A wide window has aligned source and is proof-clipped to the row.
 * Check four source words with one load-multiple. A nonuniform group
 * is rewound: the scalar tail still identifies the exact last flat
 * word, so background fill never consumes any ink. No extra LUT. */
typedef uint32_t spanword __attribute__((may_alias));
static inline const spanword *lcd_flat_edge(const spanword *p,
                                            const spanword *end,
                                            uint32_t tone, bool reverse)
{
#if defined(__arm__)
    unsigned n = (unsigned)(reverse ? p-end : end-p) >> 2;
    if (n) {
        // All four comparisons use the same tone. A fixed, ascending
        // register list makes LDM's encoding and the clobbers explicit.
#define LCD_FLAT(load, rewind) \
        __asm__ volatile ("1: " load " %[p]!, {r4-r7}\n\t" \
                          "cmp r4, %[tone]\n\t" \
                          "cmpeq r5, %[tone]\n\t" \
                          "cmpeq r6, %[tone]\n\t" \
                          "cmpeq r7, %[tone]\n\t" \
                          rewind "ne %[p], %[p], #16\n\t" \
                          "bne 2f\n\t" \
                          "subs %[n], %[n], #1\n\t" \
                          "bne 1b\n2:" \
                          : [p] "+&r"(p), [n] "+&r"(n) \
                          : [tone] "r"(tone) : "memory","cc","r4","r5","r6","r7")
        if (reverse) { LCD_FLAT("ldmdb", "add"); }
        else         { LCD_FLAT("ldmia", "sub"); }
#undef LCD_FLAT
    }
#endif
    if (reverse) {
        while (p != end && p[-1] == tone) --p;
    } else {
        while (p != end && *p == tone) ++p;
    }
    return p;
}

/* One dispatch per LCD window. Narrow or oddly aligned windows retain the
 * shorter mixed-pixel implementation without paying the per-row setup for
 * long uniform margins. Both paths read only the current row. */
#if defined(__arm__)
__attribute__((target("arm"),optimize("Os"),noinline))
#endif
static void lcd_expand_wide(const uint8_t *row,unsigned x,unsigned end,uint8_t *d)
{
    const spanword *first=(const spanword *)(const void *)(row+x/2);
    const spanword *last=(const spanword *)(const void *)(row+end/2);
    uint32_t w=*first;
    if (w==((w>>4)|(w<<28)) && first[1]==w && first[2]==w && first[3]==w) {
        const spanword *p=lcd_flat_edge(first+4,last,w,false);
        unsigned pixels=8U*(unsigned)(p-first);
        memset(d,(uint8_t)w,pixels);d+=pixels;x+=pixels;first=p;
        if(first==last)return;
    }
    if(last-first>=4) {
        w=last[-1];
        if(w==((w>>4)|(w<<28)) && last[-2]==w && last[-3]==w && last[-4]==w) {
            const spanword *p=lcd_flat_edge(last-4,first,w,true);
            unsigned pixels=8U*(unsigned)(last-p);
            end-=pixels;memset(d+(end-x),(uint8_t)w,pixels);
            if(x==end)return;
        }
    }
    lcd_expand(row,x,end,d);
}

#if defined(__arm__)
__attribute__((target("thumb"), optimize("Os")))
#endif
void portDispFlushAreaBuf4bpp(uint32_t x_start, uint32_t y_start, uint32_t x_end,
                             uint32_t y_end, const uint8_t *fb4bpp)
{
    if (!fb4bpp || x_start > x_end || x_end >= SCREEN_WIDTH ||
        y_start > y_end || y_end >= SCREEN_HEIGHT)
        return;
#if HP39_LCD_STRIPS == 2
    uint8_t *const first = lineMemory.strip;
    uint8_t *const second = secondStrip;
    enum { limit = sizeof(secondStrip) - 1U };
    _Static_assert(sizeof(lineMemory.strip) > limit && limit>=516U, "two full rows plus guard");
#else
    uint8_t *const first = lineBuffers[0];
    uint8_t *const second = lineBuffers[1];
    enum { limit = sizeof(lineBuffers[0]) - 1U };
#endif
    _Static_assert(SCREEN_WIDTH==256U && SCREEN_HEIGHT==127U, "framebuffer geometry");
    _Static_assert(limit>=258U && limit<65536U, "entire display row and DMA count");
    /* n=3k+t, n<=255. 171*n=512*k+k+171*t and k+171*t<512.
     * These are exact column indices without two Thumb software divides. */
    const unsigned left = (171U*x_start)>>9, right = (171U*x_end)>>9;
    const unsigned begin = 3U*left, bytes = 3U*(right-left+1U);
    const unsigned edge = begin+bytes;
    const unsigned stop = edge<SCREEN_WIDTH ? edge : SCREEN_WIDTH;
    void (*expand)(const uint8_t *,unsigned,unsigned,uint8_t *)=lcd_expand;
    if (stop-begin>=64U && !((begin|stop|(uintptr_t)fb4bpp)&7U))
        expand=lcd_expand_wide;
    LCDIF_CMD8(0x2A);
    _Static_assert(SCREEN_START_Y>=0 && SCREEN_START_Y+SCREEN_HEIGHT<=256U,
                   "byte-valued ST7586S row index");
    LCDIF_DAT32((left<<8) | (right<<24));
    LCDIF_CMD8(0x2B);
    LCDIF_DAT32(((y_start + SCREEN_START_Y)<<8) | ((y_end + SCREEN_START_Y)<<24));
    LCDIF_CMD8(0x2C);
    bool disp_throttled = ((y_end - y_start) >= 15U) && portPowerNeedsDisplayThrottle();
    if (disp_throttled) {
        clkctrl_set_display_floor(CPU_DIVIDE_PWRSAVE);
    }
    uint8_t *cur = first;
    bool busy = false;
    first[limit] = second[limit] = 0x5AU;
    unsigned n=0;
    for (unsigned y=y_start; y<=y_end; ++y) {
        expand(fb4bpp + 128U*y, begin, stop, cur+n);
        n+=bytes;
        if (edge>SCREEN_WIDTH) {
            cur[n-2U]=0xffU;
            cur[n-1U]=0xffU;
        }
        if (y==y_end || n+bytes>limit) {
            if (busy && !LCDIF_WaitIdleFast()) {
                busy=false;
                break;
            }
            lcdif_bo_pace_if_needed(&disp_throttled);
            LCDIF_StartDAT_Async(cur,n);
            busy=true;
            n=0;
            cur=(cur==first)?second:first;
        }
    }
    if (busy) (void)LCDIF_WaitIdleFast();
    if (disp_throttled) {
        clkctrl_set_display_floor(1U);
    }
    if (first[limit]!=0x5AU || second[limit]!=0x5AU)
        INFO("LineBuffer Error.\n");
}
#else
static const uint8_t kNibTo8[16] = {
    0x00U, 0x11U, 0x22U, 0x33U, 0x44U, 0x55U, 0x66U, 0x77U,
    0x88U, 0x99U, 0xAAU, 0xBBU, 0xCCU, 0xDDU, 0xEEU, 0xFFU
};

void __attribute__((target("arm"), optimize("O2")))
portDispFlushAreaBuf4bpp(uint32_t x_start, uint32_t y_start, uint32_t x_end, uint32_t y_end, const uint8_t *fb4bpp) {
    if (fb4bpp == NULL ||
        x_start > x_end || x_end >= SCREEN_WIDTH ||
        y_start > y_end || y_end >= SCREEN_HEIGHT) {
        return;
    }

    /* ST7586S addresses 3 pixels per column and auto-wraps across rows inside a single 0x2A/0x2B/0x2C window.
     * Aligning to full 3-pixel column groups from the complete 4bpp framebuffer eliminates all 0x2E readbacks
     * and replaces per-row 0x2B/0x2C command overhead with ping-pong async APBH DMA streaming. */
    uint32_t col_start = x_start / 3U;
    uint32_t col_end = x_end / 3U;
    uint32_t ax0 = col_start * 3U;
    uint32_t row_bytes = (col_end - col_start + 1U) * 3U;
    uint32_t ystart = y_start + SCREEN_START_Y;
    uint32_t yend = y_end + SCREEN_START_Y;
    if (row_bytes > (sizeof(lineBuffers[0]) - 1U)) {
        return;
    }

    uint32_t x_limit = ax0 + row_bytes;
    uint32_t pad_bytes = 0U;
    if (x_limit > SCREEN_WIDTH) {
        pad_bytes = x_limit - SCREEN_WIDTH;
        x_limit = SCREEN_WIDTH;
    }

    LCDIF_CMD8(0x2A);
    LCDIF_DAT32(BigEnd16(col_start) | (BigEnd16(col_end) << 16));
    LCDIF_CMD8(0x2B);
    LCDIF_DAT32(BigEnd16(ystart) | (BigEnd16(yend) << 16));
    LCDIF_CMD8(0x2C);
    bool disp_throttled = ((y_end - y_start) >= 15U) && portPowerNeedsDisplayThrottle();
    if (disp_throttled) {
        clkctrl_set_display_floor(CPU_DIVIDE_PWRSAVE);
    }

    uint32_t cur = 0U;
    bool dma_inflight = false;
    lineBuffers[0][sizeof(lineBuffers[0]) - 1U] = 0x5AU;
    lineBuffers[1][sizeof(lineBuffers[1]) - 1U] = 0x5AU;

    for (uint32_t row = y_start; row <= y_end; row++) {
        const uint8_t *src_row = fb4bpp + (row * 128U);
        uint8_t *dst = lineBuffers[cur];
        uint32_t x = ax0;

        if ((x < x_limit) && ((x & 1U) != 0U)) {
            *dst++ = kNibTo8[src_row[x >> 1] & 0x0FU];
            x++;
        }
        if ((((uintptr_t)dst & 3U) == 2U) && ((x + 1U) < x_limit)) {
            uint8_t packed = src_row[x >> 1];
            *dst++ = kNibTo8[packed >> 4];
            *dst++ = kNibTo8[packed & 0x0FU];
            x += 2U;
        }
        if (((uintptr_t)dst & 3U) == 0U) {
            uint32_t *dst32 = (uint32_t *)dst;
            while ((x + 3U) < x_limit) {
                uint8_t p0 = src_row[x >> 1];
                uint8_t p1 = src_row[(x >> 1) + 1U];
                *dst32++ = (uint32_t)kNibTo8[p0 >> 4] |
                           ((uint32_t)kNibTo8[p0 & 0x0FU] << 8) |
                           ((uint32_t)kNibTo8[p1 >> 4] << 16) |
                           ((uint32_t)kNibTo8[p1 & 0x0FU] << 24);
                x += 4U;
            }
            dst = (uint8_t *)dst32;
        }
        while ((x + 1U) < x_limit) {
            uint8_t packed = src_row[x >> 1];
            *dst++ = kNibTo8[packed >> 4];
            *dst++ = kNibTo8[packed & 0x0FU];
            x += 2U;
        }
        if (x < x_limit) {
            *dst++ = kNibTo8[src_row[x >> 1] >> 4];
        }
        for (uint32_t p = 0U; p < pad_bytes; p++) {
            *dst++ = 0xFFU;
        }

        if (dma_inflight) {
            if (!LCDIF_WaitIdleFast()) {
                dma_inflight = false;
                break;
            }
        }
        lcdif_bo_pace_if_needed(&disp_throttled);
        LCDIF_StartDAT_Async(lineBuffers[cur], row_bytes);
        dma_inflight = true;
        cur ^= 1U;
    }

    if (dma_inflight) {
        (void)LCDIF_WaitIdleFast();
    }
    if (disp_throttled) {
        clkctrl_set_display_floor(1U);
    }

    if (lineBuffers[0][sizeof(lineBuffers[0]) - 1U] != 0x5AU ||
        lineBuffers[1][sizeof(lineBuffers[1]) - 1U] != 0x5AU) {
        INFO("LineBuffer Error.\n");
    }
}

#endif

void DisplayPrepareBatchIn(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1) {
    if (x0 > x1 || x1 >= SCREEN_WIDTH || y0 > y1 || y1 > SCREEN_END_Y) {
        return;
    }
    LCDIF_CMD8(0x2A);
    LCDIF_DAT32(BigEnd16(x0 / 3U) | (BigEnd16(x1 / 3U) << 16));
    LCDIF_CMD8(0x2B);
    LCDIF_DAT32(BigEnd16(y0) | (BigEnd16(y1) << 16));
}

void DisplayBatchIn(uint8_t *dat, uint32_t len) {
    if (dat == NULL || len == 0U) {
        return;
    }
    LCDIF_CMD8(0x2C);
    LCDIF_WriteDAT(dat, len);
}

void portDispSetContrast(uint8_t contrast) {
    LCDIF_CMD8(0x25);
    LCDIF_DAT8(contrast & 0x7F);
}

/* Rate may only fall during startup. Re-sample with pump running:
 * a recovered status bit alone must not erase an earlier brownout. */
static bool panel_fast_ok(void) {
    const uint32_t bo_mask = BM_POWER_STS_BATT_BO | BM_POWER_STS_VDDD_BO |
                             BM_POWER_STS_VDDA_BO | BM_POWER_STS_VDDIO_BO;
    if (!portPowerFastBootOK() || (HW_POWER_STS_RD() & bo_mask) ||
        (rtc_boot_diag & (15U << LL_RTC_PRE_BO_SHIFT)) ||
        portGetBatterVoltage_mv() < 1300U || !portLRADCConvCh(7, 1)) return false;
    portDelayus(50); /* match the regulator's BATTMONITOR update margin */
    uint32_t mv = portGetBatterVoltage_mv();
    portPowerNoteBootLoad(mv);
    return portPowerFastBootOK() && !(HW_POWER_STS_RD() & bo_mask) && mv >= 1300U;
}

void portDispDeviceInit(void) {
    LCDIF_DMAChainsInit();
    LCDIF_EnableDMAChannel(true);
    LCDIF_ResetDMAChannel();
    LCDIF_SetTiming();

    portEnableIRQ(HW_IRQ_LCDIF_ERROR, true);

    BF_CLR(LCDIF_CTRL1, MODE86);
    BF_CLR(LCDIF_CTRL1, LCD_CS_CTRL);

    BF_SET(LCDIF_CTRL1, OVERFLOW_IRQ_EN);
    BF_SET(LCDIF_CTRL1, UNDERFLOW_IRQ_EN);

    BF_SET(LCDIF_CTRL1, BUSY_ENABLE);

    BF_CS1(LCDIF_CTRL1, BYTE_PACKING_FORMAT, 0xF);
    BF_CS1(LCDIF_CTRL1, READ_MODE_NUM_PACKED_SUBWORDS, 4);
    BF_CS1(LCDIF_CTRL1, FIRST_READ_DUMMY, 1);

    /* ST7586S power-on flow: reset pulse >10us, then wait >120ms
     * after the rising edge. Keep wide OTP and pump margins on weak
     * batteries/USB recovery, or if any rail reports a brownout. */
    bool fast = panel_fast_ok();
    BF_CLR(LCDIF_CTRL1, RESET);
    vTaskDelay(pdMS_TO_TICKS(2));
    BF_SET(LCDIF_CTRL1, RESET);
    /* Leave margin for tick phase and a 32.768 kHz timer reference. */
    vTaskDelay(pdMS_TO_TICKS(130));

    opaFinish = true;

    LCDIF_CMD8(0xD7); // Auto Load Set
    LCDIF_DAT8(0x9F);
    LCDIF_CMD8(0xE0); // EE Read/write mode
    LCDIF_DAT8(0x00); // Set read mode

    /* ST7586S v1.6 reference init: 10 / 20 / 50 ms. Even the
     * fastest profile keeps margin for tick phase and pump settling. */
    vTaskDelay(pdMS_TO_TICKS(fast ? 17U : 100U));

    LCDIF_CMD8(0xE3); // Read active

    vTaskDelay(pdMS_TO_TICKS(fast ? 27U : 100U));

    LCDIF_CMD8(0xE1); // Cancel control

    LCDIF_CMD8(0x11); // sleep out

    if (fast) {
        /* Sample under load, not at the leading edge of SLP OUT.
         * Any sag gets at least the full original 500-tick pump wait. */
        vTaskDelay(pdMS_TO_TICKS(40));
        vTaskDelay(pdMS_TO_TICKS(panel_fast_ok() ? 44U : 461U));
    } else {
        vTaskDelay(pdMS_TO_TICKS(500));
    }

    LCDIF_CMD8(0x28); // Display off

    LCDIF_CMD8(0xC0); // Set Vop by initial Module
    LCDIF_DAT8(0x01);
    LCDIF_DAT8(0x01);

    LCDIF_CMD8(0xC3); // Bias select
    LCDIF_DAT8(0x02);

    LCDIF_CMD8(0xC4); // Setting Booster times
    LCDIF_DAT8(0x07);

    LCDIF_CMD8(0xC5); // Booster Efficiency selection
    LCDIF_DAT8(0x02);

    LCDIF_CMD8(0xD0); // Analog circuit setting
    LCDIF_DAT8(0x1D);

    LCDIF_CMD8(0xB5); // N-Line
    LCDIF_DAT8(0x8C);
    LCDIF_DAT8(0x00);

    LCDIF_CMD8(0x38); // Idle mode off

    LCDIF_CMD8(0x3A); // pix format
    LCDIF_DAT8(7);

    LCDIF_CMD8(0x36); // Memory Access Control
    LCDIF_DAT8(0x48);

    LCDIF_CMD8(0xB0); // Set Duty
    LCDIF_DAT8(0x87);

    LCDIF_CMD8(0xB4); // Partial Saving Power Mode Selection
    LCDIF_DAT8(0xA0);

    LCDIF_CMD8(0x29); // Display on

    if (DISPLAY_INVERSE)
        LCDIF_CMD8(0x21); // Display inversion on

    uint8_t ID[3];
    uint8_t *rx_buf = (uint8_t *)lcdif_dma_buf;

    LCDIF_CMD8(0xDA);
    LCDIF_ReadDAT(rx_buf, 1);
    ID[0] = rx_buf[0];

    LCDIF_CMD8(0xDB);
    LCDIF_ReadDAT(rx_buf, 1);
    ID[1] = rx_buf[0];

    LCDIF_CMD8(0xDC);
    LCDIF_ReadDAT(rx_buf, 1);
    ID[2] = rx_buf[0];

    for (int i = 0; i < 3; i++) {
        printf("LCD ID[%d]:%02x\n", i, ID[i]);
    }

    extern uint32_t g_lcd_contrast;
    portDispSetContrast((uint8_t)g_lcd_contrast);

    portDispClean();
}

void portDispDeviceSleep(void) {
    /* Smoothly turn off ST7586S display & internal 13V boost pump before PWD. */
    LCDIF_CMD8(0x28); /* Display off */
    LCDIF_CMD8(0x10); /* Sleep in */
}

/* PWD was vetoed after SLPIN. Keep the existing GRAM, contrast and mode;
 * use the conservative pump settling delay, even on a healthy battery. */
void portDispDeviceWake(void) {
    vTaskDelay(pdMS_TO_TICKS(130));
    LCDIF_CMD8(0x11);
    vTaskDelay(pdMS_TO_TICKS(500));
    LCDIF_CMD8(0x29);
}
