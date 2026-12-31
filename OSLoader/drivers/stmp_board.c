#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "FTL_up.h"
#include "board_up.h"
#include "keyboard_up.h"
#include "regsapbh.h"
#include "regsapbx.h"
#include "regsgpmi.h"
#include "regspinctrl.h"
#include "regsecc8.h"
#include "regsusbphy.h"
#include "regsdigctl.h"
#include "regslcdif.h"
#include "regsclkctrl.h"
#include "regspower.h"
#include "regsrtc.h"
#include "rtc_up.h"
#include "regslradc.h"

#define BOARD_SFTRST_TIMEOUT_ITERS (100000U)

extern bool g_chargeEnable;

static uint32_t __attribute__((target("arm"), noinline)) board_read_cpsr(void)
{
    uint32_t cpsr;
    __asm volatile("mrs %0, cpsr" : "=r"(cpsr));
    return cpsr;
}

uint32_t __attribute__((target("arm"), noinline)) board_disable_irqs(void)
{
    uint32_t cpsr, masked;
    __asm volatile(
        "mrs %0, cpsr\n\t"
        "orr %1, %0, #0xC0\n\t"
        "msr cpsr_c, %1\n\t"
        : "=&r"(cpsr), "=&r"(masked)
        :
        : "memory"
    );
    return cpsr;
}

void __attribute__((target("arm"), noinline)) board_restore_irqs(uint32_t saved)
{
    __asm volatile("msr cpsr_c, %0" :: "r"(saved) : "memory");
}

bool board_is_task_ctx(void)
{
    uint32_t cpsr = board_read_cpsr();
    uint32_t mode = cpsr & 0x1FU;
    return (mode == 0x1FU || mode == 0x10U) &&
           ((cpsr & 0x80U) == 0U) &&
           (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) &&
           (xTaskGetCurrentTaskHandle() != NULL);
}

bool board_safe_ftl_sync(void)
{
    if (board_is_task_ctx() && FTL_inited()) {
        const char *name = pcTaskGetName(NULL);
        if (name != NULL &&
            strcmp(name, "FTL Svc") != 0 &&
            strcmp(name, "MTD Svc") != 0) {
            return FTL_Sync() == 0;
        }
    }
    return false;
}

uint64_t nsToCycles(uint64_t nstime, uint64_t period, uint64_t min)
{
    if (period == 0U) {
        return min;
    }
    uint64_t k = (nstime + period - 1U) / period;
    return (k > min) ? k : min;
}

uint32_t boardTick = 0;

uint32_t portBoardGetTime_us(void)
{
    return HW_DIGCTL_MICROSECONDS_RD();
}

uint32_t portBoardGetTime_ms(void)
{
    if (xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED)
        return portBoardGetTime_us() / 1000U;
    return xTaskGetTickCountFromISR() * portTICK_PERIOD_MS;
}

uint32_t portBoardGetTick(void)
{
    return portBoardGetTime_ms() - boardTick;
}

void portBoardResetTick(void)
{
    boardTick = portBoardGetTime_ms();
}

void portDelayus(uint32_t us)
{
    /* Even with DIGCTL frozen, this is a delay, not a status wait.
     * The PLL's absolute maximum is 480 MHz; 480 completed polls per
     * microsecond therefore cannot finish earlier than requested (each
     * poll costs at least one CPU cycle). Chunking prevents overflow.
     * With a working timer the normal elapsed-time path exits first. */
    while (us != 0U) {
        uint32_t chunk = us > 1000000U ? 1000000U : us;
        uint32_t start = HW_DIGCTL_MICROSECONDS_RD();
        uint32_t polls = chunk * 480U;
        while ((uint32_t)(HW_DIGCTL_MICROSECONDS_RD() - start) < chunk &&
               --polls != 0U) {
            ;
        }
        us -= chunk;
    }
}

/* Standard STMP3770 block soft-reset (SFTRST=bit 31, CLKGATE=bit 30,
 * SET at +4 bytes, CLR at +8 bytes). */
void __attribute__((noinline)) board_reset_block(volatile uint32_t *ctrl)
{
    uint32_t timeout = BOARD_SFTRST_TIMEOUT_ITERS;

    ctrl[2] = 0x80000000U;
    ctrl[2] = 0x40000000U;

    ctrl[1] = 0x80000000U;
    while (((ctrl[0] & 0x40000000U) == 0U) && (--timeout > 0U)) {
        ;
    }

    ctrl[2] = 0x80000000U;
    ctrl[2] = 0x40000000U;
}

static void GPMI_Init(void)
{
    BF_CLR(CLKCTRL_GPMI, CLKGATE);
    board_reset_block((volatile uint32_t *)HW_GPMI_CTRL0_ADDR);

    BF_CS8(
        PINCTRL_MUXSEL0,
        BANK0_PIN07, 0, //D7
        BANK0_PIN06, 0, //D6
        BANK0_PIN05, 0, //D5
        BANK0_PIN04, 0, //D4
        BANK0_PIN03, 0, //D3
        BANK0_PIN02, 0, //D2
        BANK0_PIN01, 0, //D1
        BANK0_PIN00, 0  //D0
    );

    BF_CS1(
        PINCTRL_MUXSEL4,
        BANK2_PIN15, 1 //GPMI_CE0N
    );

    BF_CS7(
        PINCTRL_MUXSEL1,
        BANK0_PIN25, 0, //RDn
        BANK0_PIN24, 0, //WRn
        BANK0_PIN23, 3, //IRQ
        BANK0_PIN22, 0, //RSTn
        BANK0_PIN19, 0, //RB0
        BANK0_PIN17, 0, //A1
        BANK0_PIN16, 0  //A0
    );

    BF_CS8(
        PINCTRL_DRIVE0,
        BANK0_PIN07_MA, 2, //12mA
        BANK0_PIN06_MA, 2, //12mA
        BANK0_PIN05_MA, 2, //12mA
        BANK0_PIN04_MA, 2, //12mA
        BANK0_PIN03_MA, 2, //12mA
        BANK0_PIN02_MA, 2, //12mA
        BANK0_PIN01_MA, 2, //12mA
        BANK0_PIN00_MA, 2  //12mA
    );

    BF_CS5(
        PINCTRL_DRIVE2,
        BANK0_PIN23_MA, 2, //12mA
        BANK0_PIN22_MA, 2, //12mA
        BANK0_PIN19_MA, 2, //12mA
        BANK0_PIN17_MA, 2, //12mA
        BANK0_PIN16_MA, 2  //12mA
    );

    BF_CS2(
        PINCTRL_DRIVE3,
        BANK0_PIN25_MA, 2, //12mA
        BANK0_PIN24_MA, 2  //12mA
    );
}

static void HardECC8_Init(void)
{
    board_reset_block((volatile uint32_t *)HW_ECC8_CTRL_ADDR);
    BF_CLR(ECC8_CTRL, AHBM_SFTRST);
}

static void USBPHYInit(void)
{
    board_reset_block((volatile uint32_t *)HW_USBPHY_CTRL_ADDR);
    /* R17 Safe Fallback: always power down USBPHY at boot regardless of false 5V (07H).
     * F2 MSC / F3 EDB explicitly re-enable USBPHY via dcd_init() -> usb_phy_enable(true). */
    HW_USBPHY_PWD_SET(0xffffffffU);
    BF_SET(DIGCTL_CTRL, USB_CLKGATE);
}

static void LCDIF_Init(void)
{
    BF_SET(CLKCTRL_CLKSEQ, BYPASS_PIX);
    BF_CLR(CLKCTRL_PIX, CLKGATE);
    board_reset_block((volatile uint32_t *)HW_LCDIF_CTRL_ADDR);
}

void portBoardRTCInit(void)
{
    uint32_t timeout = BOARD_SFTRST_TIMEOUT_ITERS;

    /* Never pulse SFTRST=1 on a running RTC block; only release reset & clock gate
     * so battery-backed HW_RTC_SECONDS and PERSISTENT0..5 survive power cycles. */
    BF_CLR(RTC_CTRL, SFTRST);
    while ((BF_RD(RTC_CTRL, SFTRST) != 0U) && (--timeout > 0U)) {
        ;
    }

    timeout = BOARD_SFTRST_TIMEOUT_ITERS;
    BF_CLR(RTC_CTRL, CLKGATE);
    while ((BF_RD(RTC_CTRL, CLKGATE) != 0U) && (--timeout > 0U)) {
        ;
    }
}

static int board_reset(bool user)
{
    /* Always power down the battery charger before resetting the SoC */
    HW_POWER_CHARGE_SET(BM_POWER_CHARGE_PWD_BATTCHRG);
    g_chargeEnable = false;

    /* Flush FTL journal only when safely in task context with IRQs enabled */
    (void)board_safe_ftl_sync();

    /* Best-effort RTC commit & standby cleanup; never block reboot on RTC busy */
    rtc_prepare_poweroff(user);

    uint32_t saved = board_disable_irqs();
    if (user && portOnKeyPressed() && HW_POWER_STS.B.PSWITCH) {
        /* This path can only be called from a schedulable user command. */
        board_restore_irqs(saved);
        return -1;
    }
    HW_CLKCTRL_RESET_WR(BM_CLKCTRL_RESET_CHIP);
    for (;;) {
        __asm volatile("nop");
    }
}

void portBoardReset(void)
{
    (void)board_reset(false);
}

int portBoardResetUser(void)
{
    return board_reset(true);
}

uint32_t portGetBatterVoltage_mv(void)
{
    uint32_t ad_val = BF_RD(POWER_BATTMONITOR, BATT_VAL);
    return ad_val * 8U;
}

uint32_t portGetPWRSpeed(void)
{
    uint8_t val;
    static uint8_t last_val = 0;
    static bool has_last = false;

    vTaskEnterCritical();
    HW_POWER_SPEED.B.CTRL = 0;
    portDelayus(1);
    HW_POWER_SPEED.B.CTRL = 1;
    portDelayus(1);
    HW_POWER_SPEED.B.CTRL = 3;
    val = HW_POWER_SPEED.B.STATUS;
    vTaskExitCritical();

    if (!has_last) {
        last_val = val;
        has_last = true;
    }
    uint32_t avg = ((uint32_t)val + (uint32_t)last_val) / 2U;
    last_val = val;
    return avg;
}

void portBoardInit(void)
{
    USBPHYInit();
    board_reset_block((volatile uint32_t *)HW_APBH_CTRL0_ADDR);
    board_reset_block((volatile uint32_t *)HW_APBX_CTRL0_ADDR);
    GPMI_Init();
    HardECC8_Init();
    LCDIF_Init();
}
