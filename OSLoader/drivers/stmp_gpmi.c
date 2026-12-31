#include "mtd_up.h"
#include "interrupt_up.h"

#include "regsclkctrl.h"
#include "regsapbh.h"
#include "regsgpmi.h"
#include "regsecc8.h"
#include "regsdigctl.h"


#include "hw_irq.h"

#include "../debug.h"

#include "board_up.h"

#define CHIP_SEL  0
#define NAND_DMA_Channel  4

#define MASK_AND_REFERENCE_VALUE (BF_GPMI_COMPARE_MASK(0x01) | BF_GPMI_COMPARE_REFERENCE(0x00))
#define GPMI_DMA_WAIT_TIMEOUT_US 100000U

#define NAND_CMD_READ0      0
#define NAND_CMD_READSTART  0x30

#define NAND_CMD_ERASE1 0x60
#define NAND_CMD_ERASE2 0xd0

#define NAND_CMD_SEQIN 0x80
#define NAND_CMD_PAGEPROG 0x10

#define NAND_CMD_STATUS 0x70


typedef struct GPMI_DMA_Desc
{
    // DMA related fields
    uint32_t dma_nxtcmdar;
    uint32_t dma_cmd;
    uint32_t dma_bar;
    // GPMI related fields
    uint32_t gpmi_ctrl0;    //PIO 0
    uint32_t gpmi_compare;  //PIO 1
    uint32_t gpmi_eccctrl;  //PIO 2
    uint32_t gpmi_ecccount; //PIO 3
    uint32_t gpmi_data_ptr; //PIO 4
    uint32_t gpmi_aux_ptr;  //PIO 5
} GPMI_DMA_Desc;

/* Only the two verified clock configurations are used. Preserve
 * the historical 8ns setup/7ns hold/8ns address and 80ms timeout. */
#define GPMI_FAST_HZ 240000000U
#define GPMI_XTAL_HZ 12000000U
#define GPMI_ERASE_SETTLE_US 2000U
#define GPMI_BUSY_PERIOD_NS(hz) (1000000000U / ((hz) / 4096U))
#define GPMI_BUSY_COUNT(hz) ((80000000U + GPMI_BUSY_PERIOD_NS(hz) - 1U) / GPMI_BUSY_PERIOD_NS(hz))
_Static_assert(GPMI_BUSY_COUNT(GPMI_FAST_HZ) == 4688U && GPMI_BUSY_COUNT(GPMI_XTAL_HZ) == 235U, "GPMI timing");

typedef enum {
    GPMI_OPA_NONE,
    GPMI_OPA_WRITE,
    GPMI_OPA_READ,
    GPMI_OPA_ERASE
}GPMI_Operation;

static uint32_t GPMIFreq;

static volatile GPMI_DMA_Desc chains_cmd[4] __attribute__((aligned(32)));
static volatile GPMI_DMA_Desc chains_read[8 + 1] __attribute__((section(".vm_dma_bss"), aligned(32)));
static volatile GPMI_DMA_Desc chains_write[10 + 1] __attribute__((aligned(32)));
static volatile GPMI_DMA_Desc chains_erase[8 + 1] __attribute__((aligned(32)));


static uint32_t FlashSendCommandBuffer[8] __attribute__((aligned(32)));
static uint32_t FlashRecCommandBuffer[4] __attribute__((aligned(32)));
static volatile uint32_t ECCResult = 0;

extern uint8_t MTD_PageBuffer[2048];
static uint32_t GPMI_AuxiliaryBuffer[128 / 4] __attribute__((aligned(32)));

static uint8_t gpmi_row_bytes = 2;
static uint32_t gpmi_pages_per_block = 64;

static volatile bool ECC_FIN = true;
static volatile bool read_ecc_done = false;
static volatile bool read_dma_done = false;
static volatile uint32_t read_ecc_res = 0x0E0E0E0E;

static volatile GPMI_Operation GPMI_curOpa = GPMI_OPA_NONE;

static volatile uint32_t gpmi_timeout_irq_cnt = 0;
static volatile uint32_t gpmi_dev_irq_cnt = 0;
static volatile uint32_t gpmi_dma_err_cnt = 0;

static uint32_t LastProgTime = 0;
static uint32_t LastEraseTime = 0;
static uint32_t LastReadTime = 0;
static uint32_t LastOpa = GPMI_OPA_NONE;
//#define PR_NAND_WR_TIMING_STATUS
#ifdef PR_NAND_WR_TIMING_STATUS
static uint32_t pgwdt;
static uint32_t pgrdt;
#endif
static void GPMI_EnableDMAChannel(bool enable)
{
    if (enable) {
        BF_CLRV(APBH_CTRL0, CLKGATE_CHANNEL, 0x10);
    } else {
        BF_SETV(APBH_CTRL0, CLKGATE_CHANNEL, 0x10);
    }
}

static void GPMI_ResetDMAChannel(void)
{
    uint32_t timeout = 100000U;
    BF_SETV(APBH_CTRL0, RESET_CHANNEL, (1U << NAND_DMA_Channel));
    while ((HW_APBH_CTRL0.B.RESET_CHANNEL & (1U << NAND_DMA_Channel)) && --timeout) {
        ;
    }
}

static bool GPMI_WaitDMAPhore(uint32_t timeout_us)
{
    uint32_t start = HW_DIGCTL_MICROSECONDS_RD();
    uint32_t polls = 10000000U;
    while (HW_APBH_CHn_SEMA(NAND_DMA_Channel).B.PHORE != 0) {
        if (--polls == 0U || (uint32_t)(HW_DIGCTL_MICROSECONDS_RD() - start) >= timeout_us) {
            return false;
        }
    }
    return true;
}

static bool GPMI_WaitDMADebugIdle(uint32_t timeout_us)
{
    uint32_t start = HW_DIGCTL_MICROSECONDS_RD();
    uint32_t polls = 10000000U;
    while (HW_APBH_CHn_DEBUG2(NAND_DMA_Channel).B.AHB_BYTES != 0 ||
           HW_APBH_CHn_DEBUG2(NAND_DMA_Channel).B.APB_BYTES != 0) {
        if (--polls == 0U || (uint32_t)(HW_DIGCTL_MICROSECONDS_RD() - start) >= timeout_us) {
            return false;
        }
    }
    return true;
}

static void GPMI_SetAccessTiming(void)
{
    bool slow = GPMIFreq == GPMI_XTAL_HZ;
    uint32_t cycles = slow ? 1U : 2U;
    INFO("DATA_SETUP:%lu DATA_HOLD:%lu ADDRESS_SETUP:%lu\n",
         (unsigned long)cycles, (unsigned long)cycles, (unsigned long)cycles);

    HW_GPMI_TIMING0_WR((HW_GPMI_TIMING0_RD() & 0xff000000U) |
        BF_GPMI_TIMING0_DATA_SETUP(cycles) |
        BF_GPMI_TIMING0_DATA_HOLD(cycles) |
        BF_GPMI_TIMING0_ADDRESS_SETUP(cycles));
    HW_GPMI_TIMING1_WR((HW_GPMI_TIMING1_RD() & ~BM_GPMI_TIMING1_DEVICE_BUSY_TIMEOUT) |
        BF_GPMI_TIMING1_DEVICE_BUSY_TIMEOUT(slow ? GPMI_BUSY_COUNT(GPMI_XTAL_HZ) : GPMI_BUSY_COUNT(GPMI_FAST_HZ)));
    BF_CS2(GPMI_CTRL1, DSAMPLE_TIME, slow ? 0U : 6U, BURST_EN, 1);
}

static bool gpmi_clock_ready(void)
{
    unsigned timeout = 100000U;
    while (HW_CLKCTRL_GPMI.B.BUSY)
        if (--timeout == 0U) return false;
    return true;
}

static void GPMI_ClockConfigure(void)
{
    GPMIFreq = 0U;
    if (!portPowerGetVdddTargetMv()) return;
    /* Never program a divider while busy or gated. At boot the NAND
     * still has no transaction owner. Keep a crystal fallback until
     * the divider and PLL reference are usable. */
    BF_SET(CLKCTRL_CLKSEQ, BYPASS_GPMI);
    if (!HW_CLKCTRL_CLKSEQ.B.BYPASS_GPMI) return;
    BF_CLR(CLKCTRL_GPMI, CLKGATE);
    if (!gpmi_clock_ready() || HW_CLKCTRL_GPMI.B.CLKGATE) return;

    HW_CLKCTRL_GPMI_WR(BF_CLKCTRL_GPMI_DIV(2));
    if (!gpmi_clock_ready() || HW_CLKCTRL_GPMI.B.DIV != 2U) return;
    INFO("GPMI CLK DIV:%d\n", BF_RD(CLKCTRL_GPMI, DIV));

    /* STMP3770 ref_io reset fraction 18 -> 480MHz. If CPU could not
     * complete its initial PLL-reference transition, or the I/O
     * reference is not in the expected state, keep GPMI on XTAL. */
    if (!HW_CLKCTRL_CLKSEQ.B.BYPASS_CPU && HW_CLKCTRL_PLLCTRL0.B.POWER) {
        *(volatile uint8_t *)(HW_CLKCTRL_FRAC_CLR_ADDR + 3U) = 0x80U;
        if (!HW_CLKCTRL_FRAC.B.CLKGATEIO && HW_CLKCTRL_FRAC.B.IOFRAC == 18U) {
            BF_CLR(CLKCTRL_CLKSEQ, BYPASS_GPMI);
            if (!gpmi_clock_ready()) return;
        }
    }
    /* Slow crystal cycles require DSAMPLE=0, rather than using the
     * old 3-cycle post-strobe delay intended for 240MHz. */
    GPMIFreq = HW_CLKCTRL_CLKSEQ.B.BYPASS_GPMI ? GPMI_XTAL_HZ : GPMI_FAST_HZ;
}

static void GPMI_UpdateAddressCycles(uint8_t rowBytes)
{
    uint32_t rwAddrBytes;
    uint32_t eraseBytes;

    if (rowBytes != 3) {
        rowBytes = 2;
    }
    gpmi_row_bytes = rowBytes;

    rwAddrBytes = 1U + 2U + (uint32_t)rowBytes; /* 1 cmd + 2 col + rowBytes */
    eraseBytes = 1U + (uint32_t)rowBytes;       /* 1 cmd + rowBytes */

    /* Read chain */
    chains_read[0].dma_cmd = (chains_read[0].dma_cmd & ~BM_APBH_CHn_CMD_XFER_COUNT) |
                             BF_APBH_CHn_CMD_XFER_COUNT(rwAddrBytes);
    chains_read[0].gpmi_ctrl0 = (chains_read[0].gpmi_ctrl0 & ~BM_GPMI_CTRL0_XFER_COUNT) |
                                BF_GPMI_CTRL0_XFER_COUNT(rwAddrBytes);
    chains_read[1].dma_bar = (uint32_t)FlashSendCommandBuffer + rwAddrBytes;

    /* Write chain */
    chains_write[0].dma_cmd = (chains_write[0].dma_cmd & ~BM_APBH_CHn_CMD_XFER_COUNT) |
                              BF_APBH_CHn_CMD_XFER_COUNT(rwAddrBytes);
    chains_write[0].gpmi_ctrl0 = (chains_write[0].gpmi_ctrl0 & ~BM_GPMI_CTRL0_XFER_COUNT) |
                                 BF_GPMI_CTRL0_XFER_COUNT(rwAddrBytes);
    chains_write[3].dma_bar = (uint32_t)FlashSendCommandBuffer + rwAddrBytes;
    chains_write[6].dma_bar = (uint32_t)FlashSendCommandBuffer + rwAddrBytes + 1U;

    /* Erase chain */
    chains_erase[0].dma_cmd = (chains_erase[0].dma_cmd & ~BM_APBH_CHn_CMD_XFER_COUNT) |
                              BF_APBH_CHn_CMD_XFER_COUNT(eraseBytes);
    chains_erase[0].gpmi_ctrl0 = (chains_erase[0].gpmi_ctrl0 & ~BM_GPMI_CTRL0_XFER_COUNT) |
                                 BF_GPMI_CTRL0_XFER_COUNT(eraseBytes);
    chains_erase[1].dma_bar = (uint32_t)FlashSendCommandBuffer + eraseBytes;
    chains_erase[4].dma_bar = (uint32_t)FlashSendCommandBuffer + eraseBytes + 1U;
}

static void GPMI_DMAChainsInit()
{
    // ============================================Command Chains================================================
    //  Phase 1: Wait for ready;
    chains_cmd[0].dma_cmd       =   BF_APBH_CHn_CMD_CMDWORDS(1)         |          // 发送1个PIO命令到GPMI控制器
                                    BF_APBH_CHn_CMD_WAIT4ENDCMD(1)      |          // 完成当前命令之后再继续执行
                                    BF_APBH_CHn_CMD_NANDWAIT4READY(1)   |          // 等待NAND就绪后开始执行
                                    BF_APBH_CHn_CMD_NANDLOCK(0)         |          // 锁住NAND防止被其它DMA通道占用
                                    BF_APBH_CHn_CMD_CHAIN(1)            |          // 还有剩下的描述符链
                                    BV_FLD(APBH_CHn_CMD, COMMAND, NO_DMA_XFER);

    chains_cmd[0].dma_bar       =   0;

    chains_cmd[0].gpmi_ctrl0    =   BV_FLD(GPMI_CTRL0, COMMAND_MODE, WAIT_FOR_READY)            | // 当前模式：等待NAND就绪
                                    BF_GPMI_CTRL0_TIMEOUT_IRQ_EN(0)             |
                                    BF_GPMI_CTRL0_WORD_LENGTH(BV_GPMI_CTRL0_WORD_LENGTH__8_BIT) | // 8bit总线模式
                                    BV_FLD(GPMI_CTRL0, ADDRESS, NAND_DATA)                      | // 数据模式
                                    BF_GPMI_CTRL0_CS(CHIP_SEL);                                   // 片选

    chains_cmd[0].dma_nxtcmdar  =   (uint32_t)&chains_cmd[1];

    //  Phase 2: Send command and address; Lock the nand flash
    chains_cmd[1].dma_cmd       =   BF_APBH_CHn_CMD_XFER_COUNT(1 + 00000000)    | // 1字节命令 和剩下的地址数据
                                    BF_APBH_CHn_CMD_CMDWORDS(3)                 | // 发送3个PIO命令到GPMI控制器
                                    BF_APBH_CHn_CMD_WAIT4ENDCMD(1)              | // 等待NAND就绪后开始执行
                                    BF_APBH_CHn_CMD_SEMAPHORE(0)                |
                                    BF_APBH_CHn_CMD_NANDWAIT4READY(0)           |
                                    BF_APBH_CHn_CMD_NANDLOCK(1)                 |
                                    BF_APBH_CHn_CMD_IRQONCMPLT(0)               |
                                    BF_APBH_CHn_CMD_CHAIN(1)                    |
                                    BV_FLD(APBH_CHn_CMD, COMMAND, DMA_READ);      // 从内存读取，发送到NAND

    chains_cmd[1].dma_bar       =   (uint32_t)FlashSendCommandBuffer;

    chains_cmd[1].gpmi_ctrl0    =   BV_FLD(GPMI_CTRL0, COMMAND_MODE, WRITE)     | // 写入NAND
                                    BV_FLD(GPMI_CTRL0, WORD_LENGTH, 8_BIT)      |
                                    BV_FLD(GPMI_CTRL0, LOCK_CS, DISABLED)       |
                                    BF_GPMI_CTRL0_TIMEOUT_IRQ_EN(0)             |
                                    BF_GPMI_CTRL0_CS(CHIP_SEL)                  |
                                    BV_FLD(GPMI_CTRL0, ADDRESS, NAND_CLE)       |
                                    BF_GPMI_CTRL0_ADDRESS_INCREMENT(1)          | // 1 byte CMD before multi-byte ADDRESS
                                    BF_GPMI_CTRL0_XFER_COUNT(1 + 00000000);
    
    chains_cmd[1].gpmi_compare = 0;
    chains_cmd[1].gpmi_eccctrl = 0;

    chains_cmd[1].dma_nxtcmdar  =   (uint32_t)&chains_cmd[2];   //
    //  Phase 3: Readback command result;    
    chains_cmd[2].dma_cmd       =   BF_APBH_CHn_CMD_XFER_COUNT(6)        |  //Readback bytes
                                    BF_APBH_CHn_CMD_CMDWORDS(3)                 |
                                    BF_APBH_CHn_CMD_WAIT4ENDCMD(0)              |
                                    BF_APBH_CHn_CMD_SEMAPHORE(0)                |
                                    BF_APBH_CHn_CMD_NANDWAIT4READY(0)           |
                                    BF_APBH_CHn_CMD_NANDLOCK(0)                 |
                                    BF_APBH_CHn_CMD_IRQONCMPLT(0)               |
                                    BF_APBH_CHn_CMD_CHAIN(1)                    |
                                    BV_FLD(APBH_CHn_CMD, COMMAND, DMA_WRITE);

    chains_cmd[2].dma_bar       =   (uint32_t)FlashRecCommandBuffer; // READ-ID

    chains_cmd[2].gpmi_ctrl0    =   BV_FLD(GPMI_CTRL0, COMMAND_MODE, READ)      |
                                    BV_FLD(GPMI_CTRL0, WORD_LENGTH, 8_BIT)      |
                                    BV_FLD(GPMI_CTRL0, LOCK_CS, DISABLED)       |
                                    BF_GPMI_CTRL0_TIMEOUT_IRQ_EN(0)             |
                                    BF_GPMI_CTRL0_CS(CHIP_SEL)                  |
                                    BV_FLD(GPMI_CTRL0, ADDRESS, NAND_DATA)      |
                                    BF_GPMI_CTRL0_ADDRESS_INCREMENT(0)          |
                                    BF_GPMI_CTRL0_XFER_COUNT(6);                    // READ-ID bytes

    chains_cmd[2].gpmi_compare = 0;
    chains_cmd[2].gpmi_eccctrl = 0;

    chains_cmd[2].dma_nxtcmdar = (reg32_t)&chains_cmd[3];

    //  Phase 4: Terminate;  

    chains_cmd[3].dma_cmd      =    BF_APBH_CHn_CMD_IRQONCMPLT(1)                   |
                                    BF_APBH_CHn_CMD_WAIT4ENDCMD(1)                  |
                                    BF_APBH_CHn_CMD_SEMAPHORE(1)                    |  
                                    BV_FLD(APBH_CHn_CMD, COMMAND, NO_DMA_XFER);

    chains_cmd[3].dma_bar = 0;
    chains_cmd[3].dma_nxtcmdar = 0;

    // ============================================Read Chains================================================
    //  Phase 1: issue NAND read setup command (CLE/ALE);
    chains_read[0].dma_cmd          =   BF_APBH_CHn_CMD_XFER_COUNT(1 + 4)   |       // point to the next descriptor
                                        BF_APBH_CHn_CMD_CMDWORDS(3)         |       // send 3 words to the GPMI
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(1)      |       // wait for command to finish before continuing
                                        BF_APBH_CHn_CMD_SEMAPHORE(0)        |       
                                        BF_APBH_CHn_CMD_NANDWAIT4READY(0)   |       
                                        BF_APBH_CHn_CMD_NANDLOCK(1)         |       
                                        BF_APBH_CHn_CMD_IRQONCMPLT(0)       |       
                                        BF_APBH_CHn_CMD_CHAIN(1)            |       // follow chain to next command
                                        BV_FLD(APBH_CHn_CMD, COMMAND, DMA_READ);    // read data from DMA, write to NAND

    chains_read[0].dma_bar          =   (uint32_t)FlashSendCommandBuffer;

    chains_read[0].gpmi_ctrl0       =   BV_FLD(GPMI_CTRL0, COMMAND_MODE, WRITE) |
                                        BV_FLD(GPMI_CTRL0, WORD_LENGTH, 8_BIT)  |
                                        BV_FLD(GPMI_CTRL0, LOCK_CS, ENABLED)    |
                                        BF_GPMI_CTRL0_CS(CHIP_SEL)              |
                                        BF_GPMI_CTRL0_TIMEOUT_IRQ_EN(1)             |
                                        BV_FLD(GPMI_CTRL0, ADDRESS, NAND_CLE)   |
                                        BF_GPMI_CTRL0_ADDRESS_INCREMENT(1)      |
                                        BF_GPMI_CTRL0_XFER_COUNT(1 + 4);            

    chains_read[0].gpmi_compare     =   0;

    chains_read[0].gpmi_eccctrl     =   BV_FLD(GPMI_ECCCTRL, ENABLE_ECC, DISABLE); // disable the ECC

    chains_read[0].dma_nxtcmdar     =   (uint32_t)&chains_read[1];

    //  Phase 2: issue NAND read execute command (CLE);
    
    chains_read[1].dma_cmd          =   BF_APBH_CHn_CMD_XFER_COUNT(1)       |       // 1 byte read command
                                        BF_APBH_CHn_CMD_CMDWORDS(1)         |       // send 1 word to GPMI
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(1)      |       // wait for command to finish before continuing
                                        BF_APBH_CHn_CMD_SEMAPHORE(0)        |       
                                        BF_APBH_CHn_CMD_NANDWAIT4READY(0)   |       
                                        BF_APBH_CHn_CMD_NANDLOCK(1)         |       // prevent other DMA channels from taking over
                                        BF_APBH_CHn_CMD_IRQONCMPLT(0)       |       
                                        BF_APBH_CHn_CMD_CHAIN(1)            |       // follow chain to next command
                                        BV_FLD(APBH_CHn_CMD, COMMAND, DMA_READ);    // read data from DMA, write to NAND

    chains_read[1].dma_bar          =   ((uint32_t)FlashSendCommandBuffer) + 5;     // point to byte 6, read execute command

    chains_read[1].gpmi_ctrl0       =   BV_FLD(GPMI_CTRL0, COMMAND_MODE, WRITE)     |   // write to the NAND
                                        BV_FLD(GPMI_CTRL0, WORD_LENGTH, 8_BIT)      |
                                        BV_FLD(GPMI_CTRL0, LOCK_CS, DISABLED)       |
                                        BF_GPMI_CTRL0_CS(CHIP_SEL)                  |   // must correspond to NAND CS used
                                        BV_FLD(GPMI_CTRL0, ADDRESS, NAND_CLE)       |
                                        BF_GPMI_CTRL0_TIMEOUT_IRQ_EN(1)             |
                                        BF_GPMI_CTRL0_ADDRESS_INCREMENT(0)          |
                                        BF_GPMI_CTRL0_XFER_COUNT(1);                      // 1 byte command

    chains_read[1].dma_nxtcmdar     =   (uint32_t)&chains_read[2];                // point to the next descriptor


    //  Phase 3: wait for ready (DATA);
    chains_read[2].dma_cmd          =   BF_APBH_CHn_CMD_XFER_COUNT(0)       |       // no dma transfer
                                        BF_APBH_CHn_CMD_CMDWORDS(1)         |       // send 1 word to GPMI
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(1)      |       // wait for command to finish before continuing
                                        BF_APBH_CHn_CMD_SEMAPHORE(0)        |       
                                        BF_APBH_CHn_CMD_NANDWAIT4READY(1)   |       // wait for nand to be ready
                                        BF_APBH_CHn_CMD_NANDLOCK(1)         |       // relinquish nand lock
                                        BF_APBH_CHn_CMD_IRQONCMPLT(0)       |       
                                        BF_APBH_CHn_CMD_CHAIN(1)            |       // follow chain to next command
                                        BV_FLD(APBH_CHn_CMD, COMMAND, NO_DMA_XFER); // no dma transfer

    chains_read[2].dma_bar          =   0; // field not used
            // 1 word sent to the GPMI
    chains_read[2].gpmi_ctrl0       =   BV_FLD(GPMI_CTRL0, COMMAND_MODE, WAIT_FOR_READY)    | // wait for NAND ready
                                        BV_FLD(GPMI_CTRL0, WORD_LENGTH, 8_BIT)              |
                                        BV_FLD(GPMI_CTRL0, LOCK_CS, DISABLED)               |
                                        BF_GPMI_CTRL0_CS(CHIP_SEL)                          | // must correspond to NAND CS used
                                        BV_FLD(GPMI_CTRL0, ADDRESS, NAND_DATA)              |
                                        BF_GPMI_CTRL0_ADDRESS_INCREMENT(0)                  |
                                        BF_GPMI_CTRL0_TIMEOUT_IRQ_EN(1)             |
                                        BF_GPMI_CTRL0_XFER_COUNT(0);

    chains_read[2].dma_nxtcmdar     =   (uint32_t)&chains_read[3];    // point to the next descriptor


    //  Phase 4: psense compare (time out check);
    chains_read[3].dma_cmd          =   BF_APBH_CHn_CMD_XFER_COUNT(0)               |   // no dma transfer
                                        BF_APBH_CHn_CMD_CMDWORDS(0)                 |   // no words sent to GPMI
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(0)              |   // do not wait to continue
                                        BF_APBH_CHn_CMD_SEMAPHORE(0)                |
                                        BF_APBH_CHn_CMD_NANDWAIT4READY(0)           |
                                        BF_APBH_CHn_CMD_NANDLOCK(1)                 |
                                        BF_APBH_CHn_CMD_IRQONCMPLT(0)               |
                                        BF_APBH_CHn_CMD_CHAIN(1)                    |   // follow chain to next command
                                        BV_FLD(APBH_CHn_CMD, COMMAND, DMA_SENSE);       // perform a sense check

    chains_read[3].dma_bar          =   (uint32_t)&chains_read[8];                      // if sense check fails, branch to error handler

    chains_read[3].dma_nxtcmdar     =   (uint32_t)&chains_read[4];                      // point to the next descriptor



    //  Phase 5: read 2K page plus 19 byte meta-data Nand data and send it to ECC block (DATA);
    chains_read[4].dma_cmd          =   BF_APBH_CHn_CMD_XFER_COUNT(0)       |           // no dma transfer
                                        BF_APBH_CHn_CMD_CMDWORDS(6)         |           // send 6 words to GPMI
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(1)      |           // wait for command to finish beforecontinuing
                                        BF_APBH_CHn_CMD_SEMAPHORE(0)        |
                                        BF_APBH_CHn_CMD_NANDWAIT4READY(0)   |
                                        BF_APBH_CHn_CMD_NANDLOCK(1)         |           // prevent other DMA channels from taking over
                                        BF_APBH_CHn_CMD_IRQONCMPLT(0)       |           // ECC block generates ecc8 interrupt on completion
                                        BF_APBH_CHn_CMD_CHAIN(1)            |           // follow chain to next command
                                        BV_FLD(APBH_CHn_CMD, COMMAND, NO_DMA_XFER);     // no DMA transfer, ECC block handlestransfer

    chains_read[4].dma_bar          =   0;                                              // field not used
    // 6 words sent to the GPMI
    chains_read[4].gpmi_ctrl0       =   BV_FLD(GPMI_CTRL0, COMMAND_MODE, READ)      |   // read from the NAND
                                        BV_FLD(GPMI_CTRL0, WORD_LENGTH, 8_BIT)      |
                                        BV_FLD(GPMI_CTRL0, LOCK_CS, DISABLED)       |
                                        BF_GPMI_CTRL0_CS(CHIP_SEL)                  |   // must correspond to NAND CS used
                                        BV_FLD(GPMI_CTRL0, ADDRESS, NAND_DATA)      |
                                        BF_GPMI_CTRL0_ADDRESS_INCREMENT(0)          |
                                        BF_GPMI_CTRL0_XFER_COUNT(4 * (512 + 9) + (19 + 9)); 
                                        // 2K PAGE SIZE four 512 byte data blocks (plusparity, t = 4) 
                                        // and one 19 byte aux block (plusparity, t = 4)

    chains_read[4].gpmi_compare     =   0; // field not used but necessary to seteccctrl

    // GPMI ECCCTRL PIO This launches the 2K byte transfer through ECC8’s
    // bus master. Setting the ECC_ENABLE bit redirects the data flow
    // within the GPMI so that read data flows to the ECC8 engine instead
    // of flowing to the GPMI’s DMA channel.

    chains_read[4].gpmi_eccctrl     =   BV_FLD(GPMI_ECCCTRL, ECC_CMD, DECODE_4_BIT) |   // specify t = 4 mode
                                        BV_FLD(GPMI_ECCCTRL, ENABLE_ECC, ENABLE)    |   // enable ECC module
                                        BF_GPMI_ECCCTRL_BUFFER_MASK(0X10F);             // read all 4 data blocks and 1 aux block
    
    chains_read[4].gpmi_ecccount    =   BF_GPMI_ECCCOUNT_COUNT(4 * (512 + 9) + (19 + 9)); 
                                        // 2K PAGE SIZE specify number of bytes read from NAND

    chains_read[4].gpmi_aux_ptr     =   (uint32_t)GPMI_AuxiliaryBuffer; 
                                        // pointer for the 19 byte aux area + parity and syndrome bytes 
	                                    // for both data and aux blocks.

    chains_read[4].gpmi_data_ptr    =   00000000;  

    chains_read[4].dma_nxtcmdar     =   (uint32_t)&chains_read[5];                  // point to the next descriptor

    //  Phase 6: disable ECC block;
    chains_read[5].dma_cmd          =   BF_APBH_CHn_CMD_XFER_COUNT(0)               |   // no dma transfer
                                        BF_APBH_CHn_CMD_CMDWORDS(3)                 |   // send 3 words to GPMI
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(1)              |   // wait for command to finish before continuing
                                        BF_APBH_CHn_CMD_SEMAPHORE(0)                |
                                        BF_APBH_CHn_CMD_NANDWAIT4READY(1)           |   // wait for nand to be ready
                                        BF_APBH_CHn_CMD_NANDLOCK(1)                 |   // need nand lock to be thread safe while turnoff ECC8
                                        BF_APBH_CHn_CMD_IRQONCMPLT(0)               |
                                        BF_APBH_CHn_CMD_CHAIN(1)                    |   // follow chain to next command
                                        BV_FLD(APBH_CHn_CMD, COMMAND, NO_DMA_XFER);     // no dma transfer
    chains_read[5].dma_bar          =   0;                                              // field not used
    
    chains_read[5].gpmi_ctrl0       =   BV_FLD(GPMI_CTRL0, COMMAND_MODE, WAIT_FOR_READY)    |
                                        BV_FLD(GPMI_CTRL0, WORD_LENGTH, 8_BIT)              |
                                        BV_FLD(GPMI_CTRL0, LOCK_CS, DISABLED)               |
                                        BF_GPMI_CTRL0_CS(CHIP_SEL)                          | // must correspond to NAND CS used
                                        BV_FLD(GPMI_CTRL0, ADDRESS, NAND_DATA)              |
                                        BF_GPMI_CTRL0_ADDRESS_INCREMENT(0)                  |
                                        
                                        BF_GPMI_CTRL0_XFER_COUNT(0);

    chains_read[5].gpmi_compare     =   0;                                          // field not used but necessary to set eccctrl
    chains_read[5].gpmi_eccctrl     =   BV_FLD(GPMI_ECCCTRL, ENABLE_ECC, DISABLE);  // disable the ECC block

    chains_read[5].dma_nxtcmdar     =   (uint32_t)&chains_read[6];                      // point to the next descriptor

    
    //  Phase 7: deassert nand lock;
    chains_read[6].dma_cmd          =   BF_APBH_CHn_CMD_XFER_COUNT(0)               |       // no dma transfer
                                        BF_APBH_CHn_CMD_CMDWORDS(0)                 |       // no words sent to GPMI
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(1)              |       // wait for command to finish before continuing
                                        BF_APBH_CHn_CMD_SEMAPHORE(0)                |
                                        BF_APBH_CHn_CMD_NANDWAIT4READY(0)           |
                                        BF_APBH_CHn_CMD_NANDLOCK(0)                 |       // relinquish nand lock
                                        BF_APBH_CHn_CMD_IRQONCMPLT(0)               |       // ECC8 engine generates interrupt
                                        BF_APBH_CHn_CMD_CHAIN(1)                    |       // terminate DMA chain processing
                                        BV_FLD(APBH_CHn_CMD, COMMAND, NO_DMA_XFER);         // no dma transfer
    chains_read[6].dma_bar          =   0;                                  // field not used
    chains_read[6].dma_nxtcmdar     =   (uint32_t)&chains_read[7];                      


    //  Phase 8: Terminate;
    chains_read[7].dma_cmd          =   BF_APBH_CHn_CMD_IRQONCMPLT(1)               |
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(0)              |
                                        BF_APBH_CHn_CMD_SEMAPHORE(1)                |
                                        BV_FLD(APBH_CHn_CMD, COMMAND, NO_DMA_XFER);

    chains_read[7].dma_bar          =   0;
    chains_read[7].dma_nxtcmdar     =   0;

    //  ERROR Brunch;
    chains_read[8].dma_cmd          =   BF_APBH_CHn_CMD_IRQONCMPLT(1)               |
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(0)              |
                                        BF_APBH_CHn_CMD_SEMAPHORE(1)                |
                                        BV_FLD(APBH_CHn_CMD, COMMAND, NO_DMA_XFER);

    chains_read[8].dma_bar          =   0;
    chains_read[8].dma_nxtcmdar     =   0;




    // ============================================Write Chains================================================
    //  Phase 1: issue NAND write setup command (CLE/ALE);

    chains_write[0].dma_nxtcmdar    =   (uint32_t)&chains_write[1];
    chains_write[0].dma_cmd         =   BF_APBH_CHn_CMD_XFER_COUNT(1 + 4)       |       // 1 byte command, 4 byte address
                                        BF_APBH_CHn_CMD_CMDWORDS(3)             |       // send 3 words to the GPMI
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(1)          |       // wait for command to finish before continuing
                                        BF_APBH_CHn_CMD_SEMAPHORE(0)            |
                                        BF_APBH_CHn_CMD_NANDWAIT4READY(0)       |
                                        BF_APBH_CHn_CMD_NANDLOCK(1)             |       // prevent other DMA channels from taking over
                                        BF_APBH_CHn_CMD_IRQONCMPLT(0)           |
                                        BF_APBH_CHn_CMD_CHAIN(1)                |       // follow chain to next command
                                        BV_FLD(APBH_CHn_CMD, COMMAND, DMA_READ);        // read data from DMA, write to NAND

    chains_write[0].dma_bar         =   (uint32_t)FlashSendCommandBuffer;               // byte 0 write setup, bytes 1 - 4 NAND address
    chains_write[0].gpmi_ctrl0      =   BV_FLD(GPMI_CTRL0, COMMAND_MODE, WRITE) |       // write to the NAND
                                        BV_FLD(GPMI_CTRL0, WORD_LENGTH, 8_BIT)  |
                                        BV_FLD(GPMI_CTRL0, LOCK_CS, ENABLED)    |
                                        BF_GPMI_CTRL0_CS(CHIP_SEL)              |       // must correspond to NAND CS used
                                        BV_FLD(GPMI_CTRL0, ADDRESS, NAND_CLE)   |
                                        BF_GPMI_CTRL0_ADDRESS_INCREMENT(1)      |       // send command and address
                                        BF_GPMI_CTRL0_XFER_COUNT(1 + 4);                // 1 byte command, 4 byte address

    chains_write[0].gpmi_compare    =   0;                             // field not used but necessary to set eccctrl
    chains_write[0].gpmi_eccctrl    =   BV_FLD(GPMI_ECCCTRL, ENABLE_ECC, DISABLE);      // disable the ECC block


    //  Phase 2: write the data payload (DATA)
    
    chains_write[1].dma_nxtcmdar    =   (uint32_t)&chains_write[2];                 // point to the next descriptor
    chains_write[1].dma_cmd         =   BF_APBH_CHn_CMD_XFER_COUNT(4 * 512)     |       // NOTE: DMA transfer only the data payload
                                        BF_APBH_CHn_CMD_CMDWORDS(4)             |       // send 4 words to the GPMI
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(0)          |       // DON’T wait to end, wait in the next descriptor
                                        BF_APBH_CHn_CMD_SEMAPHORE(0)            |
                                        BF_APBH_CHn_CMD_NANDWAIT4READY(0)       |
                                        BF_APBH_CHn_CMD_NANDLOCK(1)             |       // maintain resource lock
                                        BF_APBH_CHn_CMD_IRQONCMPLT(0)           |
                                        BF_APBH_CHn_CMD_CHAIN(1)                |       // follow chain to next command
                                        BV_FLD(APBH_CHn_CMD, COMMAND, DMA_READ);        // read data from DMA, write to NAND

    chains_write[1].dma_bar         =   00000000;                               //DATA               

    chains_write[1].gpmi_ctrl0      =   BV_FLD(GPMI_CTRL0, COMMAND_MODE, WRITE) |       // write to the NAND
                                        BV_FLD(GPMI_CTRL0, WORD_LENGTH, 8_BIT)  |
                                        BV_FLD(GPMI_CTRL0, LOCK_CS, ENABLED)    |
                                        BF_GPMI_CTRL0_CS(CHIP_SEL)              |       // must correspond to NAND CS used
                                        BV_FLD(GPMI_CTRL0, ADDRESS, NAND_DATA)  |
                                        BF_GPMI_CTRL0_ADDRESS_INCREMENT(0)      |
                                        BF_GPMI_CTRL0_XFER_COUNT(4 * 512 + 19);         
                                        // NOTE: this field contains the total amount                      
                                        // DMA transferred (4 data and 1 aux blocks)
                                        // to GPMI
    chains_write[1].gpmi_compare    =   0;                                              // field not used but necessary to set eccctrl
    chains_write[1].gpmi_eccctrl    =   BV_FLD(GPMI_ECCCTRL, ECC_CMD, ENCODE_4_BIT) |   // specify t = 4 mode
                                        BV_FLD(GPMI_ECCCTRL, ENABLE_ECC, ENABLE)    |   // enable ECC module
                                        BF_GPMI_ECCCTRL_BUFFER_MASK(0x10F);             // write all 8 data blocks and 1 aux block
                                                                                        
                                                                                        
    chains_write[1].gpmi_ecccount   =   BF_GPMI_ECCCOUNT_COUNT(4 * (512 + 9) + (19 + 9)); // specify number of bytes written to NAND
    // NOTE: the extra 4*(9)+9 bytes are parity
    // bytes generated by the ECC block.



    // Phase 3: write the aux payload (DATA)
    
    chains_write[2].dma_nxtcmdar    =   (uint32_t)&chains_write[3];             // point to the next descriptor
    chains_write[2].dma_cmd         =   BF_APBH_CHn_CMD_XFER_COUNT(19)      |       // NOTE: DMA transfer only the aux block
                                        BF_APBH_CHn_CMD_CMDWORDS(0)         |       // no words sent to GPMI
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(1)      |       // wait for command to finish before continuing
                                        BF_APBH_CHn_CMD_SEMAPHORE(0)        |
                                        BF_APBH_CHn_CMD_NANDWAIT4READY(0)   |
                                        BF_APBH_CHn_CMD_NANDLOCK(1)         |       // maintain resource lock
                                        BF_APBH_CHn_CMD_IRQONCMPLT(0)       |
                                        BF_APBH_CHn_CMD_CHAIN(1)            |       // follow chain to next command
                                        BV_FLD(APBH_CHn_CMD, COMMAND, DMA_READ);    // read data from DMA, write to NAND

    chains_write[2].dma_bar         =   00000000;                               //PAYLOAD DATA   

    // Phase 4: issue NAND write execute command (CLE)
    
    chains_write[3].dma_nxtcmdar    =   (uint32_t)&chains_write[4];                 // point to the next descriptor
    chains_write[3].dma_cmd         =   BF_APBH_CHn_CMD_XFER_COUNT(1)       |           // 1 byte command
                                        BF_APBH_CHn_CMD_CMDWORDS(3)         |           // send 3 words to the GPMI
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(1)      |           // wait for command to finish before continuing
                                        BF_APBH_CHn_CMD_SEMAPHORE(0)        |   
                                        BF_APBH_CHn_CMD_NANDWAIT4READY(0)   |   
                                        BF_APBH_CHn_CMD_NANDLOCK(1)         |           // maintain resource lock
                                        BF_APBH_CHn_CMD_IRQONCMPLT(0)       |   
                                        BF_APBH_CHn_CMD_CHAIN(1)            |           // follow chain to next command
                                        BV_FLD(APBH_CHn_CMD, COMMAND, DMA_READ);        // read data from DMA, write to NAND
    chains_write[3].dma_bar         =   ((uint32_t)FlashSendCommandBuffer) + 5;         // point to byte 6, write execute command
                                                                                        // 3 words sent to the GPMI

    chains_write[3].gpmi_ctrl0      =   BV_FLD(GPMI_CTRL0, COMMAND_MODE, WRITE)     |   // write to the NAND
                                        BV_FLD(GPMI_CTRL0, WORD_LENGTH, 8_BIT)      |
                                        BV_FLD(GPMI_CTRL0, LOCK_CS, ENABLED)        |
                                        BF_GPMI_CTRL0_CS(CHIP_SEL)                  |   // must correspond to NAND CS used
                                        BV_FLD(GPMI_CTRL0, ADDRESS, NAND_CLE)       |
                                        BF_GPMI_CTRL0_ADDRESS_INCREMENT(0)          |
                                        BF_GPMI_CTRL0_XFER_COUNT(1);                    // 1 byte command

    chains_write[3].gpmi_compare    =   0;                                              // field not used but necessary to set eccctrl
    chains_write[3].gpmi_eccctrl    =   BV_FLD(GPMI_ECCCTRL, ENABLE_ECC, DISABLE);      // disable the ECC block


    // Phase 5: wait for ready (CLE);
    chains_write[4].dma_nxtcmdar    =   (uint32_t)&chains_write[5];                 // point to the next descriptor
    chains_write[4].dma_cmd         =   BF_APBH_CHn_CMD_XFER_COUNT(0)           |       // no dma transfer
                                        BF_APBH_CHn_CMD_CMDWORDS(1)             |       // send 1 word to the GPMI
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(1)          |       // wait for command to finish before continuing
                                        BF_APBH_CHn_CMD_SEMAPHORE(0)            |
                                        BF_APBH_CHn_CMD_NANDWAIT4READY(1)       |       // wait for nand to be ready
                                        BF_APBH_CHn_CMD_NANDLOCK(0)             |       // relinquish nand lock
                                        BF_APBH_CHn_CMD_IRQONCMPLT(0)           |
                                        BF_APBH_CHn_CMD_CHAIN(1)                |       // follow chain to next command
                                        BV_FLD(APBH_CHn_CMD, COMMAND, NO_DMA_XFER);     // no dma transfer
    chains_write[4].dma_bar         =   0;                         // field not used

    // 1 word sent to the GPMI
    chains_write[4].gpmi_ctrl0      =   BV_FLD(GPMI_CTRL0, COMMAND_MODE, WAIT_FOR_READY)    | // wait for NAND ready
                                        BV_FLD(GPMI_CTRL0, WORD_LENGTH, 8_BIT)              |
                                        BV_FLD(GPMI_CTRL0, LOCK_CS, DISABLED)               |
                                        BF_GPMI_CTRL0_CS(CHIP_SEL)                          | // must correspond to NAND CS used
                                        BV_FLD(GPMI_CTRL0, ADDRESS, NAND_DATA)              |
                                        BF_GPMI_CTRL0_ADDRESS_INCREMENT(0)                  |
                                        BF_GPMI_CTRL0_XFER_COUNT(0);


    // Phase 6: psense compare (time out check)
    chains_write[5].dma_nxtcmdar    =   (uint32_t)&chains_write[6];                     // point to the next descriptor
    chains_write[5].dma_cmd         =   BF_APBH_CHn_CMD_XFER_COUNT(0)       |           // no dma transfer
                                        BF_APBH_CHn_CMD_CMDWORDS(0)         |           // no words sent to GPMI
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(0)      |           // do not wait to continue
                                        BF_APBH_CHn_CMD_SEMAPHORE(0)        |
                                        BF_APBH_CHn_CMD_NANDWAIT4READY(0)   |
                                        BF_APBH_CHn_CMD_NANDLOCK(0)         |
                                        BF_APBH_CHn_CMD_IRQONCMPLT(0)       |
                                        BF_APBH_CHn_CMD_CHAIN(1)            |           // follow chain to next command
                                        BV_FLD(APBH_CHn_CMD, COMMAND, DMA_SENSE);       // perform a sense check
    chains_write[5].dma_bar = (uint32_t)&chains_write[10];          // if sense check fails, branch to error handler
    

    // Phase 7: issue NAND status command (CLE)
    chains_write[6].dma_nxtcmdar    =   (uint32_t)&chains_write[7];                 // point to the next descriptor
    chains_write[6].dma_cmd         =   BF_APBH_CHn_CMD_XFER_COUNT(1)       |       // 1 byte command
                                        BF_APBH_CHn_CMD_CMDWORDS(3)         |       // send 3 words to the GPMI
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(1)      |       // wait for command to finish before continuing
                                        BF_APBH_CHn_CMD_SEMAPHORE(0)        |   
                                        BF_APBH_CHn_CMD_NANDWAIT4READY(0)   |   
                                        BF_APBH_CHn_CMD_NANDLOCK(1)         |       // prevent other DMA channels from taking over
                                        BF_APBH_CHn_CMD_IRQONCMPLT(0)       |   
                                        BF_APBH_CHn_CMD_CHAIN(1)            |       // follow chain to next command
                                        BV_FLD(APBH_CHn_CMD, COMMAND, DMA_READ);    // read data from DMA, write to NAND

    chains_write[6].dma_bar = ((uint32_t)FlashSendCommandBuffer) + 6; // point to byte 6, status command
    chains_write[6].gpmi_compare    =   0;                                              // field not used but necessary to set eccctrl
    chains_write[6].gpmi_eccctrl    =   BV_FLD(GPMI_ECCCTRL, ENABLE_ECC, DISABLE);      // disable the ECC block
                                                                                        // 3 words sent to the GPMI
    chains_write[6].gpmi_ctrl0      =   BV_FLD(GPMI_CTRL0, COMMAND_MODE, WRITE)     |   // write to the NAND
                                        BV_FLD(GPMI_CTRL0, WORD_LENGTH, 8_BIT)      |
                                        BV_FLD(GPMI_CTRL0, LOCK_CS, ENABLED)        |
                                        BF_GPMI_CTRL0_CS(CHIP_SEL)                  |   // must correspond to NAND CS used
                                        BV_FLD(GPMI_CTRL0, ADDRESS, NAND_CLE)       |
                                        BF_GPMI_CTRL0_ADDRESS_INCREMENT(0)          |
                                        BF_GPMI_CTRL0_XFER_COUNT(1);                    // 1 byte command


    // Phase 8: read status and compare (DATA);
    chains_write[7].dma_nxtcmdar    =   (uint32_t)&chains_write[8];                     // point to the next descriptor
    chains_write[7].dma_cmd         =   BF_APBH_CHn_CMD_XFER_COUNT(0)       |           // no dma transfer
                                        BF_APBH_CHn_CMD_CMDWORDS(2)         |           // send 2 words to the GPMI
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(1)      |           // wait for command to finish before continuing
                                        BF_APBH_CHn_CMD_SEMAPHORE(0)        |
                                        BF_APBH_CHn_CMD_NANDWAIT4READY(0)   |
                                        BF_APBH_CHn_CMD_NANDLOCK(1)         |           // maintain resource lock
                                        BF_APBH_CHn_CMD_IRQONCMPLT(0)       |
                                        BF_APBH_CHn_CMD_CHAIN(1)            |           // follow chain to next command
                                        BV_FLD(APBH_CHn_CMD, COMMAND, NO_DMA_XFER);     // no dma transfer
    chains_write[7].dma_bar         =   0;                                  // field not used
    // 2 word sent to the GPMI
    chains_write[7].gpmi_ctrl0      =   BV_FLD(GPMI_CTRL0, COMMAND_MODE, READ_AND_COMPARE)  |   // read from the NAND and compare to expect
                                        BV_FLD(GPMI_CTRL0, WORD_LENGTH, 8_BIT)              |
                                        BV_FLD(GPMI_CTRL0, LOCK_CS, DISABLED)               |
                                        BF_GPMI_CTRL0_CS(CHIP_SEL)                          | // must correspond to NAND CS used
                                        BV_FLD(GPMI_CTRL0, ADDRESS, NAND_DATA)              |
                                        BF_GPMI_CTRL0_ADDRESS_INCREMENT(0)                  |
                                        BF_GPMI_CTRL0_XFER_COUNT(1);

    chains_write[7].gpmi_compare    =   MASK_AND_REFERENCE_VALUE;   // NOTE: mask and reference values are NAND
                                                                    //       SPECIFIC to evaluate the NAND status

    // Phase 9: psense compare (time out check);
    chains_write[8].dma_nxtcmdar    =   (uint32_t)&chains_write[9];                 // point to the next descriptor
    chains_write[8].dma_cmd         =   BF_APBH_CHn_CMD_XFER_COUNT(0)       |       // no dma transfer
                                        BF_APBH_CHn_CMD_CMDWORDS(0)         |       // no words sent to GPMI
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(0)      |       // do not wait to continue
                                        BF_APBH_CHn_CMD_SEMAPHORE(0)        |
                                        BF_APBH_CHn_CMD_NANDWAIT4READY(0)   |
                                        BF_APBH_CHn_CMD_NANDLOCK(0)         |       // relinquish nand lock
                                        BF_APBH_CHn_CMD_IRQONCMPLT(0)       |
                                        BF_APBH_CHn_CMD_CHAIN(1)            |       // follow chain to next command
                                        BV_FLD(APBH_CHn_CMD, COMMAND, DMA_SENSE);   // perform a sense check
    chains_write[8].dma_bar         =   (uint32_t)&chains_write[10];                // if sense check fails, branch to error handler


    // Phase 10: emit GPMI interrupt
    chains_write[9].dma_nxtcmdar    =   0;          // not used since this is last descriptor
    chains_write[9].dma_cmd         =   BF_APBH_CHn_CMD_XFER_COUNT(0)               |   // no dma transfer
                                        BF_APBH_CHn_CMD_CMDWORDS(0)                 |   // no words sent to GPMI
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(0)              |   // do not wait to continue
                                        BF_APBH_CHn_CMD_SEMAPHORE(1)                |
                                        BF_APBH_CHn_CMD_NANDWAIT4READY(0)           |
                                        BF_APBH_CHn_CMD_NANDLOCK(0)                 |
                                        BF_APBH_CHn_CMD_IRQONCMPLT(1)               |   // emit GPMI interrupt
                                        BF_APBH_CHn_CMD_CHAIN(0)                    |   // terminate DMA chain processing
                                        BV_FLD(APBH_CHn_CMD, COMMAND, NO_DMA_XFER);     // no dma transfer
    chains_write[9].dma_bar         =   0;


    //  ERROR Brunch;
    chains_write[10].dma_cmd          =   BF_APBH_CHn_CMD_IRQONCMPLT(1)               |
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(0)              |
                                        BF_APBH_CHn_CMD_SEMAPHORE(1)                |
                                        BV_FLD(APBH_CHn_CMD, COMMAND, NO_DMA_XFER);

    chains_write[10].dma_bar          =   0;
    chains_write[10].dma_nxtcmdar     =   0;

    // ============================================Erase Chains================================================
    //  Phase 1: issue NAND erase setup command (CLE/ALE);
    chains_erase[0].dma_nxtcmdar    =   (uint32_t)&chains_erase[1];
    chains_erase[0].dma_cmd         =   BF_APBH_CHn_CMD_XFER_COUNT(1 + 2)           |   // 1 byte command, 2 byte block address (updated by GPMI_UpdateAddressCycles)
                                        BF_APBH_CHn_CMD_CMDWORDS(3)                 |   // send 3 words to the GPMI
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(1)              |   // wait for command to finish before continuing
                                        BF_APBH_CHn_CMD_SEMAPHORE(0)                |
                                        BF_APBH_CHn_CMD_NANDWAIT4READY(0)           |
                                        BF_APBH_CHn_CMD_NANDLOCK(1)                 |   // prevent other DMA channels from taking over
                                        BF_APBH_CHn_CMD_IRQONCMPLT(0)               |
                                        BF_APBH_CHn_CMD_CHAIN(1)                    |   // follow chain to next command
                                        BV_FLD(APBH_CHn_CMD, COMMAND, DMA_READ);        // read data from DMA, write to NAND

    chains_erase[0].dma_bar         =   ((uint32_t)FlashSendCommandBuffer) + 0;       // byte 0 erase setup, bytes 1..rowBytes NAND row address
                                                                                        // 3 words sent to the GPMI
    chains_erase[0].gpmi_ctrl0      =   BV_FLD(GPMI_CTRL0, COMMAND_MODE, WRITE)     |   // write to the NAND
                                        BV_FLD(GPMI_CTRL0, WORD_LENGTH, 8_BIT)      |
                                        BV_FLD(GPMI_CTRL0, LOCK_CS, ENABLED)        |
                                        BF_GPMI_CTRL0_CS(CHIP_SEL)                  |   // must correspond to NAND CS used
                                        BV_FLD(GPMI_CTRL0, ADDRESS, NAND_CLE)       |
                                        BF_GPMI_CTRL0_ADDRESS_INCREMENT(1)          |   // send command and address
                                        BF_GPMI_CTRL0_XFER_COUNT(1 + 2);                // 1 byte command, 2 byte address
    chains_erase[0].gpmi_compare    =   (uint32_t)NULL;                             // field not used but necessary to set eccctrl
    chains_erase[0].gpmi_eccctrl    =   BV_FLD(GPMI_ECCCTRL, ENABLE_ECC, DISABLE);      // disable the ECC block


    //  Phase 2: issue NAND erase conform command (CLE/ALE);


    chains_erase[1].dma_nxtcmdar    =   (uint32_t)&chains_erase[2];                 // point to the next descriptor
    chains_erase[1].dma_cmd         =   BF_APBH_CHn_CMD_XFER_COUNT(1)               |   // 1 byte command
                                        BF_APBH_CHn_CMD_CMDWORDS(3)                 |   // send 3 words to the GPMI
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(1)              |   // wait for command to finish before continuing
                                        BF_APBH_CHn_CMD_SEMAPHORE(0)                |
                                        BF_APBH_CHn_CMD_NANDWAIT4READY(0)           |
                                        BF_APBH_CHn_CMD_NANDLOCK(1)                 |   // maintain resource lock
                                        BF_APBH_CHn_CMD_IRQONCMPLT(0)               |
                                        BF_APBH_CHn_CMD_CHAIN(1)                    |   // follow chain to next command
                                        BV_FLD(APBH_CHn_CMD, COMMAND, DMA_READ);        // read data from DMA, write to NAND
    chains_erase[1].dma_bar         =   ((uint32_t)FlashSendCommandBuffer) + 3;       // point to erase confirm command
                                                                                        // 3 words sent to the GPMI
    chains_erase[1].gpmi_ctrl0      =   BV_FLD(GPMI_CTRL0, COMMAND_MODE, WRITE)     |   // write to the NAND
                                        BV_FLD(GPMI_CTRL0, WORD_LENGTH, 8_BIT)      |
                                        BV_FLD(GPMI_CTRL0, LOCK_CS, ENABLED)        |
                                        BF_GPMI_CTRL0_CS(CHIP_SEL)                  |   // must correspond to NAND CS used
                                        BV_FLD(GPMI_CTRL0, ADDRESS, NAND_CLE)       |
                                        BF_GPMI_CTRL0_ADDRESS_INCREMENT(0)          |
                                        BF_GPMI_CTRL0_XFER_COUNT(1);                    // 1 byte command
    chains_erase[1].gpmi_compare    =   (uint32_t)NULL;                             // field not used but necessary to set eccctrl
    chains_erase[1].gpmi_eccctrl    =   BV_FLD(GPMI_ECCCTRL, ENABLE_ECC, DISABLE);      // disable the ECC block



    //  Phase 3: wait for ready (CLE)
    chains_erase[2].dma_nxtcmdar    =   (uint32_t)&chains_erase[3];                 // point to the next descriptor
    chains_erase[2].dma_cmd         =   BF_APBH_CHn_CMD_XFER_COUNT(0)               |   // no dma transfer
                                        BF_APBH_CHn_CMD_CMDWORDS(1)                 |   // send 1 word to the GPMI
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(1)              |   // wait for command to finish before continuing
                                        BF_APBH_CHn_CMD_SEMAPHORE(0)                |
                                        BF_APBH_CHn_CMD_NANDWAIT4READY(1)           |   // wait for nand to be ready
                                        BF_APBH_CHn_CMD_NANDLOCK(0)                 |   // relinquish nand lock
                                        BF_APBH_CHn_CMD_IRQONCMPLT(0)               |
                                        BF_APBH_CHn_CMD_CHAIN(1)                    |   // follow chain to next command
                                        BV_FLD(APBH_CHn_CMD, COMMAND, NO_DMA_XFER);     // no dma transfer
    chains_erase[2].dma_bar         =   (uint32_t)NULL;                             // field not used

    // 1 word sent to the GPMI
    chains_erase[2].gpmi_ctrl0      =   BV_FLD(GPMI_CTRL0, COMMAND_MODE, WAIT_FOR_READY)    |   // wait for NAND ready
                                        BV_FLD(GPMI_CTRL0, WORD_LENGTH, 8_BIT)              |
                                        BV_FLD(GPMI_CTRL0, LOCK_CS, DISABLED)               |
                                        BF_GPMI_CTRL0_CS(CHIP_SEL)                          |   // must correspond to NAND CS used
                                        BV_FLD(GPMI_CTRL0, ADDRESS, NAND_DATA)              |
                                        BF_GPMI_CTRL0_ADDRESS_INCREMENT(0)                  |
                                        BF_GPMI_CTRL0_XFER_COUNT(0);


    //  Phase 4: psense compare (time out check)
    chains_erase[3].dma_nxtcmdar    =   (uint32_t)&chains_erase[4];                         // point to the next descriptor
    chains_erase[3].dma_cmd         =   BF_APBH_CHn_CMD_XFER_COUNT(0)                       |   // no dma transfer
                                        BF_APBH_CHn_CMD_CMDWORDS(0)                         |   // no words sent to GPMI
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(0)                      |   // do not wait to continue
                                        BF_APBH_CHn_CMD_SEMAPHORE(0)                        |
                                        BF_APBH_CHn_CMD_NANDWAIT4READY(0)                   |
                                        BF_APBH_CHn_CMD_NANDLOCK(0)                         |
                                        BF_APBH_CHn_CMD_IRQONCMPLT(0)                       |
                                        BF_APBH_CHn_CMD_CHAIN(1)                            |   // follow chain to next command
                                        BV_FLD(APBH_CHn_CMD, COMMAND, DMA_SENSE);               // perform a sense check
    
    chains_erase[3].dma_bar         =   (uint32_t)&chains_erase[8];            // if sense check fails, branch to error handler


    //  Phase 5: setup read flash status command

    chains_erase[4].dma_nxtcmdar    =   (uint32_t)&chains_erase[5];                         // point to the next descriptor
    chains_erase[4].dma_cmd         =   BF_APBH_CHn_CMD_XFER_COUNT(1)                       |   // 1 byte command
                                        BF_APBH_CHn_CMD_CMDWORDS(3)                         |   // send 3 words to the GPMI
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(1)                      |   // wait for command to finish before continuing
                                        BF_APBH_CHn_CMD_SEMAPHORE(0)                        |
                                        BF_APBH_CHn_CMD_NANDWAIT4READY(0)                   |
                                        BF_APBH_CHn_CMD_NANDLOCK(1)                         |   // prevent other DMA channels from taking over
                                        BF_APBH_CHn_CMD_IRQONCMPLT(0)                       |
                                        BF_APBH_CHn_CMD_CHAIN(1)                            |   // follow chain to next command
                                        BV_FLD(APBH_CHn_CMD, COMMAND, DMA_READ);                // read data from DMA, write to NAND
    chains_erase[4].dma_bar         =   ((uint32_t)FlashSendCommandBuffer) + 4;               // status command
    chains_erase[4].gpmi_compare    =   (uint32_t)NULL;                                     // field not used but necessary to set eccctrl
    chains_erase[4].gpmi_eccctrl    =   BV_FLD(GPMI_ECCCTRL, ENABLE_ECC, DISABLE);              // disable the ECC block
                                                                                                // 3 words sent to the GPMI
    chains_erase[4].gpmi_ctrl0      =   BV_FLD(GPMI_CTRL0, COMMAND_MODE, WRITE)             |   // write to the NAND
                                        BV_FLD(GPMI_CTRL0, WORD_LENGTH, 8_BIT)              |
                                        BV_FLD(GPMI_CTRL0, LOCK_CS, ENABLED)                |
                                        BF_GPMI_CTRL0_CS(CHIP_SEL)                          |   // must correspond to NAND CS used
                                        BV_FLD(GPMI_CTRL0, ADDRESS, NAND_CLE)               |
                                        BF_GPMI_CTRL0_ADDRESS_INCREMENT(0)                  |
                                        BF_GPMI_CTRL0_XFER_COUNT(1);                            // 1 byte command

    //  Phase 6: read status and compare (DATA)

    chains_erase[5].dma_nxtcmdar    =   (uint32_t)&chains_erase[6];                         // point to the next descriptor
    chains_erase[5].dma_cmd         =   BF_APBH_CHn_CMD_XFER_COUNT(0)                       |   // no dma transfer
                                        BF_APBH_CHn_CMD_CMDWORDS(2)                         |   // send 2 words to the GPMI
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(1)                      |   // wait for command to finish before continuing
                                        BF_APBH_CHn_CMD_SEMAPHORE(0)                        |
                                        BF_APBH_CHn_CMD_NANDWAIT4READY(0)                   |
                                        BF_APBH_CHn_CMD_NANDLOCK(1)                         |   // maintain resource lock
                                        BF_APBH_CHn_CMD_IRQONCMPLT(0)                       |
                                        BF_APBH_CHn_CMD_CHAIN(1)                            |   // follow chain to next command
                                        BV_FLD(APBH_CHn_CMD, COMMAND, NO_DMA_XFER);             // no dma transfer
    chains_erase[5].dma_bar         =   (uint32_t)NULL;                                     // field not used
    // 2 word sent to the GPMI
    chains_erase[5].gpmi_ctrl0      =   BV_FLD(GPMI_CTRL0, COMMAND_MODE, READ_AND_COMPARE)  |   // read from the NAND and compare to expect
                                        BV_FLD(GPMI_CTRL0, WORD_LENGTH, 8_BIT)              |
                                        BV_FLD(GPMI_CTRL0, LOCK_CS, DISABLED)               |
                                        BF_GPMI_CTRL0_CS(CHIP_SEL)                          |   // must correspond to NAND CS used
                                        BV_FLD(GPMI_CTRL0, ADDRESS, NAND_DATA)              |
                                        BF_GPMI_CTRL0_ADDRESS_INCREMENT(0)                  |
                                        BF_GPMI_CTRL0_XFER_COUNT(1);
    chains_erase[5].gpmi_compare    =   MASK_AND_REFERENCE_VALUE;                           // NOTE: mask and reference values are NAND
                                                                                            // SPECIFIC to evaluate the NAND status
    //  Phase 7: psense compare (time out check)

    chains_erase[6].dma_nxtcmdar    =   (uint32_t)&chains_erase[7];                         // point to the next descriptor
    chains_erase[6].dma_cmd         =   BF_APBH_CHn_CMD_XFER_COUNT(0)                       |   // no dma transfer
                                        BF_APBH_CHn_CMD_CMDWORDS(0)                         |   // no words sent to GPMI
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(0)                      |   // do not wait to continue
                                        BF_APBH_CHn_CMD_SEMAPHORE(0)                        |
                                        BF_APBH_CHn_CMD_NANDWAIT4READY(0)                   |
                                        BF_APBH_CHn_CMD_NANDLOCK(0)                         |   // relinquish nand lock
                                        BF_APBH_CHn_CMD_IRQONCMPLT(0)                       |
                                        BF_APBH_CHn_CMD_CHAIN(1)                            |   // follow chain to next command
                                        BV_FLD(APBH_CHn_CMD, COMMAND, DMA_SENSE);               // perform a sense check
    chains_erase[6].dma_bar         =   (uint32_t)&chains_erase[8];                      // if sense check fails, branch to error handler

    //  Phase 8: emit GPMI interrupt
    chains_erase[7].dma_nxtcmdar    =   0;           // not used since this is last descriptor
    chains_erase[7].dma_cmd         =   BF_APBH_CHn_CMD_XFER_COUNT(0)                   |   // no dma transfer
                                        BF_APBH_CHn_CMD_CMDWORDS(0)                     |   // no words sent to GPMI
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(0)                  |   // do not wait to continue
                                        BF_APBH_CHn_CMD_SEMAPHORE(1)                    |
                                        BF_APBH_CHn_CMD_NANDWAIT4READY(0)               |
                                        BF_APBH_CHn_CMD_NANDLOCK(0)                     |
                                        BF_APBH_CHn_CMD_IRQONCMPLT(1)                   |   // emit GPMI interrupt
                                        BF_APBH_CHn_CMD_CHAIN(0)                        |   // terminate DMA chain processing
                                        BV_FLD(APBH_CHn_CMD, COMMAND, NO_DMA_XFER);         // no dma transfer
    chains_erase[7].dma_bar         =   0;

    //  ERROR Brunch;
    chains_erase[8].dma_cmd          =  BF_APBH_CHn_CMD_IRQONCMPLT(1)               |
                                        BF_APBH_CHn_CMD_WAIT4ENDCMD(0)              |
                                        BF_APBH_CHn_CMD_SEMAPHORE(1)                |
                                        BV_FLD(APBH_CHn_CMD, COMMAND, NO_DMA_XFER);

    chains_erase[8].dma_bar          =   0;
    chains_erase[8].dma_nxtcmdar     =   0;

    GPMI_UpdateAddressCycles(gpmi_row_bytes);
}

void GPMIConfigure(void)
{
    GPMI_ClockConfigure();
    if (!GPMIFreq) return;
    GPMI_EnableDMAChannel(true);
    GPMI_ResetDMAChannel();

    BF_CS1(GPMI_CTRL1, DEV_RESET, BV_GPMI_CTRL1_DEV_RESET__DISABLED);
    BF_CS1(GPMI_CTRL1, ATA_IRQRDY_POLARITY, BV_GPMI_CTRL1_ATA_IRQRDY_POLARITY__ACTIVEHIGH);
    BF_CS1(GPMI_CTRL1, GPMI_MODE, BV_GPMI_CTRL1_GPMI_MODE__NAND);

    GPMI_SetAccessTiming();

    GPMI_DMAChainsInit();

    GPMI_curOpa = GPMI_OPA_NONE;

    portEnableIRQ(HW_IRQ_GPMI, true);
    portEnableIRQ(HW_IRQ_GPMI_DMA, true);
    portEnableIRQ(HW_IRQ_ECC8_IRQ, true);

    BF_SET(APBH_CTRL1, CH4_CMDCMPLT_IRQ_EN);
    BF_SET(ECC8_CTRL, COMPLETE_IRQ_EN);
    BF_SET(GPMI_CTRL0, DEV_IRQ_EN);
    BF_SET(GPMI_CTRL0, TIMEOUT_IRQ_EN);
}

static void __attribute__((noinline)) GPMI_WaitDMAIdle(void)
{
    (void)GPMI_WaitDMAPhore(GPMI_DMA_WAIT_TIMEOUT_US);
    (void)GPMI_WaitDMADebugIdle(GPMI_DMA_WAIT_TIMEOUT_US);
}

static void __attribute__((noinline)) waitLastOpa(void)
{
    GPMI_WaitDMAIdle();

    if (LastOpa == GPMI_OPA_ERASE) {
        uint32_t start = LastEraseTime;
        if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
            for (unsigned y = 0U; y < 2U && (uint32_t)(HW_DIGCTL_MICROSECONDS_RD() - start) < GPMI_ERASE_SETTLE_US; ++y) {
                vTaskDelay(1);
            }
        } else {
            uint32_t polls = GPMI_ERASE_SETTLE_US * 480U;
            while (polls-- && (uint32_t)(HW_DIGCTL_MICROSECONDS_RD() - start) < GPMI_ERASE_SETTLE_US) {
                ;
            }
        }
    }
}

/* Reset/READ-ID are the only simple command users. Their static
 * buffers do not escape to a caller. Do not admit an ID or next
 * command if a preceding DMA transfer timed out or is still active;
 * zero geometry keeps the FTL and raw maintenance writes unavailable. */
static bool gpmi_probe_idle(void)
{
    return HW_APBH_CHn_SEMA(NAND_DMA_Channel).B.PHORE == 0 &&
           HW_APBH_CHn_DEBUG2(NAND_DMA_Channel).B.AHB_BYTES == 0 &&
           HW_APBH_CHn_DEBUG2(NAND_DMA_Channel).B.APB_BYTES == 0;
}

static bool GPMI_probeCommand(bool read_id)
{
    const TickType_t timeout = pdMS_TO_TICKS(GPMI_DMA_WAIT_TIMEOUT_US / 1000U);
    if (driverWaitTrueF(gpmi_probe_idle, timeout)) return false;
    uint32_t dma_errors = gpmi_dma_err_cnt;
    uint32_t timeouts = gpmi_timeout_irq_cnt;

    /* The only commands are RESET and READ-ID(addr 0). The latter
     * has an invariant six-byte receive descriptor. Never modify either
     * static DMA buffer before the previous owner is idle. */
    uint32_t len = read_id ? 2U : 1U;
    FlashSendCommandBuffer[0] = read_id ? 0x90U : 0xffU;
    if (read_id) FlashRecCommandBuffer[0] = FlashRecCommandBuffer[1] = 0;
    chains_cmd[1].dma_cmd = (chains_cmd[1].dma_cmd & ~BM_APBH_CHn_CMD_XFER_COUNT) |
                            BF_APBH_CHn_CMD_XFER_COUNT(len);
    chains_cmd[1].gpmi_ctrl0 = (chains_cmd[1].gpmi_ctrl0 & ~BM_GPMI_CTRL0_XFER_COUNT) |
                               BF_GPMI_CTRL0_XFER_COUNT(len);
    chains_cmd[1].dma_nxtcmdar = (uint32_t)&chains_cmd[read_id ? 2 : 3];

    __asm volatile("" ::: "memory");
    BF_WRn(APBH_CHn_NXTCMDAR, NAND_DMA_Channel, CMD_ADDR, (reg32_t)&chains_cmd[0]);
    BW_APBH_CHn_SEMA_INCREMENT_SEMA(NAND_DMA_Channel, 1);

    return !driverWaitTrueF(gpmi_probe_idle, timeout) &&
           !HW_APBH_CTRL1.B.CH4_AHB_ERROR_IRQ && !HW_GPMI_CTRL1.B.TIMEOUT_IRQ &&
           dma_errors == gpmi_dma_err_cnt && timeouts == gpmi_timeout_irq_cnt;
}

static inline void GPMI_ReadPage(uint32_t ColumnAddress, uint32_t RowAddress, uint32_t *data, uint32_t *auxData, bool block)
{
    volatile uint8_t *cmdBuf = (volatile uint8_t *)FlashSendCommandBuffer;
    uint32_t idx = 0;

    waitLastOpa();

    cmdBuf[idx++] = NAND_CMD_READ0;
    cmdBuf[idx++] = ColumnAddress & 0xFF;
    cmdBuf[idx++] = (ColumnAddress >> 8) & 0xFF;
    cmdBuf[idx++] = RowAddress & 0xFF;
    cmdBuf[idx++] = (RowAddress >> 8) & 0xFF;
    if (gpmi_row_bytes >= 3) {
        cmdBuf[idx++] = (RowAddress >> 16) & 0xFF;
    }
    cmdBuf[idx] = NAND_CMD_READSTART;

    if (data != NULL) {
        chains_read[4].gpmi_data_ptr = (uint32_t)data;
    } else {
        chains_read[4].gpmi_data_ptr = (uint32_t)MTD_PageBuffer;
    }

    if (auxData != NULL) {
        chains_read[4].gpmi_aux_ptr = (uint32_t)auxData;
    } else {
        chains_read[4].gpmi_aux_ptr = (uint32_t)GPMI_AuxiliaryBuffer;
    }

    MTD_INFO("WAIT MTD READ FIN\n");

    read_ecc_done = false;
    read_dma_done = false;
    read_ecc_res = 0x0E0E0E0E;
    ECC_FIN = false;
    ECCResult = 0x0E0E0E0E;
    GPMI_curOpa = GPMI_OPA_READ;

    __asm volatile("" ::: "memory");
#ifdef PR_NAND_WR_TIMING_STATUS
    pgrdt = HW_DIGCTL_MICROSECONDS_RD();
#endif
    BF_WRn(APBH_CHn_NXTCMDAR, NAND_DMA_Channel, CMD_ADDR, (reg32_t)&chains_read[0]);
    BW_APBH_CHn_SEMA_INCREMENT_SEMA(NAND_DMA_Channel, 1);

    MTD_INFO("MTD READ OPA SENT\n");

    if (block) {
        uint32_t start = HW_DIGCTL_MICROSECONDS_RD();
        uint32_t polls = 10000000U;
        while ((HW_APBH_CHn_SEMA(NAND_DMA_Channel).B.PHORE != 0) || !ECC_FIN) {
            if (--polls == 0U || (uint32_t)(HW_DIGCTL_MICROSECONDS_RD() - start) >= GPMI_DMA_WAIT_TIMEOUT_US) {
                break;
            }
        }
        (void)GPMI_WaitDMADebugIdle(GPMI_DMA_WAIT_TIMEOUT_US);
    }

    MTD_INFO("MTD READ OPA SENT FIN\n");

    LastReadTime = HW_DIGCTL_MICROSECONDS_RD();
    LastOpa = GPMI_OPA_READ;
}

static inline void GPMI_EraseBlock(uint32_t blockAddress, bool block)
{
    volatile uint8_t *cmdBuf = (volatile uint8_t *)FlashSendCommandBuffer;
    uint32_t rowAddr = blockAddress * gpmi_pages_per_block;
    uint32_t idx = 0;

    waitLastOpa();

    cmdBuf[idx++] = NAND_CMD_ERASE1;
    cmdBuf[idx++] = rowAddr & 0xFF;
    cmdBuf[idx++] = (rowAddr >> 8) & 0xFF;
    if (gpmi_row_bytes >= 3) {
        cmdBuf[idx++] = (rowAddr >> 16) & 0xFF;
    }
    cmdBuf[idx++] = NAND_CMD_ERASE2;
    cmdBuf[idx] = NAND_CMD_STATUS;

    GPMI_curOpa = GPMI_OPA_ERASE;

    __asm volatile("" ::: "memory");
    BF_WRn(APBH_CHn_NXTCMDAR, NAND_DMA_Channel, CMD_ADDR, (reg32_t)&chains_erase[0]);
    BW_APBH_CHn_SEMA_INCREMENT_SEMA(NAND_DMA_Channel, 1);

    if (block) {
        GPMI_WaitDMAIdle();
    }

    LastEraseTime = HW_DIGCTL_MICROSECONDS_RD();
    LastOpa = GPMI_OPA_ERASE;
}

static inline void GPMI_WritePage(uint32_t ColumnAddress, uint32_t RowAddress, uint32_t *data, uint32_t *auxData, bool block)
{
    volatile uint8_t *cmdBuf = (volatile uint8_t *)FlashSendCommandBuffer;
    uint32_t idx = 0;

    waitLastOpa();

    cmdBuf[idx++] = NAND_CMD_SEQIN;
    cmdBuf[idx++] = ColumnAddress & 0xFF;
    cmdBuf[idx++] = (ColumnAddress >> 8) & 0xFF;
    cmdBuf[idx++] = RowAddress & 0xFF;
    cmdBuf[idx++] = (RowAddress >> 8) & 0xFF;
    if (gpmi_row_bytes >= 3) {
        cmdBuf[idx++] = (RowAddress >> 16) & 0xFF;
    }
    cmdBuf[idx++] = NAND_CMD_PAGEPROG;
    cmdBuf[idx] = NAND_CMD_STATUS;

    if (data == NULL) {
        memset(MTD_PageBuffer, 0xFF, sizeof(MTD_PageBuffer));
        chains_write[1].dma_bar = (uint32_t)MTD_PageBuffer;
    } else {
        chains_write[1].dma_bar = (uint32_t)data;
    }

    if (auxData == NULL) {
        memset(GPMI_AuxiliaryBuffer, 0xFF, sizeof(GPMI_AuxiliaryBuffer));
        chains_write[2].dma_bar = (uint32_t)GPMI_AuxiliaryBuffer;
    } else {
        chains_write[2].dma_bar = (uint32_t)auxData;
    }

    GPMI_curOpa = GPMI_OPA_WRITE;
    __asm volatile("" ::: "memory");
#ifdef PR_NAND_WR_TIMING_STATUS
    pgwdt = HW_DIGCTL_MICROSECONDS_RD();
#endif
    BF_WRn(APBH_CHn_NXTCMDAR, NAND_DMA_Channel, CMD_ADDR, (reg32_t)&chains_write[0]);
    BW_APBH_CHn_SEMA_INCREMENT_SEMA(NAND_DMA_Channel, 1);

    if (block) {
        GPMI_WaitDMAIdle();
    }

    LastProgTime = HW_DIGCTL_MICROSECONDS_RD();
    LastOpa = GPMI_OPA_WRITE;
}

static bool NAND_Reset(void)
{
    if (!GPMI_probeCommand(false)) return false;
    portDelayus(10);
    return true;
}

static void GPMI_GetNANDInfo(mtdInfo_t *mtdinfo)
{
    if (!GPMI_probeCommand(true)) return;
    const volatile uint8_t *id = (const volatile uint8_t *)FlashRecCommandBuffer;
    if (!id[0] || id[0] == 0xff || !id[1] || id[1] == 0xff) return;

    INFO("Flash ID:\n");
    for (int i = 0; i < 6; i++) {
        INFO("%02x ", id[i]);
    }
    INFO("\n");

    uint8_t DIDesc4Rd = id[3];

    /* The fixed ECC8/DMA page is 4*512 data + 64 spare bytes
     * and the Loader's maintenance layout uses 64 pages per block.
     * Do not publish unsupported geometry just because an ID read
     * returned plausible bytes. Ignore manufacturer and unrelated
     * extended-ID bits; capacity remains the existing board layout. */
    if ((DIDesc4Rd & 0x37U) != 0x15U) {
        INFO("Unsupported NAND geometry\n");
        return;
    }
    mtdinfo->PageSize_B = 2048U;
    mtdinfo->SpareSizePerPage_B = 64U;
    mtdinfo->BlockSize_KB = 128U;
    mtdinfo->PagesPerBlock = 64U;
    mtdinfo->MetaSize_B = 19U;
    mtdinfo->Blocks = 1024U;
    gpmi_pages_per_block = 64U;
    GPMI_UpdateAddressCycles(2U);

    INFO("PageSize:%lu B\nSpareSizePerPage:%lu B\nBlockSize:%lu KB\nPagesPerBlock:%lu\n",
         (unsigned long)mtdinfo->PageSize_B, (unsigned long)mtdinfo->SpareSizePerPage_B,
         (unsigned long)mtdinfo->BlockSize_KB, (unsigned long)mtdinfo->PagesPerBlock);
    INFO("Blocks:%lu (rowBytes:%u)\n", (unsigned long)mtdinfo->Blocks, (unsigned int)gpmi_row_bytes);
}

void portMTDReset(void)
{
    uint32_t timeout;

    portEnableIRQ(HW_IRQ_GPMI, false);
    portEnableIRQ(HW_IRQ_GPMI_DMA, false);
    portEnableIRQ(HW_IRQ_ECC8_IRQ, false);

    /* Reset APBH DMA channel for GPMI */
    GPMI_ResetDMAChannel();
    BF_CLR(APBH_CTRL1, CH4_CMDCMPLT_IRQ);
    BF_CLR(APBH_CTRL1, CH4_AHB_ERROR_IRQ);

    /* Soft-reset GPMI controller */
    BF_CLR(GPMI_CTRL0, SFTRST);
    BF_CLR(GPMI_CTRL0, CLKGATE);
    BF_SET(GPMI_CTRL0, SFTRST);
    timeout = 100000U;
    while (BF_RD(GPMI_CTRL0, CLKGATE) == 0 && --timeout) {
        ;
    }
    BF_CLR(GPMI_CTRL0, SFTRST);
    BF_CLR(GPMI_CTRL0, CLKGATE);

    /* Soft-reset ECC8 controller */
    BF_CLR(ECC8_CTRL, SFTRST);
    BF_CLR(ECC8_CTRL, CLKGATE);
    BF_SET(ECC8_CTRL, SFTRST);
    timeout = 100000U;
    while (BF_RD(ECC8_CTRL, CLKGATE) == 0 && --timeout) {
        ;
    }
    BF_CLR(ECC8_CTRL, SFTRST);
    BF_CLR(ECC8_CTRL, CLKGATE);
    BF_CLR(ECC8_CTRL, AHBM_SFTRST);
    BF_CLR(ECC8_CTRL, COMPLETE_IRQ);
    BF_CLR(ECC8_CTRL, BM_ERROR_IRQ);

    /* Restore GPMI configuration */
    GPMI_EnableDMAChannel(true);
    BF_CS1(GPMI_CTRL1, DEV_RESET, BV_GPMI_CTRL1_DEV_RESET__DISABLED);
    BF_CS1(GPMI_CTRL1, ATA_IRQRDY_POLARITY, BV_GPMI_CTRL1_ATA_IRQRDY_POLARITY__ACTIVEHIGH);
    BF_CS1(GPMI_CTRL1, GPMI_MODE, BV_GPMI_CTRL1_GPMI_MODE__NAND);
    BF_CLR(GPMI_CTRL1, DEV_IRQ);
    BF_CLR(GPMI_CTRL1, TIMEOUT_IRQ);
    GPMI_SetAccessTiming();

    /* Reset driver completion state */
    GPMI_curOpa = GPMI_OPA_NONE;
    ECC_FIN = true;
    ECCResult = 0;
    read_ecc_done = false;
    read_dma_done = false;
    read_ecc_res = 0x0E0E0E0E;
    LastOpa = GPMI_OPA_NONE;

    /* Re-enable interrupts */
    BF_SET(APBH_CTRL1, CH4_CMDCMPLT_IRQ_EN);
    BF_SET(ECC8_CTRL, COMPLETE_IRQ_EN);
    BF_SET(GPMI_CTRL0, DEV_IRQ_EN);
    BF_SET(GPMI_CTRL0, TIMEOUT_IRQ_EN);

    portEnableIRQ(HW_IRQ_GPMI, true);
    portEnableIRQ(HW_IRQ_GPMI_DMA, true);
    portEnableIRQ(HW_IRQ_ECC8_IRQ, true);

    /* Reset NAND flash to return to idle state */
    (void)NAND_Reset();
    portDelayus(500);
}

void portMTD_ISR(void)
{
    if (BF_RD(GPMI_CTRL1, TIMEOUT_IRQ)) {
        gpmi_timeout_irq_cnt++;
    }
    if (BF_RD(GPMI_CTRL1, DEV_IRQ)) {
        gpmi_dev_irq_cnt++;
    }

    BF_CLR(GPMI_CTRL1, DEV_IRQ);
    BF_CLR(GPMI_CTRL1, TIMEOUT_IRQ);
}

void portMTD_DMA_ISR(void)
{
    uint32_t error = BF_RD(APBH_CTRL1, CH4_AHB_ERROR_IRQ);
    uint32_t curcmd = BF_RDn(APBH_CHn_CURCMDAR, NAND_DMA_Channel, CMD_ADDR);

    BF_CLR(APBH_CTRL1, CH4_CMDCMPLT_IRQ);
    BF_CLR(APBH_CTRL1, CH4_AHB_ERROR_IRQ);

    if (error) {
        gpmi_dma_err_cnt++;
    }

    switch (GPMI_curOpa) {
    case GPMI_OPA_READ:
        if (error || (curcmd == (uint32_t)&chains_read[8])) {
            read_ecc_res = 0x0E0E0E0E;
            read_dma_done = true;
            ECC_FIN = true;
            GPMI_curOpa = GPMI_OPA_NONE;
            MTD_upOpaFin(0x0E0E0E0E);
        } else {
            read_dma_done = true;
            if (read_ecc_done) {
                GPMI_curOpa = GPMI_OPA_NONE;
                MTD_upOpaFin(read_ecc_res);
            }
        }
        break;

    case GPMI_OPA_WRITE:
        GPMI_curOpa = GPMI_OPA_NONE;
        if (error || (curcmd == (uint32_t)&chains_write[10])) {
            MTD_upOpaFin(0x0E0E0E0E);
        } else {
            MTD_upOpaFin(0);
        }
        break;

    case GPMI_OPA_ERASE:
        GPMI_curOpa = GPMI_OPA_NONE;
        if (error || (curcmd == (uint32_t)&chains_erase[8])) {
            MTD_upOpaFin(0x0E0E0E0E);
        } else {
            MTD_upOpaFin(0);
        }
        break;

    default:
        break;
    }
}

bool portMTD_ECC_ISR(void)
{
    uint32_t bm_err = BF_RD(ECC8_CTRL, BM_ERROR_IRQ);
    uint32_t status0 = HW_ECC8_STATUS0_RD();
    uint32_t status1 = HW_ECC8_STATUS1_RD();

    uint32_t p0 = (status1 >> 0) & 0xFU;
    uint32_t p1 = (status1 >> 4) & 0xFU;
    uint32_t p2 = (status1 >> 8) & 0xFU;
    uint32_t p3 = (status1 >> 12) & 0xFU;
    uint32_t aux = (status0 & BM_ECC8_STATUS0_STATUS_AUX) >> BP_ECC8_STATUS0_STATUS_AUX;
    uint32_t res;

    BF_CLR(ECC8_CTRL, COMPLETE_IRQ);
    BF_CLR(ECC8_CTRL, BM_ERROR_IRQ);

    if (bm_err != 0) {
        res = 0x0E0E0E0E;
    } else if (p0 == BV_ECC8_STATUS1_STATUS_PAYLOAD0__ALL_ONES &&
               p1 == BV_ECC8_STATUS1_STATUS_PAYLOAD1__ALL_ONES &&
               p2 == BV_ECC8_STATUS1_STATUS_PAYLOAD2__ALL_ONES &&
               p3 == BV_ECC8_STATUS1_STATUS_PAYLOAD3__ALL_ONES &&
               aux == BV_ECC8_STATUS0_STATUS_AUX__ALL_ONES) {
        res = 0x0F0F0F0F;
    } else if (p0 == BV_ECC8_STATUS1_STATUS_PAYLOAD0__UNCORRECTABLE ||
               p1 == BV_ECC8_STATUS1_STATUS_PAYLOAD1__UNCORRECTABLE ||
               p2 == BV_ECC8_STATUS1_STATUS_PAYLOAD2__UNCORRECTABLE ||
               p3 == BV_ECC8_STATUS1_STATUS_PAYLOAD3__UNCORRECTABLE ||
               aux == BV_ECC8_STATUS0_STATUS_AUX__UNCORRECTABLE ||
               ((status0 & BM_ECC8_STATUS0_UNCORRECTABLE) != 0)) {
        res = 0x0E0E0E0E;
    } else {
        res = p0 | (p1 << 8) | (p2 << 16) | (p3 << 24);
        if (res == 0x0F0F0F0F) {
            /* Payloads were all-ones while aux was programmed (not an erased page) */
            res = (aux <= 4U) ? aux : 0U;
        } else if (res == 0U && aux >= 1U && aux <= 4U) {
            res = aux;
        }
    }

    ECCResult = res;
    ECC_FIN = true;

    if (GPMI_curOpa == GPMI_OPA_READ) {
        read_ecc_res = res;
        read_ecc_done = true;
        if (read_dma_done) {
            GPMI_curOpa = GPMI_OPA_NONE;
            return MTD_upOpaFin(read_ecc_res);
        }
        return false;
    }

    return false;
}


void portMTDInterfaceInit(void)
{
    GPMIConfigure();
    ECC_FIN = true;
}

void portMTDDeviceInit(mtdInfo_t *mtdinfo)
{
    /* Leave geometry zero when divider readback or handshake failed.
     * FTL/maintenance must report unavailable rather than access NAND. */
    if (!GPMIFreq || !NAND_Reset()) return;
    GPMI_GetNANDInfo(mtdinfo);
}
//static uint32_t lastRDPage = 0xFFFFFFFF;

void portMTDReadPage(uint32_t page, uint8_t *buf)
{
    /*
    if((LastOpa == GPMI_OPA_READ) && (lastRDPage == page)){
        //INFO("RD:%d\n", page);
        MTD_upOpaFin(ECCResult);
        return;
    }*/
    
    GPMI_ReadPage(0, page, (uint32_t *)buf, NULL, false);

    //lastRDPage = page;
}

void portMTDWritePage(uint32_t page, uint8_t *buf)
{
    //NFO("WR:%d\n", page);
    GPMI_WritePage(0, page, (uint32_t *)buf, NULL, false);
}

void portMTDWritePageMeta(uint32_t page, uint8_t *buf, uint8_t *metaBuf)
{
    //INFO("WRM:%d\n", page);
    GPMI_WritePage(0, page, (uint32_t *)buf, (uint32_t *)metaBuf, false);
}

uint8_t *portMTDGetMetaData()
{
    return (uint8_t *)GPMI_AuxiliaryBuffer;
}


void portMTDEraseBlock(uint32_t block)
{
    GPMI_EraseBlock(block, false);
}