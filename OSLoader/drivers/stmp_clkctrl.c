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

#define CLKCTRL_CPU_DIV_MIN           (1U)
#define CLKCTRL_CPU_DIV_MAX           (1023U)
#define CLKCTRL_HCLK_DIV_MIN          (1U)
#define CLKCTRL_HCLK_DIV_MAX          (31U)
#define CLKCTRL_CPU_FRAC_MIN          (18U)
#define CLKCTRL_CPU_FRAC_MAX          (35U)

int g_slowdown_enable = 0;
static uint8_t min_cpu_frac_sd = CPU_DIVIDE_IDLE_INTIAL;
static uint32_t g_slowdown_depth = 0;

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

static void setCPUDivider_locked(uint32_t div)
{
    if (div < CLKCTRL_CPU_DIV_MIN || div > CLKCTRL_CPU_DIV_MAX) {
        return;
    }
    if (HW_CLKCTRL_CPU.B.DIV_CPU == div) {
        return;
    }

    uint32_t timeout = CLKCTRL_BUSY_TIMEOUT_ITERS;
    while (BF_RD(CLKCTRL_CPU, BUSY_REF_CPU) && (--timeout > 0U)) {
        ;
    }

    /* Set new 1-bits first so DIV_CPU never drops to 0 or transiently overclocks */
    BF_SETV(CLKCTRL_CPU, DIV_CPU, div);
    timeout = CLKCTRL_BUSY_TIMEOUT_ITERS;
    while (BF_RD(CLKCTRL_CPU, BUSY_REF_CPU) && (--timeout > 0U)) {
        ;
    }

    uint32_t clr_bits = HW_CLKCTRL_CPU.B.DIV_CPU ^ div;
    if (clr_bits != 0U) {
        BF_CLRV(CLKCTRL_CPU, DIV_CPU, clr_bits);
        timeout = CLKCTRL_BUSY_TIMEOUT_ITERS;
        while (BF_RD(CLKCTRL_CPU, BUSY_REF_CPU) && (--timeout > 0U)) {
            ;
        }
    }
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
    if (g_slowdown_enable != 0) {
        if (g_slowdown_depth < UINT32_MAX) {
            g_slowdown_depth++;
        }
        if (g_slowdown_depth == 1U) {
            setCPUDivider_locked(min_cpu_frac_sd);
        }
    }
    clkctrl_irq_restore(irq_state);
}

void exitSlowDown(void)
{
    uint32_t irq_state = clkctrl_irq_save();
    if (g_slowdown_enable == 0) {
        g_slowdown_depth = 0U;
        clkctrl_irq_restore(irq_state);
        return;
    }

    if (g_slowdown_depth > 0U) {
        g_slowdown_depth--;
    }

    if (g_slowdown_depth == 0U) {
        if (g_slowdown_enable == 2) {
            setCPUDivider_locked(CPU_DIVIDE_PWRSAVE);
        } else {
            setCPUDivider_locked(CPU_DIVIDE_NORMAL);
        }
    }
    clkctrl_irq_restore(irq_state);
}

void slowDownEnable(int mode)
{
    uint32_t irq_state = clkctrl_irq_save();
    g_slowdown_enable = mode;
    if (g_slowdown_enable == 0) {
        g_slowdown_depth = 0U;
        setCPUDivider_locked(CPU_DIVIDE_NORMAL);
    } else if (g_slowdown_enable == 2) {
        if (g_slowdown_depth == 0U) {
            setCPUDivider_locked(CPU_DIVIDE_PWRSAVE);
        }
    } else {
        if (g_slowdown_depth == 0U) {
            setCPUDivider_locked(CPU_DIVIDE_NORMAL);
        }
    }
    clkctrl_irq_restore(irq_state);
}

void setCPUDivider(uint32_t div)
{
    if (div < CLKCTRL_CPU_DIV_MIN || div > CLKCTRL_CPU_DIV_MAX) {
        return;
    }
    uint32_t irq_state = clkctrl_irq_save();
    setCPUDivider_locked(div);
    clkctrl_irq_restore(irq_state);
}

void setCPUFracDivider(uint32_t div)
{
    if (div < CLKCTRL_CPU_FRAC_MIN || div > CLKCTRL_CPU_FRAC_MAX) {
        return;
    }

    uint32_t irq_state = clkctrl_irq_save();

    if ((HW_CLKCTRL_FRAC.B.CPUFRAC == div) && (HW_CLKCTRL_FRAC.B.CLKGATECPU == 0U)) {
        clkctrl_irq_restore(irq_state);
        return;
    }

    bool bypass = (BF_RD(CLKCTRL_CLKSEQ, BYPASS_CPU) != 0U);
    uint32_t prev_stable = HW_CLKCTRL_FRAC.B.CPU_STABLE;

    BF_SET(CLKCTRL_CLKSEQ, BYPASS_CPU);
    uint32_t timeout = CLKCTRL_BUSY_TIMEOUT_ITERS;
    while (BF_RD(CLKCTRL_CPU, BUSY_REF_XTAL) && (--timeout > 0U)) {
        ;
    }

    /* Update CPUFRAC in a single 32-bit write so it never passes through an invalid divider */
    uint32_t frac_reg = HW_CLKCTRL_FRAC_RD();
    frac_reg &= ~(BM_CLKCTRL_FRAC_CPUFRAC | BM_CLKCTRL_FRAC_CLKGATECPU);
    frac_reg |= BF_CLKCTRL_FRAC_CPUFRAC(div);
    HW_CLKCTRL_FRAC_WR(frac_reg);

    /* CPU_STABLE toggles once the fractional phase divider output stabilizes */
    timeout = CLKCTRL_BUSY_TIMEOUT_ITERS;
    while ((HW_CLKCTRL_FRAC.B.CPU_STABLE == prev_stable) && (--timeout > 0U)) {
        ;
    }

    if (!bypass) {
        BF_CLR(CLKCTRL_CLKSEQ, BYPASS_CPU);
        timeout = CLKCTRL_BUSY_TIMEOUT_ITERS;
        while (BF_RD(CLKCTRL_CPU, BUSY_REF_CPU) && (--timeout > 0U)) {
            ;
        }
    }

    clkctrl_irq_restore(irq_state);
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
    PLLEnable(true);

    BF_CLR(CLKCTRL_FRAC, CLKGATECPU);

    setCPUDivider(5);
    setHCLKDivider(4);

    setCPU_HFreqDomain(true);

    setHCLKDivider(2);
    setCPUFracDivider(20); /* 480 * 18 / 20 = 432 MHz CPU, 216 MHz HCLK */

    enableUSBClock(true);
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
