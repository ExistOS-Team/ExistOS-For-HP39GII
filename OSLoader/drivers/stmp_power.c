#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "FTL_up.h"
#include "board_up.h"
#include "regspower.h"
#include "regslradc.h"
#include "interrupt_up.h"
#include "hw_irq.h"
#include "regsrtc.h"

#include "../debug.h"

#ifndef CONFIG_ENABLE_USB_CHARGING
#define CONFIG_ENABLE_USB_CHARGING 0
#endif

#define POWER_DCFUNCV_MAX               (0x3FFU)
#define POWER_VDDD_TARGET_MV            (1475U) /* TRG=27: 800 + 27*25 mV (432 MHz / 216 MHz HCLK margin) */
#define POWER_VDDA_TARGET_MV            (1800U) /* TRG=12: 1500 + 12*25 mV */
#define POWER_VDDIO_TARGET_MV           (3300U) /* TRG=20: 2800 + 20*25 mV */

#define POWER_VDDD_TRG_VAL              ((POWER_VDDD_TARGET_MV - 800U) / 25U)
#define POWER_VDDA_TRG_VAL              ((POWER_VDDA_TARGET_MV - 1500U) / 25U)
#define POWER_VDDIO_TRG_VAL             ((POWER_VDDIO_TARGET_MV - 2800U) / 25U)

#if CONFIG_ENABLE_USB_CHARGING
#define POWER_CHARGE_CURRENT_SAFE       (0x08U) /* 100 mA conservative charge current */
#define POWER_CHARGE_STOP_ILIMIT_SAFE   (0x02U) /* 20 mA hardware termination cutoff */
#define POWER_CHARGE_BATT_MIN_MV        (600U)  /* Refuse charging if battery absent/shorted */
#define POWER_CHARGE_BATT_MAX_MV        (1450U) /* Refuse charging if battery full/alkaline */
#endif

#define POWER_CTRL_ALL_ENIRQ_MASK       (BM_POWER_CTRL_ENIRQ_VDD5V_GT_VDDIO | \
                                         BM_POWER_CTRL_ENIRQ_VBUS_VALID | \
                                         BM_POWER_CTRL_ENIRQ_VDDD_BO | \
                                         BM_POWER_CTRL_ENIRQ_VDDA_BO | \
                                         BM_POWER_CTRL_ENIRQ_VDDIO_BO | \
                                         BM_POWER_CTRL_ENIRQBATT_BO | \
                                         BM_POWER_CTRL_ENIRQ_DC_OK | \
                                         BM_POWER_CTRL_ENIRQ_LINREG_OK | \
                                         BM_POWER_CTRL_ENIRQ_PSWITCH)

#define POWER_CTRL_ALL_IRQ_MASK         (BM_POWER_CTRL_VDD5V_GT_VDDIO_IRQ | \
                                         BM_POWER_CTRL_VBUSVALID_IRQ | \
                                         BM_POWER_CTRL_VDDD_BO_IRQ | \
                                         BM_POWER_CTRL_VDDA_BO_IRQ | \
                                         BM_POWER_CTRL_VDDIO_BO_IRQ | \
                                         BM_POWER_CTRL_BATT_BO_IRQ | \
                                         BM_POWER_CTRL_DC_OK_IRQ | \
                                         BM_POWER_CTRL_LINREG_OK_IRQ | \
                                         BM_POWER_CTRL_PSWITCH_IRQ)

bool g_chargeEnable = false;

/* ISR-safe power event counters (never call INFO/printf from ISR context) */
static volatile uint32_t g_pwr_vdd5v_irq_cnt = 0;
static volatile uint32_t g_pwr_vdd5v_droop_irq_cnt = 0;
static volatile uint32_t g_pwr_vdda_bo_irq_cnt = 0;
static volatile uint32_t g_pwr_vddd_bo_irq_cnt = 0;
static volatile uint32_t g_pwr_vddio_bo_irq_cnt = 0;
static volatile uint32_t g_pwr_batt_bo_irq_cnt = 0;
static volatile uint32_t g_pwr_misc_irq_cnt = 0;

static uint32_t __attribute__((target("arm"), noinline)) power_read_cpsr(void)
{
    uint32_t cpsr;
    __asm volatile("mrs %0, cpsr" : "=r"(cpsr));
    return cpsr;
}

static void __attribute__((target("arm"), noinline)) power_disable_irqs(void)
{
    uint32_t cpsr;
    __asm volatile(
        "mrs %0, cpsr\n\t"
        "orr %0, %0, #0xC0\n\t"
        "msr cpsr_c, %0\n\t"
        : "=&r"(cpsr)
        :
        : "memory"
    );
}

static void power_safe_ftl_sync(void)
{
    uint32_t cpsr = power_read_cpsr();
    uint32_t mode = cpsr & 0x1FU;
    bool irq_enabled = ((cpsr & 0x80U) == 0U);

    if ((mode == 0x1FU || mode == 0x10U) &&
        irq_enabled &&
        (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) &&
        (xTaskGetCurrentTaskHandle() != NULL) &&
        FTL_inited()) {
        const char *name = pcTaskGetName(NULL);
        if (name != NULL &&
            strcmp(name, "FTL Svc") != 0 &&
            strcmp(name, "MTD Svc") != 0) {
            (void)FTL_Sync();
        }
    }
}

static uint32_t power_calc_dcfuncv(uint32_t v_num1_mv, uint32_t v_num2_mv,
                                   uint32_t v_den_hi_mv, uint32_t v_den_lo_mv)
{
    if (v_den_hi_mv <= v_den_lo_mv) {
        return POWER_DCFUNCV_MAX;
    }

    /*
     * STMP3770 RM HW_POWER_DCFUNCV formula:
     *   val = (V1 * V2) / ((Vhi - Vlo) * 6.25 mV)
     * Using integer millivolts (6.25 mV = 25/4 mV):
     *   val = (4 * V1_mV * V2_mV) / ((Vhi_mV - Vlo_mV) * 25)
     * Strictly clamped to the 10-bit hardware field [0, 0x3FF].
     */
    uint32_t num = 4U * v_num1_mv * v_num2_mv;
    uint32_t den = (v_den_hi_mv - v_den_lo_mv) * 25U;
    uint32_t val = num / den;

    if (val > POWER_DCFUNCV_MAX) {
        val = POWER_DCFUNCV_MAX;
    }
    return val;
}

static void power_align_5v_polarities(void)
{
    if (HW_POWER_STS.B.VDD5V_GT_VDDIO != 0U) {
        HW_POWER_CTRL_CLR(BM_POWER_CTRL_POLARITY_VDD5V_GT_VDDIO);
    } else {
        HW_POWER_CTRL_SET(BM_POWER_CTRL_POLARITY_VDD5V_GT_VDDIO);
    }

    if (HW_POWER_STS.B.VBUSVALID != 0U) {
        HW_POWER_CTRL_CLR(BM_POWER_CTRL_POLARITY_VBUSVALID);
    } else {
        HW_POWER_CTRL_SET(BM_POWER_CTRL_POLARITY_VBUSVALID);
    }
}

static void power_ack_5v_irqs(uint32_t ctrl)
{
    uint32_t clr_mask = 0;

    if ((ctrl & BM_POWER_CTRL_VDD5V_GT_VDDIO_IRQ) != 0U) {
        if (HW_POWER_STS.B.VDD5V_GT_VDDIO != 0U) {
            HW_POWER_CTRL_CLR(BM_POWER_CTRL_POLARITY_VDD5V_GT_VDDIO);
        } else {
            HW_POWER_CTRL_SET(BM_POWER_CTRL_POLARITY_VDD5V_GT_VDDIO);
            /* 5V disconnected: ensure charger is immediately powered down */
            HW_POWER_CHARGE_SET(BM_POWER_CHARGE_PWD_BATTCHRG);
            g_chargeEnable = false;
        }
        clr_mask |= BM_POWER_CTRL_VDD5V_GT_VDDIO_IRQ;
    }

    if ((ctrl & BM_POWER_CTRL_VBUSVALID_IRQ) != 0U) {
        if (HW_POWER_STS.B.VBUSVALID != 0U) {
            HW_POWER_CTRL_CLR(BM_POWER_CTRL_POLARITY_VBUSVALID);
        } else {
            HW_POWER_CTRL_SET(BM_POWER_CTRL_POLARITY_VBUSVALID);
            HW_POWER_CHARGE_SET(BM_POWER_CHARGE_PWD_BATTCHRG);
            g_chargeEnable = false;
        }
        clr_mask |= BM_POWER_CTRL_VBUSVALID_IRQ;
    }

    if (clr_mask != 0U) {
        HW_POWER_CTRL_CLR(clr_mask);
    }
}

void portChargeEnable(bool enable)
{
#if CONFIG_ENABLE_USB_CHARGING
    bool has_5v = (HW_POWER_STS.B.VDD5V_GT_VDDIO != 0U) &&
                  (HW_POWER_STS.B.VDD5V_FAULT == 0U);

    if (enable) {
        if (!has_5v) {
            /* Never enable charger or disturb battery rails without valid 5V */
            HW_POWER_CHARGE_SET(BM_POWER_CHARGE_PWD_BATTCHRG);
            g_chargeEnable = false;
            return;
        }

        uint32_t batt_mv = portGetBatterVoltage_mv();
        if (batt_mv < POWER_CHARGE_BATT_MIN_MV || batt_mv >= POWER_CHARGE_BATT_MAX_MV) {
            HW_POWER_CHARGE_SET(BM_POWER_CHARGE_PWD_BATTCHRG);
            g_chargeEnable = false;
            return;
        }

        /* Configure hardware fault detection, safe current, and non-zero cutoff before enabling */
        HW_POWER_CHARGE_SET(BM_POWER_CHARGE_USE_EXTERN_R |
                            BM_POWER_CHARGE_ENABLE_FAULT_DETECT);
        HW_POWER_CHARGE_CLR(BM_POWER_CHARGE_CHRG_STS_OFF);
        BF_CS2(POWER_CHARGE,
               BATTCHRG_I, POWER_CHARGE_CURRENT_SAFE,
               STOP_ILIMIT, POWER_CHARGE_STOP_ILIMIT_SAFE);

        HW_POWER_VDDDCTRL.B.ENABLE_LINREG = 1;
        HW_POWER_VDDACTRL.B.ENABLE_LINREG = 1;
        HW_POWER_VDDDCTRL.B.DISABLE_FET = 0;
        HW_POWER_5VCTRL.B.ENABLE_DCDC = 1;
        HW_POWER_CHARGE_CLR(BM_POWER_CHARGE_PWD_BATTCHRG);
        g_chargeEnable = true;
    } else {
        HW_POWER_CHARGE_SET(BM_POWER_CHARGE_PWD_BATTCHRG);
        g_chargeEnable = false;

        /* Only switch back to 5V linear regulators if 5V is actually present */
        if (HW_POWER_STS.B.VDD5V_GT_VDDIO != 0U) {
            HW_POWER_VDDDCTRL.B.ENABLE_LINREG = 1;
            HW_POWER_VDDACTRL.B.ENABLE_LINREG = 1;
            HW_POWER_VDDDCTRL.B.DISABLE_FET = 1;
            HW_POWER_5VCTRL.B.ENABLE_DCDC = 0;
        }
    }
#else
    (void)enable;
    g_chargeEnable = false;
    HW_POWER_CHARGE_SET(BM_POWER_CHARGE_PWD_BATTCHRG);
#endif
}

uint32_t portGetChargeStatus(void)
{
#if CONFIG_ENABLE_USB_CHARGING
    if (g_chargeEnable &&
        (HW_POWER_STS.B.VDD5V_GT_VDDIO != 0U) &&
        (HW_POWER_CHARGE.B.PWD_BATTCHRG == 0U) &&
        (HW_POWER_STS.B.CHRGSTS != 0U)) {
        return 1U;
    }
    return 0U;
#else
    return 0U;
#endif
}

void portPowerIRQ(uint32_t nirq)
{
    uint32_t ctrl = HW_POWER_CTRL_RD();

    switch (nirq) {
    case HW_IRQ_VDD5V:
        g_pwr_vdd5v_irq_cnt++;
        power_ack_5v_irqs(ctrl);
        if ((ctrl & BM_POWER_CTRL_DC_OK_IRQ) != 0U) {
            HW_POWER_CTRL_CLR(BM_POWER_CTRL_DC_OK_IRQ);
            if ((HW_POWER_CTRL_RD() & BM_POWER_CTRL_DC_OK_IRQ) != 0U) {
                HW_POWER_CTRL_CLR(BM_POWER_CTRL_ENIRQ_DC_OK);
            }
        }
        if ((ctrl & BM_POWER_CTRL_LINREG_OK_IRQ) != 0U) {
            if (HW_POWER_STS.B.LINREG_OK != 0U) {
                HW_POWER_CTRL_CLR(BM_POWER_CTRL_POLARITY_LINREG_OK);
            } else {
                HW_POWER_CTRL_SET(BM_POWER_CTRL_POLARITY_LINREG_OK);
            }
            HW_POWER_CTRL_CLR(BM_POWER_CTRL_LINREG_OK_IRQ);
        }
        if ((ctrl & BM_POWER_CTRL_PSWITCH_IRQ) != 0U) {
            if (HW_POWER_STS.B.PSWITCH != 0U) {
                HW_POWER_CTRL_CLR(BM_POWER_CTRL_POLARITY_PSWITCH);
            } else {
                HW_POWER_CTRL_SET(BM_POWER_CTRL_POLARITY_PSWITCH);
            }
            HW_POWER_CTRL_CLR(BM_POWER_CTRL_PSWITCH_IRQ);
        }
        break;

    case HW_IRQ_VDD5V_DROOP:
        g_pwr_vdd5v_droop_irq_cnt++;
        HW_POWER_CHARGE_SET(BM_POWER_CHARGE_PWD_BATTCHRG);
        g_chargeEnable = false;
        power_ack_5v_irqs(ctrl);
        break;

    case HW_IRQ_VDD18_BRNOUT:
        g_pwr_vdda_bo_irq_cnt++;
        HW_POWER_CTRL_CLR(BM_POWER_CTRL_VDDA_BO_IRQ);
        if (HW_POWER_STS.B.VDDA_BO != 0U) {
            HW_POWER_CTRL_CLR(BM_POWER_CTRL_ENIRQ_VDDA_BO);
        }
        break;

    case HW_IRQ_VDDD_BRNOUT:
        g_pwr_vddd_bo_irq_cnt++;
        HW_POWER_CTRL_CLR(BM_POWER_CTRL_VDDD_BO_IRQ);
        if (HW_POWER_STS.B.VDDD_BO != 0U) {
            HW_POWER_CTRL_CLR(BM_POWER_CTRL_ENIRQ_VDDD_BO);
        }
        break;

    case HW_IRQ_VDDIO_BRNOUT:
        g_pwr_vddio_bo_irq_cnt++;
        HW_POWER_CTRL_CLR(BM_POWER_CTRL_VDDIO_BO_IRQ);
        if (HW_POWER_STS.B.VDDIO_BO != 0U) {
            HW_POWER_CTRL_CLR(BM_POWER_CTRL_ENIRQ_VDDIO_BO);
        }
        break;

    case HW_IRQ_BATT_BRNOUT:
        g_pwr_batt_bo_irq_cnt++;
        HW_POWER_CTRL_CLR(BM_POWER_CTRL_BATT_BO_IRQ);
        if (HW_POWER_STS.B.BATT_BO != 0U) {
            HW_POWER_CTRL_CLR(BM_POWER_CTRL_ENIRQBATT_BO);
        }
        break;

    case 63: {
        uint32_t clr_mask = 0;

        g_pwr_misc_irq_cnt++;
        power_ack_5v_irqs(ctrl);

        if ((ctrl & BM_POWER_CTRL_DC_OK_IRQ) != 0U) {
            clr_mask |= BM_POWER_CTRL_DC_OK_IRQ;
        }
        if ((ctrl & BM_POWER_CTRL_LINREG_OK_IRQ) != 0U) {
            if (HW_POWER_STS.B.LINREG_OK != 0U) {
                HW_POWER_CTRL_CLR(BM_POWER_CTRL_POLARITY_LINREG_OK);
            } else {
                HW_POWER_CTRL_SET(BM_POWER_CTRL_POLARITY_LINREG_OK);
            }
            clr_mask |= BM_POWER_CTRL_LINREG_OK_IRQ;
        }
        if ((ctrl & BM_POWER_CTRL_PSWITCH_IRQ) != 0U) {
            if (HW_POWER_STS.B.PSWITCH != 0U) {
                HW_POWER_CTRL_CLR(BM_POWER_CTRL_POLARITY_PSWITCH);
            } else {
                HW_POWER_CTRL_SET(BM_POWER_CTRL_POLARITY_PSWITCH);
            }
            clr_mask |= BM_POWER_CTRL_PSWITCH_IRQ;
        }
        if ((ctrl & BM_POWER_CTRL_VDDA_BO_IRQ) != 0U) {
            clr_mask |= BM_POWER_CTRL_VDDA_BO_IRQ;
            if (HW_POWER_STS.B.VDDA_BO != 0U) {
                clr_mask |= BM_POWER_CTRL_ENIRQ_VDDA_BO;
            }
        }
        if ((ctrl & BM_POWER_CTRL_VDDD_BO_IRQ) != 0U) {
            clr_mask |= BM_POWER_CTRL_VDDD_BO_IRQ;
            if (HW_POWER_STS.B.VDDD_BO != 0U) {
                clr_mask |= BM_POWER_CTRL_ENIRQ_VDDD_BO;
            }
        }
        if ((ctrl & BM_POWER_CTRL_VDDIO_BO_IRQ) != 0U) {
            clr_mask |= BM_POWER_CTRL_VDDIO_BO_IRQ;
            if (HW_POWER_STS.B.VDDIO_BO != 0U) {
                clr_mask |= BM_POWER_CTRL_ENIRQ_VDDIO_BO;
            }
        }
        if ((ctrl & BM_POWER_CTRL_BATT_BO_IRQ) != 0U) {
            clr_mask |= BM_POWER_CTRL_BATT_BO_IRQ;
            if (HW_POWER_STS.B.BATT_BO != 0U) {
                clr_mask |= BM_POWER_CTRL_ENIRQBATT_BO;
            }
        }

        if (clr_mask != 0U) {
            HW_POWER_CTRL_CLR(clr_mask);
        }
        break;
    }

    default:
        break;
    }
}

void portBoardPowerOff(void)
{
    /* Always power down the battery charger before cutting power */
    HW_POWER_CHARGE_SET(BM_POWER_CHARGE_PWD_BATTCHRG);
    g_chargeEnable = false;

    /* Flush FTL journal only when safely in task context with IRQs enabled */
    power_safe_ftl_sync();

    power_disable_irqs();

    /*
     * Single atomic 32-bit write with UNLOCK=0x3E77 and PWD=1.
     * PWD_OFF MUST remain 0 (setting PWD_OFF=1 disables power-down!).
     */
    HW_POWER_RESET_WR(BF_POWER_RESET_UNLOCK(BV_POWER_RESET_UNLOCK__KEY) | BM_POWER_RESET_PWD);

    for (;;) {
        __asm volatile("nop");
    }
}

void portPowerInit(void)
{
    INFO("PWR Init.\n");

    BF_CLR(POWER_CTRL, CLKGATE);

    /* Keep all power IRQs masked until rails are configured and settled */
    HW_POWER_CTRL_CLR(POWER_CTRL_ALL_ENIRQ_MASK);

    /* Sample battery voltage once via LRADC (already initialized) */
    (void)portLRADCConvCh(7, 1);
    (void)portGetBatterVoltage_mv();

    portDelayus(100);

    BF_WR(POWER_DCLIMITS, POSLIMIT_BOOST, 0xF);
    BF_WR(POWER_DCLIMITS, POSLIMIT_BUCK, 0xF);
    BF_WR(POWER_DCLIMITS, NEGLIMIT, 0x6F);

    /* Compute DCFUNCV operating points in integer millivolts, clamped strictly to [0, 0x3FF] */
    uint32_t dcfuncv_vddd = power_calc_dcfuncv(
        POWER_VDDD_TARGET_MV, POWER_VDDA_TARGET_MV,
        POWER_VDDA_TARGET_MV, POWER_VDDD_TARGET_MV);
    uint32_t dcfuncv_vddio = power_calc_dcfuncv(
        POWER_VDDIO_TARGET_MV, POWER_VDDA_TARGET_MV,
        POWER_VDDIO_TARGET_MV, POWER_VDDD_TARGET_MV);

    HW_POWER_DCFUNCV_WR(BF_POWER_DCFUNCV_VDDD(dcfuncv_vddd) |
                        BF_POWER_DCFUNCV_VDDIO(dcfuncv_vddio));
    INFO("VDDD VAL:0x%03x, VDDIO VAL:0x%03x\n",
         HW_POWER_DCFUNCV.B.VDDD, HW_POWER_DCFUNCV.B.VDDIO);

    HW_POWER_5VCTRL.B.EN_BATT_PULLDN = 1;
    HW_POWER_5VCTRL.B.DCDC_XFER = 1;
    HW_POWER_5VCTRL.B.ENABLE_ILIMIT = 0;
    HW_POWER_LOOPCTRL.B.EN_RCSCALE = 2;
    HW_POWER_LOOPCTRL.B.DC_C = 0;

    HW_POWER_5VCTRL.B.OTG_PWRUP_CMPS = 1;
    HW_POWER_5VCTRL.B.VBUSVALID_5VDETECT = 1;
    HW_POWER_5VCTRL.B.ILIMIT_EQ_ZERO = 0;
    HW_POWER_5VCTRL.B.PWDN_5VBRNOUT = 0;

    if (HW_POWER_STS.B.VDD5V_GT_VDDIO != 0U) {
        HW_POWER_5VCTRL.B.ENABLE_DCDC = 0;
    }

    portDelayus(100);

    HW_POWER_BATTMONITOR.B.BRWNOUT_LVL = 0; /* 0.79 V */
    HW_POWER_BATTMONITOR.B.BRWNOUT_PWD = 0;
    HW_POWER_BATTMONITOR.B.EN_BATADJ = 1;
    /* Keep PWDN_BATTBRNOUT=1 so USB-only (no battery) recovery boot stays alive */
    HW_POWER_BATTMONITOR.B.PWDN_BATTBRNOUT = 1;

    /* Charger starts powered down in all configurations */
    g_chargeEnable = false;
#if CONFIG_ENABLE_USB_CHARGING
    HW_POWER_CHARGE_SET(BM_POWER_CHARGE_PWD_BATTCHRG |
                        BM_POWER_CHARGE_USE_EXTERN_R |
                        BM_POWER_CHARGE_ENABLE_FAULT_DETECT);
    HW_POWER_CHARGE_CLR(BM_POWER_CHARGE_CHRG_STS_OFF);
    BF_CS2(POWER_CHARGE,
           BATTCHRG_I, POWER_CHARGE_CURRENT_SAFE,
           STOP_ILIMIT, POWER_CHARGE_STOP_ILIMIT_SAFE);
#else
    HW_POWER_CHARGE_CLR(BM_POWER_CHARGE_BATTCHRG_I |
                        BM_POWER_CHARGE_STOP_ILIMIT |
                        BM_POWER_CHARGE_CHRG_STS_OFF);
    HW_POWER_CHARGE_SET(BM_POWER_CHARGE_PWD_BATTCHRG |
                        BM_POWER_CHARGE_USE_EXTERN_R);
#endif

    portDelayus(600);

    HW_POWER_VDDDCTRL.B.ENABLE_LINREG = 1;
    HW_POWER_VDDACTRL.B.ENABLE_LINREG = 1;
    HW_POWER_VDDDCTRL.B.LINREG_OFFSET = 0;
    HW_POWER_VDDDCTRL.B.ALKALINE_CHARGE = 0;

    /*
     * On 5V USB power, disable VDDD DC-DC FET so 5V linear regulators supply rails
     * cleanly (including USB-only no-battery sbloader recovery).
     * On battery power without 5V, keep DC-DC FET enabled for efficient VDDD supply.
     */
    if (HW_POWER_STS.B.VDD5V_GT_VDDIO != 0U) {
        HW_POWER_VDDDCTRL.B.DISABLE_FET = 1;
    } else {
        HW_POWER_VDDDCTRL.B.DISABLE_FET = 0;
    }

    BF_WR(POWER_VDDDCTRL, TRG, POWER_VDDD_TRG_VAL);
    portDelayus(200);
    BF_WR(POWER_VDDACTRL, TRG, POWER_VDDA_TRG_VAL);
    portDelayus(200);
    BF_WR(POWER_VDDIOCTRL, TRG, POWER_VDDIO_TRG_VAL);
    portDelayus(200);

    INFO("VDDIO LDO VAL:0x%03x\n", HW_POWER_VDDIOCTRL.B.TRG);
    INFO("VDDD LDO VAL:0x%03x\n", HW_POWER_VDDDCTRL.B.TRG);
    INFO("VDDA LDO VAL:0x%03x\n", HW_POWER_VDDACTRL.B.TRG);

    /* Clear all stale IRQ flags and align 5V polarities to detect state changes only */
    HW_POWER_CTRL_CLR(POWER_CTRL_ALL_IRQ_MASK);
    power_align_5v_polarities();
    HW_POWER_CTRL_CLR(BM_POWER_CTRL_VDD5V_GT_VDDIO_IRQ |
                      BM_POWER_CTRL_VBUSVALID_IRQ);

    /* Arm 5V change IRQs and only currently-healthy rail brownout IRQs */
    uint32_t enirq_mask = BM_POWER_CTRL_ENIRQ_VDD5V_GT_VDDIO |
                          BM_POWER_CTRL_ENIRQ_VBUS_VALID;
    if (HW_POWER_STS.B.VDDD_BO == 0U) {
        enirq_mask |= BM_POWER_CTRL_ENIRQ_VDDD_BO;
    }
    if (HW_POWER_STS.B.VDDA_BO == 0U) {
        enirq_mask |= BM_POWER_CTRL_ENIRQ_VDDA_BO;
    }
    if (HW_POWER_STS.B.VDDIO_BO == 0U) {
        enirq_mask |= BM_POWER_CTRL_ENIRQ_VDDIO_BO;
    }
    HW_POWER_CTRL_SET(enirq_mask);

    /* Enable valid STMP3770 ICOLL power vectors (0..63; do NOT touch >=64 which overlaps VBASE) */
    portEnableIRQ(HW_IRQ_VDD5V, true);
    portEnableIRQ(HW_IRQ_VDD18_BRNOUT, true);
    portEnableIRQ(HW_IRQ_VDDD_BRNOUT, true);
    portEnableIRQ(HW_IRQ_VDDIO_BRNOUT, true);
    portEnableIRQ(HW_IRQ_BATT_BRNOUT, true);
    portEnableIRQ(63, true);
}
