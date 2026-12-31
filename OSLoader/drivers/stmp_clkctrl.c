#include <stdint.h>

#include "board_up.h"
#include "clkctrl_up.h"
#include "regsclkctrl.h"
#include "regsdigctl.h"
#include "regspower.h"

#include "../debug.h"

#include "SystemConfig.h"

#define PLL_FREQ_HZ                   (480000000UL)
#define CLKCTRL_PLL_SETTLE_US         (20U)
#define CLKCTRL_BUSY_TIMEOUT_ITERS    (100000U)
#define CLKCTRL_ISR_BUSY_TIMEOUT_ITERS (2000U)

#define CLKCTRL_CPU_DIV_MIN           (1U)
#define CLKCTRL_CPU_DIV_MAX           (1023U)
#define CLKCTRL_HCLK_DIV_MIN          (2U)
#define CLKCTRL_HCLK_DIV_MAX          (31U)
#define CLKCTRL_CPU_FRAC_MIN          (27U) /* 8640/27 = 320 MHz max */
#define CLKCTRL_CPU_FRAC_MAX          (35U)

static volatile int g_slowdown_enable = 0;
static volatile uint8_t g_boot_div_floor = 2U;
static volatile uint8_t g_power_div_floor = 1U;
static volatile uint8_t g_brownout_div_floor = 1U;
static volatile uint8_t g_shutdown_div_floor = 1U;
static volatile uint8_t g_display_div_floor = 1U;
static uint32_t g_target_cpu_div = CPU_DIVIDE_NORMAL;

static uint32_t clkctrl_min_div_locked(void)
{
    uint32_t floor = CLKCTRL_CPU_DIV_MIN;
    uint32_t b = g_boot_div_floor;
    uint32_t p = g_power_div_floor;
    uint32_t bo = g_brownout_div_floor;
    uint32_t sd = g_shutdown_div_floor;
    uint32_t disp = g_display_div_floor;

    if (b > floor) {
        floor = b;
    }
    if (p > floor) {
        floor = p;
    }
    if (bo > floor) {
        floor = bo;
    }
    if (sd > floor) {
        floor = sd;
    }
    if (disp > floor) {
        floor = disp;
    }
    if (floor > CLKCTRL_CPU_DIV_MAX) {
        floor = CLKCTRL_CPU_DIV_MAX;
    }
    return floor;
}

static bool cpu_ref_ready(uint32_t mask, uint32_t timeout)
{
    while (HW_CLKCTRL_CPU_RD() & mask) {
        if (--timeout == 0U) return false;
    }
    return true;
}

static bool setCPUDivider_hw(uint32_t div, uint32_t timeout)
{
    const uint32_t busy = BM_CLKCTRL_CPU_BUSY_REF_CPU | BM_CLKCTRL_CPU_BUSY_REF_XTAL;
    if (!cpu_ref_ready(busy, timeout)) return false;
    /* A failed SET must never be followed by a CLR. */
    BF_SETV(CLKCTRL_CPU, DIV_CPU, div);
    if (!cpu_ref_ready(busy, timeout)) return false;
    uint32_t applied = HW_CLKCTRL_CPU.B.DIV_CPU;
    if ((applied & div) != div) return false;
    uint32_t extra = applied & ~div;
    if (extra != 0U) {
        BF_CLRV(CLKCTRL_CPU, DIV_CPU, extra);
        if (!cpu_ref_ready(busy, timeout)) return false;
    }
    return HW_CLKCTRL_CPU.B.DIV_CPU == div;
}

static bool setCPUDivider_locked(uint32_t div)
{
    uint32_t floor = clkctrl_min_div_locked();
    if (div < floor) div = floor;
    if (HW_CLKCTRL_CPU.B.DIV_CPU == div)
        return (HW_CLKCTRL_CPU_RD() &
                (BM_CLKCTRL_CPU_BUSY_REF_CPU | BM_CLKCTRL_CPU_BUSY_REF_XTAL)) == 0U;
    return setCPUDivider_hw(div, CLKCTRL_BUSY_TIMEOUT_ITERS);
}

static void setCPUDivider_isr_fast(uint32_t div)
{
    if (div < CLKCTRL_CPU_DIV_MIN || div > CLKCTRL_CPU_DIV_MAX) {
        return;
    }
    if (HW_CLKCTRL_CPU.B.DIV_CPU >= div) {
        return;
    }
    (void)setCPUDivider_hw(div, CLKCTRL_ISR_BUSY_TIMEOUT_ITERS);
}

static bool clkctrl_reapply_div_locked(void)
{
    uint32_t want = g_target_cpu_div;
    /* Separate user clock policy from battery protection and VDDD. */
    uint32_t cap = g_slowdown_enable == 2 ? CPU_DIVIDE_PWRSAVE :
                   g_slowdown_enable == 1 ? 2U : 1U;
    if (want < cap) want = cap;
    return setCPUDivider_locked(want);
}

static bool hbus_ready(void)
{
    uint32_t timeout = CLKCTRL_BUSY_TIMEOUT_ITERS;
    while (BF_RD(CLKCTRL_HBUS, BUSY))
        if (--timeout == 0U) return false;
    return true;
}

static bool set_hclk_div_locked(uint32_t div)
{
    if (!hbus_ready()) return false;
    if (HW_CLKCTRL_HBUS.B.DIV == div) return true;
    BF_SETV(CLKCTRL_HBUS, DIV, div);
    if (!hbus_ready()) return false;
    uint32_t applied = HW_CLKCTRL_HBUS.B.DIV;
    if ((applied & div) != div) return false;
    uint32_t extra = applied & ~div;
    if (extra) {
        BF_CLRV(CLKCTRL_HBUS, DIV, extra);
        if (!hbus_ready()) return false;
    }
    return HW_CLKCTRL_HBUS.B.DIV == div;
}

bool setHCLKDivider(uint32_t div)
{
    if (div < CLKCTRL_HCLK_DIV_MIN || div > CLKCTRL_HCLK_DIV_MAX) return false;
    uint32_t irq_state = board_disable_irqs();
    bool ok = set_hclk_div_locked(div);
    board_restore_irqs(irq_state);
    return ok;
}

void slowDownEnable(int mode)
{
    uint32_t irq_state = board_disable_irqs();
    g_slowdown_enable = mode;
    clkctrl_reapply_div_locked();
    board_restore_irqs(irq_state);
}

void setCPUDivider(uint32_t div)
{
    if (div < CLKCTRL_CPU_DIV_MIN || div > CLKCTRL_CPU_DIV_MAX) {
        return;
    }
    uint32_t irq_state = board_disable_irqs();
    g_target_cpu_div = div;
    clkctrl_reapply_div_locked();
    board_restore_irqs(irq_state);
}

static bool clkctrl_update_floor(volatile uint8_t *slot, uint32_t min_div)
{
    if (min_div < CLKCTRL_CPU_DIV_MIN) {
        min_div = CLKCTRL_CPU_DIV_MIN;
    } else if (min_div > 255U) {
        min_div = 255U;
    }
    uint32_t irq_state = board_disable_irqs();
    *slot = (uint8_t)min_div;
    bool ok = clkctrl_reapply_div_locked();
    board_restore_irqs(irq_state);
    return ok;
}

void clkctrl_set_boot_floor(uint32_t min_div)
{
    clkctrl_update_floor(&g_boot_div_floor, min_div);
}

bool clkctrl_set_power_floor(uint32_t min_div)
{
    return clkctrl_update_floor(&g_power_div_floor, min_div);
}

void clkctrl_set_shutdown_floor(uint32_t min_div)
{
    clkctrl_update_floor(&g_shutdown_div_floor, min_div);
}

void clkctrl_set_display_floor(uint32_t min_div)
{
    clkctrl_update_floor(&g_display_div_floor, min_div);
}

void clkctrl_set_brownout_floor_isr(uint32_t min_div)
{
    if (min_div < CLKCTRL_CPU_DIV_MIN) {
        min_div = CLKCTRL_CPU_DIV_MIN;
    } else if (min_div > 4U) {
        min_div = 4U;
    }
    if (min_div > g_brownout_div_floor) {
        g_brownout_div_floor = min_div;
    }
    uint32_t floor = clkctrl_min_div_locked();
    setCPUDivider_isr_fast(floor);
}

void clkctrl_brownout_throttle_isr(void)
{
    uint32_t cur = g_brownout_div_floor;
    uint32_t next = (cur < 3U) ? 3U : 4U;
    g_brownout_div_floor = next;
    uint32_t floor = clkctrl_min_div_locked();
    setCPUDivider_isr_fast(floor);
}

void clkctrl_clear_brownout_floor(void)
{
    uint32_t irq_state = board_disable_irqs();
    g_brownout_div_floor = CLKCTRL_CPU_DIV_MIN;
    clkctrl_reapply_div_locked();
    board_restore_irqs(irq_state);
}

uint32_t clkctrl_get_effective_floor(void)
{
    return clkctrl_min_div_locked();
}

bool setCPUFracDivider(uint32_t div)
{
    if (div < CLKCTRL_CPU_FRAC_MIN || div > CLKCTRL_CPU_FRAC_MAX) return false;
    uint32_t irq = board_disable_irqs();
    bool ok = false;
    if (!cpu_ref_ready(BM_CLKCTRL_CPU_BUSY_REF_XTAL | BM_CLKCTRL_CPU_BUSY_REF_CPU,
                       CLKCTRL_BUSY_TIMEOUT_ITERS)) goto out;
    volatile uint8_t *const cpu_frac_reg = (volatile uint8_t *)HW_CLKCTRL_FRAC_ADDR;
    uint8_t cur = *cpu_frac_reg;
    bool bypass = BF_RD(CLKCTRL_CLKSEQ, BYPASS_CPU) != 0U;
    if (!bypass && (cur & 0x3FU) == div && (cur & 0x80U) == 0U) {
        ok = true;
        goto out;
    }

    /* Recovery from XTAL must not reconnect a fast reference to
     * an unverified bus divider. */
    if (!hbus_ready() || HW_CLKCTRL_HBUS.B.DIV < 2U ||
        !HW_CLKCTRL_PLLCTRL0.B.POWER || portPowerGetVdddTargetMv() == 0U ||
        (bypass && !clkctrl_reapply_div_locked())) goto out;
    BF_SET(CLKCTRL_CLKSEQ, BYPASS_CPU);
    if (!cpu_ref_ready(BM_CLKCTRL_CPU_BUSY_REF_XTAL, CLKCTRL_BUSY_TIMEOUT_ITERS) ||
        !HW_CLKCTRL_CLKSEQ.B.BYPASS_CPU) goto out;
    uint8_t prev = *cpu_frac_reg;
    *cpu_frac_reg = (uint8_t)(div & 0x3FU); /* byte write: updates ONLY CPUFRAC + clears CLKGATECPU */
    uint32_t polls = CLKCTRL_BUSY_TIMEOUT_ITERS;
    while (((*cpu_frac_reg ^ prev) & 0x40U) == 0U)
        if (--polls == 0U) goto out;  /* Stay on XTAL, never select an unverified PLL clock. */
    if ((*cpu_frac_reg & 0xBFU) != div) goto out;

    BF_CLR(CLKCTRL_CLKSEQ, BYPASS_CPU);
    ok = cpu_ref_ready(BM_CLKCTRL_CPU_BUSY_REF_CPU, CLKCTRL_BUSY_TIMEOUT_ITERS) &&
         !HW_CLKCTRL_CLKSEQ.B.BYPASS_CPU;
    if (!ok) BF_SET(CLKCTRL_CLKSEQ, BYPASS_CPU);
out:
    board_restore_irqs(irq);
    return ok;
}

static void enableUSBClock(bool enable)
{
    if (enable) {
        BF_SET(CLKCTRL_PLLCTRL0, EN_USB_CLKS);
    } else {
        BF_CLR(CLKCTRL_PLLCTRL0, EN_USB_CLKS);
    }
}

void portCLKCtrlInit(void)
{
    PowerPerfLevel_t prof = portPowerGetProfile();
    uint32_t target_frac = portPowerProfileFrac(prof);

    g_boot_div_floor = 2U;
    g_power_div_floor = (prof == PWR_PERF_LOW) ? 2U : 1U;
    g_brownout_div_floor = 1U;
    g_shutdown_div_floor = 1U;
    g_display_div_floor = 1U;
    g_target_cpu_div = CPU_DIVIDE_NORMAL;

    /* STMP3770 v1.04 §4.8.1–2: PLL_LOCK is reserved; use the
     * documented 10us power-on settling time with margin, never
     * wait for an undefined status bit. Configure the verified target
     * dividers while running from XTAL, then select the PLL once. */
    BF_SET(CLKCTRL_CLKSEQ, BYPASS_CPU);
    if (!HW_CLKCTRL_CLKSEQ.B.BYPASS_CPU) return;
    BF_SET(CLKCTRL_PLLCTRL0, POWER);
    portDelayus(CLKCTRL_PLL_SETTLE_US);
    if (!HW_CLKCTRL_PLLCTRL0.B.POWER) return;

    *(volatile uint8_t *)(HW_CLKCTRL_FRAC_CLR_ADDR + 0U) = 0x80U;
    if (portPowerGetVdddTargetMv() != 0U && set_hclk_div_locked(2U) &&
        setCPUDivider_locked(CPU_DIVIDE_NORMAL)) {
        BF_CS1(CLKCTRL_HBUS, SLOW_DIV, BV_CLKCTRL_HBUS_SLOW_DIV__BY4);
        HW_CLKCTRL_HBUS_SET(BM_CLKCTRL_HBUS_CPU_INSTR_AS_ENABLE |
                            BM_CLKCTRL_HBUS_CPU_DATA_AS_ENABLE |
                            BM_CLKCTRL_HBUS_APBHDMA_AS_ENABLE |
                            BM_CLKCTRL_HBUS_APBXDMA_AS_ENABLE |
                            BM_CLKCTRL_HBUS_TRAFFIC_AS_ENABLE |
                            BM_CLKCTRL_HBUS_TRAFFIC_JAM_AS_ENABLE |
                            BM_CLKCTRL_HBUS_AUTO_SLOW_MODE);
        (void)setCPUFracDivider(target_frac);
    }

    /* DIV_CPU >= 2 before selecting the high-frequency clock. The
     * boot floor remains active through the first System frame. */
    enableUSBClock(portPowerOn5VSupply());
}

void portGetCoreFreqDIV(uint32_t *CPU_DIV, uint32_t *CPU_Frac, uint32_t *HCLK_DIV)
{
    if (CPU_DIV != NULL) {
        *CPU_DIV = BF_RD(CLKCTRL_CPU, DIV_CPU);
    }
    if (CPU_Frac != NULL) {
        *CPU_Frac = BF_RD(CLKCTRL_FRAC, CPUFRAC);
    }
    if (HCLK_DIV != NULL) {
        *HCLK_DIV = BF_RD(CLKCTRL_HBUS, DIV);
    }
}
