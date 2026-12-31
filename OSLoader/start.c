#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "SystemConfig.h"

#include "FreeRTOS.h"
#include "event_groups.h"
#include "queue.h"
#include "task.h"

#include "tusb.h"
#include "usbd.h"

#include "FTL_up.h"
#include "board_up.h"
#include "clkctrl_up.h"
#include "display_up.h"
#include "keyboard_up.h"
#include "llapi.h"
#include "llapi_code.h"
#include "mtd_up.h"
#include "rtc_up.h"
#include "vmMgr.h"

#include "../debug.h"

#include "stmp37xxNandConf.h"
#include "stmp_NandControlBlock.h"

#include "regs.h"
#include "regsclkctrl.h"
#include "regsdigctl.h"
#include "regspinctrl.h"
#include "regspower.h"
#include "regslradc.h"
#include "regsrtc.h"

#include "boot/core/boot_manager.h"
#include "boot/services/services.h"

#ifndef CONFIG_ENABLE_USB_CHARGING
#define CONFIG_ENABLE_USB_CHARGING 0
#endif

#define NAND_TOTAL_BLOCKS       (1024U)
#define NAND_PAGES_PER_BLOCK    (64U)
#define NAND_PAGE_SIZE          (2048U)
#define NAND_TOTAL_PAGES        (NAND_TOTAL_BLOCKS * NAND_PAGES_PER_BLOCK)
#define CDC_BINMODE_BUFSIZE     (32768U)
#define CDC_BINMODE_PAGES       (CDC_BINMODE_BUFSIZE / NAND_PAGE_SIZE)

EventGroupHandle_t g_boot_events = NULL;

TaskHandle_t pDispTask = NULL;
TaskHandle_t pSysTask = NULL;
TaskHandle_t pLLAPITask = NULL;
TaskHandle_t pKevSvcTask = NULL;
TaskHandle_t pLLIRQTask = NULL;
TaskHandle_t pLLIOTask = NULL;
TaskHandle_t pMainThread = NULL;

extern uint32_t g_mtd_write_cnt;
extern uint32_t g_mtd_read_cnt;
extern uint32_t g_mtd_erase_cnt;
extern uint32_t g_mtd_ecc_cnt;
extern uint32_t g_mtd_ecc_fatal_cnt;

volatile uint32_t g_FTL_status = 10U;
bool g_sysfault_auto_reboot = true;
volatile uint32_t g_MSC_Configuration = MSC_CONF_OSLOADER_EDB;
extern volatile uint32_t g_latest_key_status;
volatile uint32_t g_vm_status = VM_STATUS_SUSPEND;
bool vm_needto_reset = false;

uint32_t HCLK_Freq = 0U;

extern uint32_t g_page_vram_fault_cnt;
extern uint32_t g_page_vrom_fault_cnt;

volatile int32_t g_core_temp __attribute__((section(".cached_bss.g_core_temp"))) = 0;
volatile bool g_temp_requested = false; /* reader-driven on demand */
volatile uint32_t g_batt_volt __attribute__((section(".cached_bss.g_batt_volt"))) = 0U;
volatile uint32_t g_core_cur_freq_mhz = 1U;

static void __attribute__((target("thumb"))) update_cpu_freq(void)
{
    bool xtal = (HW_CLKCTRL_CLKSEQ_RD() & BM_CLKCTRL_CLKSEQ_BYPASS_CPU) != 0U;
    uint32_t div = xtal ? HW_CLKCTRL_CPU.B.DIV_XTAL :
                   HW_CLKCTRL_FRAC.B.CPUFRAC * HW_CLKCTRL_CPU.B.DIV_CPU;
    uint32_t hbus = HW_CLKCTRL_HBUS.B.DIV;
    if (div && hbus) {
        uint32_t mhz = (xtal ? 24U : 480U * 18U) / div;
        g_core_cur_freq_mhz = mhz;
        HCLK_Freq = (mhz / hbus) * 1000000U;
    }
}

/* Pure-integer IEEE-754 binary32 encoder for positive ratio num/den (avoids linking soft-float). */
static uint32_t u32_ratio_to_f32_bits(uint32_t num, uint32_t den)
{
    if ((num == 0U) || (den == 0U)) {
        return 0U;
    }
    uint64_t n = (uint64_t)num;
    uint64_t d = (uint64_t)den;
    int32_t exp = 127;
    while (n < d) {
        n <<= 1;
        exp--;
    }
    while (n >= (d << 1)) {
        d <<= 1;
        exp++;
    }
    if (exp <= 0) {
        return 0U;
    }
    if (exp >= 255) {
        return 0x7F800000U;
    }
    uint32_t mant = (uint32_t)(((n << 23) + (d >> 1)) / d);
    if (mant >= (1U << 24)) {
        mant >>= 1;
        exp++;
    }
    return (((uint32_t)exp & 0xFFU) << 23) | (mant & 0x7FFFFFU);
}

uint32_t mem_cr_bits = 0U;
uint32_t g_mem_comp_rate[16] __attribute__((section(".cached_bss.g_mem_comp_rate")));
uint32_t g_mem_comp_rate_ptr = 0U;

static uint32_t __attribute__((target("thumb"))) update_mem_comp_rate(void)
{
    uint32_t sum = 0U;
    for (int i = 0; i < 16; i++) {
        sum += g_mem_comp_rate[i];
    }
    mem_cr_bits = u32_ratio_to_f32_bits(sum, 1600U);
    return sum / 16U;
}

void __attribute__((target("thumb"))) printTaskList(void)
{
    update_cpu_freq();

    printf("Free PhyMem:   %u Bytes\nVRAM PageFault:   %lu \nVROM PageFault:   %lu \n",
           (unsigned int)xPortGetFreeHeapSize(), (unsigned long)g_page_vram_fault_cnt,
           (unsigned long)g_page_vrom_fault_cnt);
#if defined(HP39_PAGER_DIAGNOSTICS)
    extern uint32_t g_page_vrom_l2_hit_cnt;
    extern volatile uint32_t g_page_diag[6];
    printf("VM L2:%lu chk:%lu KiB:%lu rev:%lu rec:%lu oom:%lu io:%lu\n",
           (unsigned long)g_page_vrom_l2_hit_cnt, (unsigned long)g_page_diag[0],
           (unsigned long)g_page_diag[1], (unsigned long)g_page_diag[2],
           (unsigned long)g_page_diag[3], (unsigned long)g_page_diag[4],
           (unsigned long)g_page_diag[5]);
#endif
    printf("HCLK Freq:%lu MHz\nCPU Freq:%lu MHz\n",
           (unsigned long)(HCLK_Freq / 1000000U), (unsigned long)g_core_cur_freq_mhz);
    printf("Flash IO_Writes:%lu\nFlash IO_Reads:%lu\nFlash IO_Erases:%lu\nFlash ECC Count:%lu\nFlash ECC FATAL:%lu\n",
           (unsigned long)g_mtd_write_cnt,
           (unsigned long)g_mtd_read_cnt,
           (unsigned long)g_mtd_erase_cnt,
           (unsigned long)g_mtd_ecc_cnt,
           (unsigned long)g_mtd_ecc_fatal_cnt);
    uint32_t bo_d, bo_io, bo_a, bo_b; /* four non-null output arguments */
    portPowerGetBrownoutCounts(&bo_d, &bo_io, &bo_a, &bo_b);
    printf("PWR Prof:%u VDDD:%lu mV Floor:%lu BO(D/I/A/B):%lu/%lu/%lu/%lu\n",
           (unsigned int)portPowerGetProfile(),
           (unsigned long)portPowerGetVdddTargetMv(),
           (unsigned long)clkctrl_get_effective_floor(),
           (unsigned long)bo_d, (unsigned long)bo_io,
           (unsigned long)bo_a, (unsigned long)bo_b);
    printf("Batt Charge:%u\nPWD_BATTCHRG:%u\nUSB Maint:%u MSC:%lu\n",
           (unsigned int)HW_POWER_STS.B.CHRGSTS, (unsigned int)HW_POWER_CHARGE.B.PWD_BATTCHRG,
           (unsigned int)usb_maintenance_enabled(), (unsigned long)g_MSC_Configuration);
    printf("Keys: F2=%u F3=%u ON=%u DIN1=%08lx\n",
           (unsigned int)portIsKeyDown(KEY_F2),
           (unsigned int)portIsKeyDown(KEY_F3),
           (unsigned int)portIsKeyDown(KEY_ON),
           (unsigned long)HW_PINCTRL_DIN1_RD());
    uint32_t cr_pct = update_mem_comp_rate();
    printf("Memory Compression Rate:%lu.%02lu\n",
           (unsigned long)(cr_pct / 100U), (unsigned long)(cr_pct % 100U));
}

static void getKey(uint32_t *key, uint32_t *press)
{
    uint32_t status = g_latest_key_status;
    *key = status & 0xFFFFU;
    *press = status >> 16;
}

static uint32_t waitAnyKey(void)
{
    uint32_t prev_status = g_latest_key_status;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(30));
        uint32_t status = g_latest_key_status;
        if (status != prev_status) {
            prev_status = status;
            if ((status >> 16) != 0U) {
                return status & 0xFFFFU;
            }
        }
    }
}

uint32_t *bootAddr = NULL;
uint32_t *atagsAddr = NULL;
static volatile bool usb_maintenance = false;

bool usb_maintenance_enabled(void)
{
    return usb_maintenance;
}

/* This is a mode/status page, not a flash progress indicator. */
static void __attribute__((target("thumb"))) osloaderDrawRecoveryText(bool maintenance)
{
    DisplayPutStr(52, 34, maintenance ? "USB EDB Maintenance" : "No System Installed", 17, 255, 16);
    DisplayPutStr(68, 55,
                  maintenance ? "Use PC EDB tool" : "Hold F3 for EDB", 17, 255, 16);
    if (maintenance) {
        DisplayPutStr(72, 107, "Progress on PC", 102, 255, 16);
    }
}

static void __attribute__((target("thumb"))) osloaderDrawPlug(unsigned offset)
{
    /* USB-A silhouette: metal head, two square holes, molded grip, cable.
     * Left-to-right; all six positions fit in a single cleared tile. */
    DisplayFillBox(90, 75, 164, 105, 255);
    DisplayFillBox(96, 89 + offset, 114, 91 + offset, 34);
    DisplayFillBox(114, 80 + offset, 135, 100 + offset, 34);
    DisplayFillBox(136, 83 + offset, 156, 97 + offset, 102);
    DisplayFillBox(145, 86 + offset, 150, 88 + offset, 255);
    DisplayFillBox(145, 92 + offset, 150, 94 + offset, 255);
}

/* Keep the privilege/stack handoff A32, but compact the cold boot UI. */
static void __attribute__((target("arm"), noinline, noreturn))
enterSystem(uint32_t *entry, uint32_t *atags)
{
    register uint32_t r2_atags __asm("r2") = (uint32_t)atags;
    register uint32_t r4_boot __asm("r4") = (uint32_t)entry;

    /* Switch to unprivileged User mode (0x10), set VM stack (8-byte aligned), and jump to System */
    __asm volatile(
        "mrs    r1, cpsr                \n\t"
        "bic    r1, r1, #0x1f           \n\t"
        "orr    r1, r1, #0x10           \n\t"
        "msr    cpsr_c, r1              \n\t"
        "mov    sp, #0x02000000         \n\t"
        "add    sp, sp, #0x00040000     \n\t"
        "sub    sp, sp, #0x00000040     \n\t"
        "mov    r0, #0                  \n\t"
        "mov    r1, #0x02300000         \n\t"
        "add    r1, r1, #0x00023000     \n\t"
        "bx     %1                      \n\t"
        :
        : "r"(r2_atags), "r"(r4_boot)
        : "r0", "r1", "memory"
    );

    while (1) {
    }
}

void __attribute__((target("thumb"))) System(void *par)
{
    (void)par;

    /* key_sample_boot_mode() already latched F2/F3 before scheduling, and
     * vKeysSvc runs at higher priority while LLAPI comes up. */
    if (g_boot_events != NULL) {
        (void)xEventGroupWaitBits(g_boot_events,
                                  EVT_LLAPI_READY,
                                  pdFALSE,
                                  pdTRUE,
                                  portMAX_DELAY);
    }

    bootAddr = (uint32_t *)VM_ROM_BASE;

    uint32_t k = 0U, kp = 0U;
    getKey(&k, &kp);
    if (!usb_maintenance &&
        (key_boot_f2_requested() || portIsKeyDown(KEY_F2) || ((k == KEY_F2) && (kp != 0U)))) {
        if (g_boot_events != NULL) {
            (void)xEventGroupWaitBits(g_boot_events,
                                      EVT_DISP_READY,
                                      pdFALSE,
                                      pdTRUE,
                                      portMAX_DELAY);
        }
        slowDownEnable(false);
        /* In normal mode USB clocks are gated. The data task connects
         * only after the disk and its backing store have been selected. */

        DisplayClean();
        DisplayFillBox(32, 32, 224, 64, 17);
        DisplayPutStr(80, 41, "USB MSC Mode", 255, 17, 16);
        DisplayPutStr(44, 8, "Press [Views] to exit", 102, 255, 16);

        vTaskDelay(pdMS_TO_TICKS(200));
        g_MSC_Configuration = MSC_CONF_SYS_DATA;
        msc_start_data_io();
        usb_service_notify_5v(true);

        bool stop_failed = false;
        for (;;) {
            vTaskDelay(pdMS_TO_TICKS(200));
            if (portIsKeyDown(KEY_VIEWS)) {
                if (!msc_stop_data_io(stop_failed)) {
                    stop_failed = true;
                    DisplayPutStr(60, 96, "Stop err: [Views]", 17, 255, 16);
                    while (portIsKeyDown(KEY_VIEWS)) {
                        vTaskDelay(pdMS_TO_TICKS(20));
                    }
                    continue;
                }

                DisplayFillBox(28, 8, 227, 112, 255);

                g_MSC_Configuration = MSC_CONF_OSLOADER_EDB;
                /* Stay disconnected after the F2 export ends. */
                break;
            }
        }
    }

    if (usb_maintenance || *bootAddr != 0xEF5AE0EFU || *(bootAddr + 1) != 0xFECDAFDEU) {
        if (g_boot_events != NULL) {
            (void)xEventGroupWaitBits(g_boot_events,
                                      EVT_DISP_READY,
                                      pdFALSE,
                                      pdTRUE,
                                      portMAX_DELAY);
        }
        slowDownEnable(false);

        /* Recovery owns the whole panel; discard every previous screen. */
        DisplayClean();
        DisplayPutStr(100, 9, "ExistOS", 17, 255, 16);
        osloaderDrawRecoveryText(usb_maintenance);

        /* Preserve the original wait sequence. The plug settles into place
         * and deliberately does not indicate bytes written. */
        for (int i = 16; i >= 0; --i) {
            if (usb_maintenance && i >= 11) {
                osloaderDrawPlug((unsigned)(i - 11));
            }
            vTaskDelay(pdMS_TO_TICKS((uint32_t)(4 * (16 - i))));
        }

        g_vm_status = VM_STATUS_SUSPEND;

        /* Allow physical-presence F3 confirmation on the No System screen using the
         * live key matrix (immune to single-slot edge-event overwrite). */
        while (!usb_maintenance) {
            vTaskDelay(pdMS_TO_TICKS(50));
            if (portIsKeyDown(KEY_F3) && !portIsKeyDown(KEY_ON)) {
                vTaskDelay(pdMS_TO_TICKS(50));
                if (portIsKeyDown(KEY_F3) && !portIsKeyDown(KEY_ON)) {
                    usb_maintenance = true;
                    osloaderDrawRecoveryText(true);
                    osloaderDrawPlug(0);
                    /* Missing-System recovery: start EDB on explicit F3. */
                    usb_service_notify_5v(true);
                }
            }
        }

        vTaskSuspend(NULL);
    }

    if (!portPowerCanOverlapBoot() && g_boot_events != NULL) {
        (void)xEventGroupWaitBits(g_boot_events,
                                  EVT_DISP_READY,
                                  pdFALSE,
                                  pdTRUE,
                                  portMAX_DELAY);
    }

    setCPUDivider(CPU_DIVIDE_NORMAL);
    bootAddr += 4;
    atagsAddr = (uint32_t *)(VM_ROM_BASE + (4234 - 1984) * 2048);

    g_vm_status = VM_STATUS_RUNNING;

    enterSystem(bootAddr, atagsAddr);
}

bool VMsavedIrq = false;

void __attribute__((target("thumb"))) VMSuspend(void)
{
    if (g_vm_status == VM_STATUS_SUSPEND) {
        return;
    }
    if ((pSysTask != NULL) && (pLLAPITask != NULL) && (pLLIRQTask != NULL)) {
        vTaskSuspend(pLLIRQTask);
        vTaskSuspend(pLLAPITask);
        vTaskSuspend(pSysTask);
        VMsavedIrq = LLIRQ_enable(false);
        LLIRQ_ClearIRQs();

        g_vm_status = VM_STATUS_SUSPEND;
    }
}

void __attribute__((target("thumb"))) VMResume(void)
{
    if (g_vm_status == VM_STATUS_RUNNING) {
        return;
    }
    if ((pSysTask != NULL) && (pLLAPITask != NULL) && (pLLIRQTask != NULL)) {
        LLIRQ_ClearIRQs();
        (void)LLIRQ_enable(VMsavedIrq);
        vTaskResume(pLLIRQTask);
        vTaskResume(pLLAPITask);
        vTaskResume(pSysTask);

        g_vm_status = VM_STATUS_RUNNING;
    }
}

void __attribute__((target("thumb"))) VM_Unconscious(TaskHandle_t task, const char *res, uint32_t address, uint32_t FSR)
{
    char buf[32];
    TaskHandle_t target = (task != NULL) ? task : pSysTask;

    INFO("VM_Unconscious: reason=%s addr=%08lx fsr=%02lx\n",
         (res != NULL) ? res : "(null)",
         (unsigned long)address,
         (unsigned long)FSR);

    if (pLLIRQTask != NULL) {
        vTaskSuspend(pLLIRQTask);
    }
    if (pLLAPITask != NULL) {
        vTaskSuspend(pLLAPITask);
    }
    (void)LLIRQ_enable(false);

    if (pDispTask != NULL) {
        vTaskResume(pDispTask);
    }

    DisplayClean();
    DisplayFillBox(4, 4, 252, 20, 0);
    DisplayPutStr(16, 5, "System Panic! ", 255, 0, 16);
    DisplayFillBox(8, 24, 248, 120, 208);

    if (res != NULL) {
        char title[32];
        int n = snprintf(title, sizeof(title), "%s ", res);
        if (n > 0) {
            uint32_t len = (uint32_t)strlen(title);
            uint32_t x = (len * 8U < 248U) ? (248U - len * 8U) : 4U;
            DisplayPutStr(x, 5, title, 208, 0, 16);
        }
    }

    DisplayPutStr(24, 16 * 2 - 8, "[ON+F5] > Maintenance Menu", 96, 208, 16);

    if (target != NULL) {
        uintptr_t tcb_base = (uintptr_t)target;
        uintptr_t reg_top = (uintptr_t)(((volatile uint32_t *)target)[1]);
        uintptr_t reg_min = tcb_base + 8U + (18U * sizeof(uint32_t));
        uintptr_t reg_max = tcb_base + 8U + (uintptr_t)portCONTEXT_FRAME_SIZE;

        if (((reg_top & 3U) == 0U) && (reg_top >= reg_min) && (reg_top <= reg_max)) {
            uint32_t *pRegFram = (uint32_t *)reg_top;
            pRegFram -= 16; /* pRegFram[-1]=SPSR, [0..14]=R0..R14, [15]=ret_PC */

            snprintf(buf, sizeof(buf), "R12:%08lx  R0:%08lx ",
                     (unsigned long)pRegFram[12], (unsigned long)pRegFram[0]);
            DisplayPutStr(24, 16 * 3 - 8, buf, 0, 208, 16);

            snprintf(buf, sizeof(buf), "R13:%08lx  R1:%08lx ",
                     (unsigned long)pRegFram[13], (unsigned long)pRegFram[1]);
            DisplayPutStr(24, 16 * 4 - 8, buf, 0, 208, 16);

            snprintf(buf, sizeof(buf), "R14:%08lx  R2:%08lx ",
                     (unsigned long)pRegFram[14], (unsigned long)pRegFram[2]);
            DisplayPutStr(24, 16 * 5 - 8, buf, 0, 208, 16);

            snprintf(buf, sizeof(buf), "R15:%08lx  R3:%08lx ",
                     (unsigned long)pRegFram[15], (unsigned long)pRegFram[3]);
            DisplayPutStr(24, 16 * 6 - 8, buf, 0, 208, 16);

            snprintf(buf, sizeof(buf), "CPSR:%08lx FAR:%08lx ",
                     (unsigned long)pRegFram[-1], (unsigned long)address);
            DisplayPutStr(24, 16 * 7 - 8, buf, 0, 208, 16);
        } else {
            snprintf(buf, sizeof(buf), "FAR:%08lx FSR:%02lx ",
                     (unsigned long)address, (unsigned long)FSR);
            DisplayPutStr(24, 16 * 3 - 8, buf, 0, 208, 16);
        }
    }

    g_vm_status = VM_STATUS_UNCONSCIOUS;
}

unsigned char blockChksum(const char *block, unsigned int blockSize)
{
    unsigned char sum = 0x5AU;
    for (unsigned int i = 0U; i < blockSize; i++) {
        sum = (unsigned char)(sum + (unsigned char)block[i]);
    }
    return sum;
}

bool transBinMode = false;
char *binBuf = NULL;
uint32_t cdcBlockCnt = 0U;

void MscSetCmd(char *cmd);

static bool __attribute__((target("thumb"))) parse_u32_decimal(const char *s, const char **endp, uint32_t *out)
{
    if (s == NULL || out == NULL || *s < '0' || *s > '9') {
        return false;
    }
    uint32_t val = 0U;
    while (*s >= '0' && *s <= '9') {
        uint32_t digit = (uint32_t)(*s - '0');
        if (val > (UINT32_MAX - digit) / 10U) {
            return false;
        }
        val = val * 10U + digit;
        ++s;
    }
    *out = val;
    if (endp != NULL) {
        *endp = s;
    }
    return true;
}

static bool __attribute__((target("thumb"))) parse_one_u32_arg(const char *s, uint32_t *a)
{
    const char *p = NULL;
    return parse_u32_decimal(s, &p, a) && (*p == '\0');
}

static bool __attribute__((target("thumb"))) parse_two_u32_args(const char *s, uint32_t *a, uint32_t *b)
{
    const char *p = NULL;
    if (!parse_u32_decimal(s, &p, a) || *p != ',') {
        return false;
    }
    return parse_u32_decimal(p + 1, &p, b) && (*p == '\0');
}

void __attribute__((target("thumb"))) parseCDCCommand(char *cmd)
{
    if (!usb_maintenance || cmd == NULL) {
        return;
    }

    if (strcmp(cmd, "PING") == 0) {
        slowDownEnable(false);

        /* Always disable battery charger BEFORE suspending pMainThread so charging
         * can never remain active without safety monitoring. */
        portChargeEnable(false);

        if (pMainThread != NULL) {
            vTaskSuspend(pMainThread);
        }
        if (pDispTask != NULL) {
            vTaskSuspend(pDispTask);
        }
        if (pKevSvcTask != NULL) {
            vTaskSuspend(pKevSvcTask);
        }

        printf("CDC PING\n");
        MscSetCmd("PONG\n");

        VMSuspend();
        return;
    }

    if (strcmp(cmd, "RESETDBUF") == 0) {
        if (binBuf == NULL) {
            binBuf = (char *)VMMGR_GetCacheAddress();
        }
        if (binBuf == NULL) {
            MscSetCmd("ERR\n");
            return;
        }
        printf("REC DATA BUF.\n");
        memset(binBuf, 0xFF, CDC_BINMODE_BUFSIZE);
        MscSetCmd("READY\n");
        return;
    }

    if (strcmp(cmd, "BUFCHK") == 0) {
        if (binBuf == NULL) {
            binBuf = (char *)VMMGR_GetCacheAddress();
        }
        if (binBuf == NULL) {
            MscSetCmd("ERR\n");
            return;
        }
        char res[16];
        uint8_t chk = blockChksum(binBuf, CDC_BINMODE_BUFSIZE);
        snprintf(res, sizeof(res), "CHKSUM:%02x\n", chk);
        MscSetCmd(res);
        return;
    }

    if (strncmp(cmd, "ERASEB:", 7) == 0) {
        uint32_t erase_blk = 0U;
        if (!parse_one_u32_arg(cmd + 7, &erase_blk) || (erase_blk >= NAND_TOTAL_BLOCKS)) {
            printf("ERASEB bad:%s\n", cmd);
            MscSetCmd("ERERR\n");
            return;
        }
        printf("ERASEB:%lu\n", (unsigned long)erase_blk);

        int ret = MTD_ErasePhyBlock(erase_blk);
        MscSetCmd((ret == 0) ? "EROK\n" : "ERERR\n");
        return;
    }

    if (strncmp(cmd, "PROGP:", 6) == 0) {
        uint32_t prog_page = 0U;
        uint32_t wrMeta = 0U;
        uint8_t mtbuff[32];

        if (binBuf == NULL) {
            printf("PROGP:NULL\n");
            MscSetCmd("PGERR\n");
            return;
        }
        if (!MTD_isDeviceInited() || MTD_getDeviceInfo()->PageSize_B != NAND_PAGE_SIZE ||
            !parse_two_u32_args(cmd + 6, &prog_page, &wrMeta) ||
            (prog_page > (NAND_TOTAL_PAGES - CDC_BINMODE_PAGES))) {
            printf("PROGP bad:%s\n", cmd);
            MscSetCmd("PGERR\n");
            return;
        }
        printf("PROGP:%lu,%lu\n", (unsigned long)prog_page, (unsigned long)wrMeta);

        if (wrMeta != 0U) {
            memset(mtbuff, 0xFF, sizeof(mtbuff));
            mtbuff[1] = 0x00;
            mtbuff[2] = 0x53; /* S */
            mtbuff[3] = 0x54; /* T */
            mtbuff[4] = 0x4D; /* M */
            mtbuff[5] = 0x50; /* P */
        }

        int ret = 0;
        for (uint32_t i = 0U; i < CDC_BINMODE_PAGES; i++) {
            uint32_t page = prog_page + i;
            uint8_t *data = (uint8_t *)&binBuf[i * NAND_PAGE_SIZE];
            if (wrMeta != 0U) {
                ret = MTD_WritePhyPageWithMeta(page, 6U, data, mtbuff);
            } else {
                ret = MTD_WritePhyPage(page, data);
            }
            if (ret != 0) {
                printf("PROGP err p%lu (%d)\n", (unsigned long)page, ret);
                break;
            }

            ret = MTD_VerifyPhyPage(page, data, wrMeta != 0U ? 6U : 0U, mtbuff);
            if (ret != 0) {
                printf("PROGP rbk p%lu\n", (unsigned long)page);
                break;
            }
        }

        MscSetCmd((ret == 0) ? "PGOK\n" : "PGERR\n");
        return;
    }

    if (strncmp(cmd, "MKNCB:", 6) == 0) {
        uint32_t stblock = 0U;
        uint32_t pages = 0U;

        if (!parse_two_u32_args(cmd + 6, &stblock, &pages) ||
            (stblock >= NAND_TOTAL_BLOCKS) ||
            (pages == 0U) ||
            (pages > (NAND_TOTAL_PAGES - (stblock * NAND_PAGES_PER_BLOCK))) ||
            !MTD_isDeviceInited()) {
            printf("MKNCB bad:%s\n", cmd);
            MscSetCmd("MKERR\n");
            return;
        }
        printf("MKNCB:%lu,%lu\n", (unsigned long)stblock, (unsigned long)pages);
        int ret = mkSTMPNandStructure(stblock, pages);
        MscSetCmd(ret == 0 ? "MKOK\n" : "MKERR\n");
        return;
    }

    if (strcmp(cmd, "REBOOT") == 0) {
        portBoardReset();
        return;
    }

    if (strcmp(cmd, "ERASEALL") == 0) {
        (void)MTD_EraseAllBLock();
        return;
    }

    if (strcmp(cmd, "MSCDATA") == 0) {
        tud_disconnect();
        /* Resume display service before queueing display commands (PING suspended it) */
        if (pDispTask != NULL) {
            vTaskResume(pDispTask);
        }
        DisplayClean();
        DisplayPutStr(0, 0, "USB MSC Mode.", 0, 255, 16);
        vTaskDelay(pdMS_TO_TICKS(200));
        g_MSC_Configuration = MSC_CONF_SYS_DATA;
        msc_start_data_io();
        vTaskDelay(pdMS_TO_TICKS(10));
        tud_connect();
        return;
    }
}

volatile uint32_t g_CDC_TransTo = 100U;

/* Match TinyUSB and its helpers to avoid ARM/Thumb veneers in scarce Loader SRAM. */
void __attribute__((target("thumb"))) tud_cdc_line_state_cb(uint8_t itf, bool dtr, bool rts)
{
    (void)itf;
    cdc_line_coding_t c;

    (void)dtr;
    tud_cdc_get_line_coding(&c);

    switch (c.bit_rate) {
    case 14400:
        g_CDC_TransTo = CDC_PATH_LOADER;
        tud_cdc_write_str("USB CDC-ACM OPEN.\n");
        break;
    case 9600:
        g_CDC_TransTo = CDC_PATH_SYS;
        break;
    case 38400:
        g_CDC_TransTo = CDC_PATH_SCRCAP;
        break;
    default:
        break;
    }

    tud_cdc_read_flush();
    transBinMode = rts;
    if (transBinMode) {
        cdcBlockCnt = 0U;
    }
}

char cdc_path_loader_buffer[64] __attribute__((section(".usb_work_bss")));

void __attribute__((target("thumb"))) tud_cdc_rx_cb(uint8_t itf)
{
    (void)itf;

    if (g_CDC_TransTo == CDC_PATH_SYS) {
        if (tud_cdc_available() > 0U) {
            LLIO_NotifySerialRxAvailable();
        }
        return;
    }

    if (g_CDC_TransTo == CDC_PATH_LOADER) {
        uint32_t cnt = tud_cdc_read(cdc_path_loader_buffer, sizeof(cdc_path_loader_buffer) - 1U);
        if (cnt > 0U) {
            cdc_path_loader_buffer[cnt] = '\0';
            printf("cmd:%s\n", cdc_path_loader_buffer);

            if (strcmp(cdc_path_loader_buffer, "getstatus") == 0) {
                printTaskList();
            } else if (usb_maintenance && strcmp(cdc_path_loader_buffer, "poweroff") == 0) {
                /* The current callback is serialized with EDB commands by
                 * TinyUSB. An MSC export is a separate owner: do not cut it. */
                if (msc_busy() || portBoardPowerOffMaintenance() != 0) {
                    tud_cdc_write_str("OFF refused: save/eject, unplug.\n");
                    tud_cdc_write_flush();
                }
            } else if (usb_maintenance && strcmp(cdc_path_loader_buffer, "clearall") == 0) {
                VMSuspend();
                FTL_ClearAllSector();
                printf("clear all sector.\n");
            }
        }
        tud_cdc_read_flush();
    }
}

static volatile bool eraseDataMenu = false;
static volatile bool transScr = false;
static volatile int contrast_adj = 0;

extern uint32_t log_i;
extern uint32_t log_j;
extern char log_buf[SYS_LOG_BUFSIZE];

static void __attribute__((target("thumb"))) flush_usb_log_once(void)
{
    if (!usb_service_is_active() || g_CDC_TransTo != CDC_PATH_LOADER) {
        return;
    }
    for (int pass = 0; pass < 2; pass++) {
        uint32_t ava = tud_cdc_write_available();
        uint32_t cur_i = *(volatile uint32_t *)&log_i;
        uint32_t cur_j = *(volatile uint32_t *)&log_j;

        if (cur_i >= SYS_LOG_BUFSIZE) {
            cur_i = 0U;
        }
        if (cur_j >= SYS_LOG_BUFSIZE) {
            cur_j = 0U;
            *(volatile uint32_t *)&log_j = 0U;
        }

        if ((ava == 0U) || (cur_j == cur_i)) {
            break;
        }

        uint32_t chunk = (cur_j < cur_i) ? (cur_i - cur_j) : (SYS_LOG_BUFSIZE - cur_j);
        if (chunk > ava) {
            chunk = ava;
        }
        uint32_t written = tud_cdc_write(&log_buf[cur_j], chunk);
        if (written == 0U) {
            break;
        }
        tud_cdc_write_flush();
        cur_j += written;
        if (cur_j >= SYS_LOG_BUFSIZE) {
            cur_j = 0U;
        }
        *(volatile uint32_t *)&log_j = cur_j;
    }
}

static uint32_t __attribute__((noinline)) sample_battery(void)
{
    /* A timeout/zero conversion is unknown, not a fresh BATTMONITOR value. */
    return portLRADCConvCh(7, 1) ? portGetBatterVoltage_mv() : 0U;
}

static void __attribute__((target("thumb"))) battery_mon_publish(uint32_t batt_voltage, bool verbose_log)
{
    static int last_bat_ind = -1;
    if (g_temp_requested || verbose_log) {
        /* Fast SWI readers only request a sample. The monitor task owns
         * sensor power and LRADC mutex operations. No sampling while unused. */
        g_temp_requested = false;
        HW_LRADC_CTRL2_CLR(BM_LRADC_CTRL2_TEMPSENSE_PWD);
        portDelayus(50);
        int32_t ch4 = (int32_t)portLRADCConvCh(4, 5);
        int32_t ch3 = (int32_t)portLRADCConvCh(3, 5);
        HW_LRADC_CTRL2_SET(BM_LRADC_CTRL2_TEMPSENSE_PWD);
        if (ch4 && ch3) g_core_temp = ((ch4 - ch3) * 253 - 273150) / 1000;
    }

    extern bool g_chargeEnable;
#if CONFIG_ENABLE_USB_CHARGING
    if (g_chargeEnable) {
        if (batt_voltage >= 1420U) {
            HW_POWER_5VCTRL.B.ENABLE_DCDC = 0;
            if (batt_voltage >= 1500U) {
                portChargeEnable(false);
            }
        }
    }
#else
    if (g_chargeEnable || (HW_POWER_CHARGE.B.PWD_BATTCHRG == 0U)) {
        portChargeEnable(false);
    }
#endif

    g_batt_volt = batt_voltage;

    if (verbose_log) {
        uint32_t vatt_adc = portLRADCConvCh(7, 5);
        uint32_t vdd5v_voltage = (portLRADCConvCh(5, 5) * 9U) / 5U;
        uint32_t vddio_mv = (portLRADCConvCh(6, 5) * 9U) / 10U;
        printf("Batt. voltage:%lu mv, adc:%lu\nVDDIO: %lu mV\nVDD5V: %lu mV\n",
               (unsigned long)batt_voltage, (unsigned long)vatt_adc, (unsigned long)vddio_mv, (unsigned long)vdd5v_voltage);
        printf("Core Temp: %ld C\nPower Speed:%lu\n", (long)g_core_temp, (unsigned long)portGetPWRSpeed());
    }

    uint32_t show_bat_val = batt_voltage;
    if (show_bat_val > 1500U) {
        show_bat_val = 1500U;
    }
    if (show_bat_val < 800U) {
        show_bat_val = 800U;
    }

    int n = 0;
    uint32_t pct = ((show_bat_val - 800U) * 100U) / (1500U - 800U);
    if (pct >= 25U) {
        n |= (1 << 0);
    }
    if (pct >= 50U) {
        n |= (1 << 1);
    }
    if (pct >= 75U) {
        n |= (1 << 2);
    }
    if (pct >= 100U) {
        n |= (1 << 3);
    }
    if (n != last_bat_ind) {
        last_bat_ind = n;
        DisplaySetIndicate(-1, n);
    }
}

static void __attribute__((target("thumb"))) battery_mon_step(bool verbose_log)
{
    uint32_t batt_voltage = sample_battery();
    if (portPowerUpdateForBattery(batt_voltage)) update_cpu_freq();
    battery_mon_publish(batt_voltage, verbose_log);
}

void __attribute__((target("thumb"))) vMainThread_thumb_entry(void *pvParameters)
{
    (void)pvParameters;

    if (g_boot_events != NULL) {
        (void)xEventGroupWaitBits(g_boot_events,
                                  EVT_FTL_READY | EVT_DISP_READY,
                                  pdFALSE,
                                  pdTRUE,
                                  portMAX_DELAY);
    }

    update_cpu_freq();

    printf("FTL Code:%ld\n", (long)(int32_t)g_FTL_status);

    TickType_t disp_ready_tick = xTaskGetTickCount();
    g_batt_volt = sample_battery();
    portPowerCheckBootDowngrade(g_batt_volt);

    /* Defer full-speed unlock and VDDD ramp until System's first frame finishes flushing
     * (bounded timeout for F2/F3/No-System recovery). Zero fixed wait on healthy battery. */
    if (g_boot_events != NULL) {
        bool fast = (g_batt_volt || portPowerOn5VSupply()) && portPowerFastUnlockOK();
        TickType_t ui_wait = fast ? pdMS_TO_TICKS(1000) : pdMS_TO_TICKS(1500);
        (void)xEventGroupWaitBits(g_boot_events,
                                  EVT_UI_READY,
                                  pdFALSE,
                                  pdTRUE,
                                  ui_wait);
    }

    uint32_t batt_mv = sample_battery();
    portPowerNoteBootLoad(batt_mv);
    if (!(batt_mv || portPowerOn5VSupply()) || !portPowerFastUnlockOK()) {
        TickType_t elapsed = xTaskGetTickCount() - disp_ready_tick;
        if (elapsed < pdMS_TO_TICKS(500)) {
            vTaskDelay(pdMS_TO_TICKS(500) - elapsed);
            batt_mv = sample_battery(); /* sample the settled, loaded rail */
        }
    }

    /* Release boot clock floor immediately on strong battery / steady USB 5V; keep the full
     * 1000 ms floor on weak batteries or after any brownout. */
    portPowerCompleteBootWithBattery(batt_mv);
    battery_mon_publish(batt_mv, false);
    update_cpu_freq();

    uint32_t tick100 = 0U;

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(100));
        tick100++;
        rtc_check_seconds();

        /* No mode requests USB after a normal boot or successful STOP.
         * A full USB event queue may have delayed the detach request. */
        if (usb_service_is_active() && !usb_maintenance_enabled() &&
            !msc_data_requested()) {
            usb_service_notify_5v(false);
        }

        if (portPowerService100ms()) {
            update_cpu_freq();
        }

        if ((tick100 % 2U) == 0U) {
            flush_usb_log_once();
        }
        if ((tick100 % 10U) == 0U) {
            update_cpu_freq();
            bool verbose_log = false;
            if ((tick100 % 30U) == 0U) {
                (void)update_mem_comp_rate();
                verbose_log = usb_service_is_active() && tud_cdc_connected();
            }
            battery_mon_step(verbose_log);
        }
        if ((tick100 % 300U) == 0U) {
            if (usb_service_is_active() && tud_cdc_connected()) {
                printTaskList();
            }
        }

        int adj = contrast_adj;
        if (adj != 0) {
            extern uint32_t g_lcd_contrast;
            int32_t next_contrast = (int32_t)g_lcd_contrast + adj;
            if (next_contrast < 0) {
                next_contrast = 0;
            } else if (next_contrast > 255) {
                next_contrast = 255;
            }
            g_lcd_contrast = (uint32_t)next_contrast;
            DisplaySetContrast((uint8_t)g_lcd_contrast);
        }

        if (eraseDataMenu) {
            VMSuspend();
            DisplayClean();

            uint32_t key;
            uint8_t op = 0U;
            DisplayFillBox(4, 4, 252, 20, 0);
            DisplayPutStr(36, 5, "Device Maintenance Menu ", 255, 0, 16);

            do {
                DisplayFillBox(8, 24, 248, 120, 208);
                DisplayPutStr(36, 44, "[F1]  Clear System Data ", 32, 208, 16);
                DisplayPutStr(36, 60, "[F2]  Erase All Flash ", 32, 208, 16);
                DisplayPutStr(36, 76, "[F3]  Exit & Reboot ", 32, 208, 16);

                vTaskDelay(pdMS_TO_TICKS(200));
                key = waitAnyKey();

                DisplayFillBox(8, 24, 248, 120, 208);
                vTaskDelay(pdMS_TO_TICKS(200));
                if (key == KEY_F1) {
                    DisplayPutStr(16, 32, "Clear System Data?", 32, 208, 16);
                    DisplayPutStr(16, 104, "[Enter]: YES    [Else]: NO ", 32, 208, 16);

                    key = waitAnyKey();

                    DisplayFillBox(8, 24, 248, 120, 208);
                    if (key == KEY_ENTER) {
                        DisplayFillBox(32, 32, 224, 64, 128);
                        DisplayPutStr(48, 42, "Clearing System Data", 255, 128, 16);
                        DisplayFillBox(48, 80, 208, 96, 200);
                        DisplayFillBox(50, 82, 206, 94, 255);

                        for (uint32_t i = FLASH_DATA_BLOCK; i < NAND_TOTAL_BLOCKS; i++) {
                            (void)MTD_ErasePhyBlock(i);
                            DisplayFillBox(52, 84, 52U + (i * 15U) / 100U, 92, 16);
                        }
                        op = 1U;
                    }
                } else if (key == KEY_F2) {
                    DisplayPutStr(16, 32, "Erase ALL Flash? ", 32, 208, 16);
                    DisplayPutStr(16, 104, "[Enter]: YES    [Else]: NO ", 32, 208, 16);

                    key = waitAnyKey();

                    DisplayFillBox(8, 24, 248, 120, 208);
                    if (key == KEY_ENTER) {
                        DisplayFillBox(32, 32, 224, 64, 128);
                        DisplayPutStr(60, 42, "Erasing All Flash", 255, 128, 16);
                        DisplayFillBox(48, 80, 208, 96, 200);
                        DisplayFillBox(50, 82, 206, 94, 255);

                        for (uint32_t i = 0U; i < NAND_TOTAL_BLOCKS; i++) {
                            (void)MTD_ErasePhyBlock(i);
                            DisplayFillBox(52, 84, 52U + (i * 15U) / 100U, 92, 16);
                        }
                        op = 2U;
                    }
                } else if (key == KEY_F3) {
                    op = 1U;
                }
            } while (op == 0U);

            DisplayFillBox(8, 24, 248, 120, 208);
            if (op == 1U) {
                DisplayPutStr(48, 52, "Device is Rebooting", 32, 208, 16);
                vTaskDelay(pdMS_TO_TICKS(500));
                portBoardReset();
            } else if (op == 2U) {
                DisplayClean();
                DisplayPutStr(76, 52, "Flash Cleared ", 0, 255, 16);
                vTaskDelay(pdMS_TO_TICKS(500));
                portBoardReset();
            }
        }

        if (transScr) {
            vTaskDelay(pdMS_TO_TICKS(1000));

            uint8_t *vramBuf = pvPortMalloc(256U * 3U);
            if (vramBuf != NULL) {
                for (uint32_t y = 0U; y < 127U; y += 3U) {
                    uint32_t y_end = y + 2U;
                    if (y_end > 126U) {
                        y_end = 126U;
                    }
                    uint32_t rows = y_end - y + 1U;
                    volatile bool fin = false;

                    DisplayReadArea(0U, y, 255U, y_end, vramBuf, (bool *)&fin);
                    while (!fin) {
                        vTaskDelay(pdMS_TO_TICKS(30));
                    }

                    tud_cdc_write(vramBuf, 256U * rows);
                    tud_cdc_write_flush();
                    vTaskDelay(pdMS_TO_TICKS(15));
                }

                vPortFree(vramBuf);
            }

            vTaskDelay(pdMS_TO_TICKS(100));
            transScr = false;
        }
    }
}

void __attribute__((target("arm"))) vMainThread(void *pvParameters)
{
    vMainThread_thumb_entry(pvParameters);
}

int __attribute__((target("thumb"))) capt_ON_Key(int ck, int cp)
{
    if (ck == KEY_PLUS) {
        contrast_adj = (cp != 0) ? 1 : 0;
        return 1;
    }

    if (ck == KEY_SUBTRACTION) {
        contrast_adj = (cp != 0) ? -1 : 0;
        return 1;
    }

    if ((ck == KEY_F5) && (cp != 0)) { /* [ON] + [F5] */
        eraseDataMenu = true;
        return 1;
    }

    if ((ck == KEY_F2) && (cp != 0)) {
        if (g_CDC_TransTo == CDC_PATH_SCRCAP) {
            if (!transScr) {
                transScr = true;
            }
        }
        return 1;
    }

    return 0;
}

void __attribute__((target("arm"), noinline)) waitIRQ(int r)
{
    (void)r;

    HW_CLKCTRL_CPU_SET(BM_CLKCTRL_CPU_INTERRUPT_WAIT);
    __asm volatile(
        "mov    r0, #0                  \n\t"
        "mcr    p15, 0, r0, c7, c0, 4   \n\t"
        "nop                            \n\t"
        :
        :
        : "r0", "memory"
    );
    HW_CLKCTRL_CPU_CLR(BM_CLKCTRL_CPU_INTERRUPT_WAIT);
}

void vApplicationIdleHook(void)
{
    waitIRQ(0);
}

static void create_task_or_panic(TaskFunction_t fn,
                                 const char *name,
                                 uint16_t stack_depth,
                                 void *param,
                                 UBaseType_t prio,
                                 TaskHandle_t *out_handle)
{
    BaseType_t rc = xTaskCreate(fn, name, stack_depth, param, prio, out_handle);
    if (rc != pdPASS) {
        PANIC("xTaskCreate failed: %s\n", name);
    }
}

void __attribute__((target("thumb"))) _startup(void)
{
    rtc_boot_sample();
    /* Diagnostics use a bounded, unbuffered Loader emitter; no stdio init. */
    printf("OSLoader #%d\n", bootTimes);

    boardInit();
    /* Physical boot modes must be sampled before USB and scheduler. */
    usb_maintenance = key_sample_boot_mode();

    g_boot_events = xEventGroupCreate();
    if (g_boot_events == NULL) {
        PANIC("Failed to create g_boot_events\n");
    }
    DisplayQueueInit();

    create_task_or_panic(vMTDSvc, "MTD Svc", configMINIMAL_STACK_SIZE, NULL, configMAX_PRIORITIES - 2, NULL);
    create_task_or_panic(vFTLSvc, "FTL Svc", configMINIMAL_STACK_SIZE + 64U, NULL, configMAX_PRIORITIES - 3, NULL);
    create_task_or_panic(vDispSvc, "Display Svc", configMINIMAL_STACK_SIZE, NULL, configMAX_PRIORITIES - 3, &pDispTask);

    create_task_or_panic(vTaskTinyUSB, "TinyUSB", configMINIMAL_STACK_SIZE + 128U, NULL, configMAX_PRIORITIES - 4, NULL);

    /* Keep vVMMgrSvc strictly above any task touching VM memory to prevent page-fault livelock */
    create_task_or_panic(vVMMgrSvc, "VM Svc", configMINIMAL_STACK_SIZE, NULL, configMAX_PRIORITIES - 2, NULL);

    create_task_or_panic(vKeysSvc, "Keys Svc", configMINIMAL_STACK_SIZE, NULL, configMAX_PRIORITIES - 1, &pKevSvcTask);

    create_task_or_panic(vLLAPISvc, "LLAPI Svc", configMINIMAL_STACK_SIZE, NULL, configMAX_PRIORITIES - 5, &pLLAPITask);
    create_task_or_panic(LLIRQ_task, "LLIRQ Svc", 140U, NULL, configMAX_PRIORITIES - 6, &pLLIRQTask);

    create_task_or_panic(System, "System", 160U, NULL, configMAX_PRIORITIES - 7, &pSysTask);

    /* Main Thread absorbs periodic Status Print, USB Log, and Battery Mon */
    create_task_or_panic(vMainThread, "Main Thread", configMINIMAL_STACK_SIZE, NULL, configMAX_PRIORITIES - 4, &pMainThread);

    vTaskStartScheduler();
    printf("booting fail.\n");

    while (1) {
    }
}

void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask;
    PANIC("StackOverflowHook:%s\n", (pcTaskName != NULL) ? pcTaskName : "(null)");
}

void vAssertCalled(const char *file, int line)
{
    PANIC("ASSERT %s:%d\n", (file != NULL) ? file : "(null)", line);
}

#if (configUSE_TIMERS == 1)
void vApplicationGetTimerTaskMemory(StaticTask_t **ppxTimerTaskTCBBuffer,
                                    StackType_t **ppxTimerTaskStackBuffer,
                                    uint32_t *pulTimerTaskStackSize)
{
    static StaticTask_t xTimerTaskTCB;
    static StackType_t uxTimerTaskStack[configTIMER_TASK_STACK_DEPTH] __attribute__((aligned(8)));

    *ppxTimerTaskTCBBuffer = &xTimerTaskTCB;
    *ppxTimerTaskStackBuffer = uxTimerTaskStack;
    *pulTimerTaskStackSize = configTIMER_TASK_STACK_DEPTH;
}
#endif

void vApplicationMallocFailedHook(void)
{
    PANIC("ASSERT: Out of Memory.\n");
}
