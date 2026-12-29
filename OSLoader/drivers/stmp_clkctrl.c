#include <stdint.h>

#include "board_up.h"
#include "clkctrl_up.h"
#include "regsclkctrl.h"
#include "regsdigctl.h"
#include "regspower.h"

#include "../debug.h"

#include "SystemConfig.h"

#define PLL_FREQ_HZ                   (480000000UL)
#define CLKCTRL_PLL_LOCK_TIMEOUT_US   (5000U)
#define CLKCTRL_BUSY_TIMEOUT_ITERS    (100000U)
#define CLKCTRL_ISR_BUSY_TIMEOUT_ITERS (2000U)

#define CLKCTRL_CPU_DIV_MIN           (1U)
#define CLKCTRL_CPU_DIV_MAX           (1023U)
#define CLKCTRL_HCLK_DIV_MIN          (1U)
#define CLKCTRL_HCLK_DIV_MAX          (31U)
#define CLKCTRL_CPU_FRAC_MIN          (18U)
#define CLKCTRL_CPU_FRAC_MAX          (35U)

static volatile int g_slowdown_enable = 0;
static uint8_t min_cpu_frac_sd = CPU_DIVIDE_IDLE_INTIAL;
static uint32_t g_slowdown_depth = 0;
static volatile uint8_t g_boot_div_floor = 2U;
static volatile uint8_t g_power_div_floor = 1U;
static volatile uint8_t g_brownout_div_floor = 1U;
static volatile uint8_t g_shutdown_div_floor = 1U;
static volatile uint8_t g_display_div_floor = 1U;
static uint32_t g_target_cpu_div = CPU_DIVIDE_NORMAL;

/*
 * IRQ-safe critical section helpers (work both pre-scheduler in CLKCtrlInit()
 * and post-scheduler across FreeRTOS tasks, compiled as ARM for MRS/MSR).
 */
static uint32_t __attribute__((target("arm"), noinline)) clkctrl_irq_save(void)
{
    uint32_t cpsr;
    uint32_t tmp;
    __asm volatile(
        "mrs %0, cpsr\n\t"
        "orr %1, %0, #0x80\n\t"
        "msr cpsr_c, %1\n\t"
        : "=&r"(cpsr), "=&r"(tmp)
        :
        : "memory"
    );
    return cpsr;
}

static void __attribute__((target("arm"), noinline)) clkctrl_irq_restore(uint32_t saved_cpsr)
{
    uint32_t cur;
    __asm volatile(
        "mrs %0, cpsr\n\t"
        "bic %0, %0, #0x80\n\t"
        "and %1, %1, #0x80\n\t"
        "orr %0, %0, %1\n\t"
        "msr cpsr_c, %0\n\t"
        : "=&r"(cur), "+r"(saved_cpsr)
        :
        : "memory"
    );
}

static void PLLEnable(bool enable)
{
    if (enable) {
        BF_SET(CLKCTRL_PLLCTRL0, POWER);
        uint32_t start = portBoardGetTime_us();
        while (HW_CLKCTRL_PLLCTRL1.B.LOCK == 0U) {
            if ((uint32_t)(portBoardGetTime_us() - start) >= CLKCTRL_PLL_LOCK_TIMEOUT_US) {
                break;
            }
        }
    } else {
        BF_CLR(CLKCTRL_PLLCTRL0, POWER);
    }
}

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
    if (g_slowdown_enable != 0 && g_slowdown_depth > 0U && want < min_cpu_frac_sd)
        want = min_cpu_frac_sd;
    /* Separate user clock policy from battery protection and VDDD. */
    uint32_t cap = g_slowdown_enable == 2 ? CPU_DIVIDE_PWRSAVE :
                   g_slowdown_enable == 1 ? 2U : 1U;
    if (want < cap) want = cap;
    return setCPUDivider_locked(want);
}

void setHCLKDivider(uint32_t div)
{
    if (div < CLKCTRL_HCLK_DIV_MIN || div > CLKCTRL_HCLK_DIV_MAX) {
        return;
    }

    uint32_t irq_state = clkctrl_irq_save();
    if (HW_CLKCTRL_HBUS.B.DIV != div) {
        uint32_t timeout = CLKCTRL_BUSY_TIMEOUT_ITERS;
        while (BF_RD(CLKCTRL_HBUS, BUSY) && (--timeout > 0U)) {
            ;
        }

        BF_SETV(CLKCTRL_HBUS, DIV, div);
        timeout = CLKCTRL_BUSY_TIMEOUT_ITERS;
        while (BF_RD(CLKCTRL_HBUS, BUSY) && (--timeout > 0U)) {
            ;
        }

        uint32_t clr_bits = HW_CLKCTRL_HBUS.B.DIV ^ div;
        if (clr_bits != 0U) {
            BF_CLRV(CLKCTRL_HBUS, DIV, clr_bits);
            timeout = CLKCTRL_BUSY_TIMEOUT_ITERS;
            while (BF_RD(CLKCTRL_HBUS, BUSY) && (--timeout > 0U)) {
                ;
            }
        }
    }
    clkctrl_irq_restore(irq_state);
}

void setSlowDownMinCpuFrac(uint8_t frac)
{
    if (frac > 14U || frac < 2U) {
        return;
    }
    uint32_t irq_state = clkctrl_irq_save();
    min_cpu_frac_sd = frac;
    clkctrl_irq_restore(irq_state);
}

bool clkctrl_is_slowdown_enabled(void)
{
    return (g_slowdown_enable != 0);
}

void enterSlowDown(void)
{
    uint32_t irq_state = clkctrl_irq_save();
    if (g_slowdown_enable != 0 && g_slowdown_depth != UINT32_MAX)
        g_slowdown_depth++;
    clkctrl_reapply_div_locked();
    clkctrl_irq_restore(irq_state);
}

void exitSlowDown(void)
{
    uint32_t irq_state = clkctrl_irq_save();
    if (g_slowdown_depth > 0U)
        g_slowdown_depth--;
    clkctrl_reapply_div_locked();
    clkctrl_irq_restore(irq_state);
}

void slowDownEnable(int mode)
{
    uint32_t irq_state = clkctrl_irq_save();
    g_slowdown_enable = mode;
    if (mode == 0) g_slowdown_depth = 0U;
    clkctrl_reapply_div_locked();
    clkctrl_irq_restore(irq_state);
}

void setCPUDivider(uint32_t div)
{
    if (div < CLKCTRL_CPU_DIV_MIN || div > CLKCTRL_CPU_DIV_MAX) {
        return;
    }
    uint32_t irq_state = clkctrl_irq_save();
    g_target_cpu_div = div;
    clkctrl_reapply_div_locked();
    clkctrl_irq_restore(irq_state);
}

static bool clkctrl_update_floor(volatile uint8_t *slot, uint32_t min_div)
{
    if (min_div < CLKCTRL_CPU_DIV_MIN) {
        min_div = CLKCTRL_CPU_DIV_MIN;
    } else if (min_div > 255U) {
        min_div = 255U;
    }
    uint32_t irq_state = clkctrl_irq_save();
    *slot = (uint8_t)min_div;
    bool ok = clkctrl_reapply_div_locked();
    clkctrl_irq_restore(irq_state);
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
    uint32_t irq_state = clkctrl_irq_save();
    g_brownout_div_floor = CLKCTRL_CPU_DIV_MIN;
    clkctrl_reapply_div_locked();
    clkctrl_irq_restore(irq_state);
}

uint32_t clkctrl_get_effective_floor(void)
{
    return clkctrl_min_div_locked();
}

bool setCPUFracDivider(uint32_t div)
{
    if (div < CLKCTRL_CPU_FRAC_MIN || div > CLKCTRL_CPU_FRAC_MAX) return false;
    uint32_t irq = clkctrl_irq_save();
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

    BF_SET(CLKCTRL_CLKSEQ, BYPASS_CPU);
    if (!cpu_ref_ready(BM_CLKCTRL_CPU_BUSY_REF_XTAL, CLKCTRL_BUSY_TIMEOUT_ITERS)) goto out;
    uint8_t prev = *cpu_frac_reg;
    *cpu_frac_reg = (uint8_t)(div & 0x3FU); /* byte write: updates ONLY CPUFRAC + clears CLKGATECPU */
    uint32_t polls = CLKCTRL_BUSY_TIMEOUT_ITERS;
    while (((*cpu_frac_reg ^ prev) & 0x40U) == 0U)
        if (--polls == 0U) goto out;  /* Stay on XTAL, never select an unverified PLL clock. */
    if ((*cpu_frac_reg & 0x3FU) != div) goto out;

    BF_CLR(CLKCTRL_CLKSEQ, BYPASS_CPU);
    ok = cpu_ref_ready(BM_CLKCTRL_CPU_BUSY_REF_CPU, CLKCTRL_BUSY_TIMEOUT_ITERS);
    if (!ok) BF_SET(CLKCTRL_CLKSEQ, BYPASS_CPU);
out:
    clkctrl_irq_restore(irq);
    return ok;
}

static void setCPU_HFreqDomain(bool enable)
{
    uint32_t irq_state = clkctrl_irq_save();
    uint32_t timeout = CLKCTRL_BUSY_TIMEOUT_ITERS;

    if (enable) {
        BF_CLR(CLKCTRL_CLKSEQ, BYPASS_CPU);
        while (BF_RD(CLKCTRL_CPU, BUSY_REF_CPU) && (--timeout > 0U)) {
            ;
        }
    } else {
        BF_SET(CLKCTRL_CLKSEQ, BYPASS_CPU);
        while (BF_RD(CLKCTRL_CPU, BUSY_REF_XTAL) && (--timeout > 0U)) {
            ;
        }
    }

    clkctrl_irq_restore(irq_state);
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
    uint32_t target_frac = (prof == PWR_PERF_HIGH) ? 20U : 30U;

    g_boot_div_floor = 2U;
    g_power_div_floor = (prof == PWR_PERF_LOW) ? 2U : 1U;
    g_brownout_div_floor = 1U;
    g_shutdown_div_floor = 1U;
    g_display_div_floor = 1U;
    g_target_cpu_div = CPU_DIVIDE_NORMAL;

    PLLEnable(true);

    *(volatile uint8_t *)(HW_CLKCTRL_FRAC_CLR_ADDR + 0U) = 0x80U;

    setCPUDivider(5U);
    setHCLKDivider(4U);

    setCPU_HFreqDomain(true);

    setHCLKDivider(2U);
    BF_CS1(CLKCTRL_HBUS, SLOW_DIV, BV_CLKCTRL_HBUS_SLOW_DIV__BY4);
    HW_CLKCTRL_HBUS_SET(BM_CLKCTRL_HBUS_CPU_INSTR_AS_ENABLE |
                        BM_CLKCTRL_HBUS_CPU_DATA_AS_ENABLE |
                        BM_CLKCTRL_HBUS_APBHDMA_AS_ENABLE |
                        BM_CLKCTRL_HBUS_APBXDMA_AS_ENABLE |
                        BM_CLKCTRL_HBUS_TRAFFIC_AS_ENABLE |
                        BM_CLKCTRL_HBUS_TRAFFIC_JAM_AS_ENABLE |
                        BM_CLKCTRL_HBUS_AUTO_SLOW_MODE);
    setCPUFracDivider(target_frac); /* HIGH: 432 MHz base, MID/LOW: 288 MHz base */

    /* Keep DIV_CPU >= 2 during boot (216 MHz on HIGH, 144 MHz on MID/LOW) until
     * LCD charge pump + FTL + System init complete and portPowerCompleteBoot() runs. */
    setCPUDivider(CPU_DIVIDE_NORMAL);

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
