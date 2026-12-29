#include "FreeRTOS.h"
#include "task.h"

#include "SystemConfig.h"
#include "board_up.h"
#include "display_up.h"
#include "keyboard_up.h"
#include "clkctrl_up.h"
#include "regsclkctrl.h"
#include "regspower.h"
#include "regsdigctl.h"
#include "regslradc.h"
#include "interrupt_up.h"
#include "hw_irq.h"
#include "regsrtc.h"
#include "rtc_up.h"
#include "llapi_code.h"
#include "services.h"
#include "mmu.h"

#include "../debug.h"

#ifndef CONFIG_ENABLE_USB_CHARGING
#define CONFIG_ENABLE_USB_CHARGING 0
#endif

#define POWER_DCFUNCV_MAX               (0x3FFU)
#define POWER_VDDD_LOW_MV               (1300U) /* TRG=20: 800 + 20*25 mV (144 MHz conservative tier) */
#define POWER_VDDD_MID_MV               (1375U) /* TRG=23: 800 + 23*25 mV (288 MHz balanced tier) */
#define POWER_VDDD_HIGH_MV              (1475U) /* TRG=27: 800 + 27*25 mV (432 MHz full-speed tier) */
#define POWER_VDDD_BO_OFFSET            (4U)    /* 4 * 25 mV = 100 mV early-warning brownout offset */
#define POWER_VDDA_TARGET_MV            (1800U) /* TRG=12: 1500 + 12*25 mV */
#define POWER_VDDIO_TARGET_MV           (3300U) /* TRG=20: 2800 + 20*25 mV */

#define POWER_VDDA_TRG_VAL              ((POWER_VDDA_TARGET_MV - 1500U) / 25U)
#define POWER_VDDIO_TRG_VAL             ((POWER_VDDIO_TARGET_MV - 2800U) / 25U)

/* Battery voltage thresholds (mV, loaded/unloaded with hysteresis) */
#define POWER_BATT_PRESENT_MIN_MV       (400U)  /* <400 mV indicates USB-only / no battery */
#define POWER_BATT_BOOT_CUTOFF_MV       (860U)  /* Cold-boot dead-battery clean power-off threshold */
#define POWER_BATT_CRITICAL_MV          (900U)  /* Critical low-battery shutdown threshold */
#define POWER_BATT_BO_SHUTDOWN_MV       (1000U) /* Repeated brownout + <1.00 V -> safe power-off */
#define POWER_BATT_INIT_HIGH_MV         (1220U)
#define POWER_BATT_INIT_MID_MV          (1080U)
#define POWER_BATT_DOWN_MID_MV          (1180U)
#define POWER_BATT_DOWN_LOW_MV          (1050U)
#define POWER_BATT_UP_MID_MV            (1130U)
#define POWER_BATT_UP_HIGH_MV           (1260U)
#define POWER_BO_COOLDOWN_TICKS         (50U)   /* 50 * 100 ms = 5 s cooldown before lifting throttle */
#define POWER_BATT_HIGH_ESR_SAG_MV      (64U)   /* Loaded sag vs boot OCV identifying weak/1-cell packs */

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
static volatile uint32_t g_pwr_vdd5v_irq_cnt __attribute__((section(".cached_bss.g_pwr_vdd5v_irq_cnt"))) = 0;
static volatile uint32_t g_pwr_vdd5v_droop_irq_cnt __attribute__((section(".cached_bss.g_pwr_vdd5v_droop_irq_cnt"))) = 0;
static volatile uint32_t g_pwr_vdda_bo_irq_cnt __attribute__((section(".cached_bss.g_pwr_vdda_bo_irq_cnt"))) = 0;
static volatile uint32_t g_pwr_vddd_bo_irq_cnt __attribute__((section(".cached_bss.g_pwr_vddd_bo_irq_cnt"))) = 0;
static volatile uint32_t g_pwr_vddio_bo_irq_cnt __attribute__((section(".cached_bss.g_pwr_vddio_bo_irq_cnt"))) = 0;
static volatile uint32_t g_pwr_batt_bo_irq_cnt __attribute__((section(".cached_bss.g_pwr_batt_bo_irq_cnt"))) = 0;
static volatile uint32_t g_pwr_misc_irq_cnt __attribute__((section(".cached_bss.g_pwr_misc_irq_cnt"))) = 0;

/* Adaptive DVFS and brownout recovery state */
static PowerPerfLevel_t g_pwr_profile = PWR_PERF_MID;
static uint32_t g_pwr_vddd_target_mv = POWER_VDDD_MID_MV;
static volatile uint32_t g_pwr_bo_seq = 0U;
static uint32_t g_pwr_bo_seen_seq = 0U;
static volatile uint8_t g_pwr_5v_change_pending = 0U;
static uint8_t g_pwr_bo_cooldown_100ms = 0U;
static uint8_t g_pwr_bo_recent_events = 0U;
static uint8_t g_pwr_bo_locked_on_batt = 0U;
static uint8_t g_pwr_crit_bo_streak = 0U;
static volatile uint8_t g_pwr_shutting_down = 0U;
static uint16_t g_pwr_boot_ocv_mv __attribute__((section(".rtc_boot_bss")));
static volatile uint8_t g_pwr_boot_high_esr __attribute__((section(".rtc_boot_bss")));
static uint8_t g_pwr_using_5v_rail __attribute__((section(".rtc_boot_bss")));

static uint32_t __attribute__((target("arm"), noinline)) power_irq_save(void)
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

static void __attribute__((target("arm"), noinline)) power_irq_restore(uint32_t saved_cpsr)
{
    uint32_t cur;
    __asm volatile(
        "mrs %0, cpsr\n\t"
        "bic %0, %0, #0xC0\n\t"
        "and %1, %1, #0xC0\n\t"
        "orr %0, %0, %1\n\t"
        "msr cpsr_c, %0\n\t"
        : "=&r"(cur), "+r"(saved_cpsr)
        :
        : "memory"
    );
}

static uint32_t __attribute__((target("arm"), noinline)) power_disable_irqs(void)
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

static bool power_has_valid_5v(void)
{
    return (HW_POWER_STS.B.VDD5V_GT_VDDIO != 0U) &&
           (HW_POWER_STS.B.VDD5V_FAULT == 0U);
}

static bool __attribute__((noinline)) power_on_5v_supply(uint32_t batt_mv)
{
    return power_has_valid_5v() &&
           (batt_mv < POWER_BATT_PRESENT_MIN_MV || HW_POWER_STS.B.LINREG_OK != 0U);
}

bool portPowerOn5VSupply(void)
{
    return power_on_5v_supply(portGetBatterVoltage_mv());
}

/* A transient brownout still disqualifies fast panel timing after
 * the live bit clears. The first IRQ can leave DIV_CPU at 2. */
bool portPowerFastBootOK(void)
{
    return g_pwr_profile == PWR_PERF_HIGH && !g_pwr_bo_seq &&
           !g_pwr_boot_high_esr && !g_pwr_5v_change_pending && !power_has_valid_5v();
}

bool portPowerHas5V(void)
{
    return power_has_valid_5v();
}

bool portPowerIsShuttingDown(void)
{
    return g_pwr_shutting_down != 0U;
}

bool portPowerNeedsDisplayThrottle(void)
{
    if (portPowerOn5VSupply()) {
        return false;
    }
    if (g_pwr_profile != PWR_PERF_HIGH || g_pwr_boot_high_esr != 0U ||
        g_pwr_bo_locked_on_batt != 0U || g_pwr_bo_seq != g_pwr_bo_seen_seq ||
        g_pwr_shutting_down != 0U) {
        return true;
    }
    uint32_t mv = portGetBatterVoltage_mv();
    return (mv >= POWER_BATT_PRESENT_MIN_MV && mv < POWER_BATT_UP_HIGH_MV);
}

bool portPowerCanOverlapBoot(void)
{
    return portPowerFastUnlockOK();
}

bool portPowerFastUnlockOK(void)
{
    const uint32_t bo_mask = BM_POWER_STS_BATT_BO | BM_POWER_STS_VDDD_BO |
                             BM_POWER_STS_VDDA_BO | BM_POWER_STS_VDDIO_BO;
    if (g_pwr_bo_seq || g_pwr_boot_high_esr || g_pwr_5v_change_pending ||
        (HW_POWER_STS_RD() & bo_mask)) {
        return false;
    }
    if (power_has_valid_5v()) {
        return HW_POWER_STS.B.LINREG_OK != 0U;
    }
    return g_pwr_profile == PWR_PERF_HIGH && portGetBatterVoltage_mv() >= 1300U;
}

void portPowerNoteBootLoad(uint32_t loaded_mv)
{
    if (power_on_5v_supply(loaded_mv) || loaded_mv < POWER_BATT_PRESENT_MIN_MV) {
        return;
    }
    if (g_pwr_boot_ocv_mv >= POWER_BATT_PRESENT_MIN_MV && g_pwr_boot_ocv_mv > loaded_mv &&
        ((uint32_t)g_pwr_boot_ocv_mv - loaded_mv) >= POWER_BATT_HIGH_ESR_SAG_MV) {
        g_pwr_boot_high_esr = 1U;
    }
}

static uint32_t power_profile_vddd_mv(PowerPerfLevel_t prof)
{
    if (prof == PWR_PERF_HIGH) {
        return POWER_VDDD_HIGH_MV;
    }
    if (prof == PWR_PERF_MID) {
        return POWER_VDDD_MID_MV;
    }
    return POWER_VDDD_LOW_MV;
}

static uint32_t power_profile_cpufrac(PowerPerfLevel_t prof)
{
    return (prof == PWR_PERF_HIGH) ? 20U : 30U;
}

static uint32_t power_profile_div_floor(PowerPerfLevel_t prof)
{
    return (prof == PWR_PERF_LOW) ? 2U : 1U;
}

static uint32_t power_vddd_mv_to_trg(uint32_t mv)
{
    if (mv <= 800U) {
        return 0U;
    }
    uint32_t trg = (mv - 800U) / 25U;
    if (trg > 31U) {
        trg = 31U;
    }
    return trg;
}

static void power_set_vddd_and_dcfuncv(uint32_t target_mv)
{
    uint32_t dst_trg = power_vddd_mv_to_trg(target_mv);
    uint32_t cur_trg = HW_POWER_VDDDCTRL.B.TRG;
    bool rearm_bo = ((HW_POWER_CTRL_RD() & BM_POWER_CTRL_ENIRQ_VDDD_BO) != 0U);

    if (rearm_bo) {
        HW_POWER_CTRL_CLR(BM_POWER_CTRL_ENIRQ_VDDD_BO);
    }

    uint32_t irq_state = power_irq_save();
    HW_POWER_VDDDCTRL.B.BO_OFFSET = POWER_VDDD_BO_OFFSET;
    power_irq_restore(irq_state);

    /* Step VDDD by 25 mV (1 step) every 100 us to minimize boost inrush spikes */
    while (cur_trg != dst_trg) {
        if (cur_trg < dst_trg) {
            cur_trg++;
        } else {
            cur_trg--;
        }
        irq_state = power_irq_save();
        BF_WR(POWER_VDDDCTRL, TRG, cur_trg);
        power_irq_restore(irq_state);
        portDelayus(100);
    }

    uint32_t dcfuncv_vddd = power_calc_dcfuncv(
        target_mv, POWER_VDDA_TARGET_MV,
        POWER_VDDA_TARGET_MV, target_mv);
    uint32_t dcfuncv_vddio = power_calc_dcfuncv(
        POWER_VDDIO_TARGET_MV, POWER_VDDA_TARGET_MV,
        POWER_VDDIO_TARGET_MV, target_mv);

    HW_POWER_DCFUNCV_WR(BF_POWER_DCFUNCV_VDDD(dcfuncv_vddd) |
                        BF_POWER_DCFUNCV_VDDIO(dcfuncv_vddio));
    g_pwr_vddd_target_mv = target_mv;

    if (rearm_bo) {
        portDelayus(100);
        if ((HW_POWER_STS_RD() & BM_POWER_STS_VDDD_BO) == 0U) {
            HW_POWER_CTRL_CLR(BM_POWER_CTRL_VDDD_BO_IRQ);
            HW_POWER_CTRL_SET(BM_POWER_CTRL_ENIRQ_VDDD_BO);
        }
    }
}

static void power_arm_healthy_bo_irqs(bool has_5v, uint32_t batt_mv)
{
    uint32_t sts = HW_POWER_STS_RD();
    uint32_t clr_irq = 0U;
    uint32_t set_en = 0U;

    if ((sts & BM_POWER_STS_VDDD_BO) == 0U) {
        clr_irq |= BM_POWER_CTRL_VDDD_BO_IRQ;
        set_en |= BM_POWER_CTRL_ENIRQ_VDDD_BO;
    }
    if ((sts & BM_POWER_STS_VDDA_BO) == 0U) {
        clr_irq |= BM_POWER_CTRL_VDDA_BO_IRQ;
        set_en |= BM_POWER_CTRL_ENIRQ_VDDA_BO;
    }
    if ((sts & BM_POWER_STS_VDDIO_BO) == 0U) {
        clr_irq |= BM_POWER_CTRL_VDDIO_BO_IRQ;
        set_en |= BM_POWER_CTRL_ENIRQ_VDDIO_BO;
    }

    if (!has_5v && batt_mv >= POWER_BATT_CRITICAL_MV && ((sts & BM_POWER_STS_BATT_BO) == 0U)) {
        clr_irq |= BM_POWER_CTRL_BATT_BO_IRQ;
        set_en |= BM_POWER_CTRL_ENIRQBATT_BO;
    } else {
        HW_POWER_CTRL_CLR(BM_POWER_CTRL_ENIRQBATT_BO);
    }

    if (clr_irq != 0U) {
        HW_POWER_CTRL_CLR(clr_irq);
    }
    if (set_en != 0U) {
        HW_POWER_CTRL_SET(set_en);
    }
}

static PowerPerfLevel_t power_select_batt_profile(bool has_5v, uint32_t batt_mv)
{
    if (has_5v || batt_mv >= POWER_BATT_INIT_HIGH_MV) {
        return PWR_PERF_HIGH;
    }
    if (batt_mv >= POWER_BATT_INIT_MID_MV || batt_mv < POWER_BATT_PRESENT_MIN_MV) {
        return PWR_PERF_MID;
    }
    return PWR_PERF_LOW;
}

static bool power_apply_profile(PowerPerfLevel_t next, bool update_clock)
{
    if (!update_clock) {
        power_set_vddd_and_dcfuncv(power_profile_vddd_mv(next));
        g_pwr_profile = next;
        return true;
    }

    uint32_t target = power_profile_vddd_mv(next);
    if (next <= g_pwr_profile && target <= g_pwr_vddd_target_mv) {
        if (!clkctrl_set_power_floor(power_profile_div_floor(next))) return false;
        if (next == g_pwr_profile && target == g_pwr_vddd_target_mv &&
            !(HW_CLKCTRL_CLKSEQ_RD() & BM_CLKCTRL_CLKSEQ_BYPASS_CPU)) return false;
        /* Verify the slower clock before lowering VDDD. Also recover a
         * previous incomplete transition even when the tier did not change. */
        if (!setCPUFracDivider(power_profile_cpufrac(next))) return false;
        if (target != g_pwr_vddd_target_mv) power_set_vddd_and_dcfuncv(target);
        g_pwr_profile = next;
        return true;
    }

    /* Upgrade: raise VDDD first, wait for rail settle, verify no BO, then raise clock */
    uint32_t prev_mv = g_pwr_vddd_target_mv;
    power_set_vddd_and_dcfuncv(target);
    portDelayus(200);
    if ((HW_POWER_STS.B.VDDD_BO != 0U) || (HW_POWER_STS.B.VDDIO_BO != 0U) ||
        (!portPowerOn5VSupply() && HW_POWER_STS.B.BATT_BO != 0U)) {
        power_set_vddd_and_dcfuncv(prev_mv);
        return false;
    }

    /* A clock handshake failure is not permission to drop the voltage. */
    if (!setCPUFracDivider(power_profile_cpufrac(next)) ||
        !clkctrl_set_power_floor(power_profile_div_floor(next))) return false;
    g_pwr_profile = next;
    return true;
}

void portPowerCheckBootDowngrade(uint32_t batt_mv)
{
    if (g_pwr_shutting_down != 0U || power_on_5v_supply(batt_mv)) {
        return;
    }
    portPowerNoteBootLoad(batt_mv);
    if (batt_mv < POWER_BATT_PRESENT_MIN_MV) {
        return;
    }
    PowerPerfLevel_t target = g_pwr_profile;
    if (batt_mv < POWER_BATT_DOWN_LOW_MV || g_pwr_bo_seq != 0U ||
        (g_pwr_boot_high_esr != 0U && batt_mv < POWER_BATT_DOWN_MID_MV)) {
        target = PWR_PERF_LOW;
        if (g_pwr_boot_high_esr != 0U) {
            g_pwr_bo_locked_on_batt = 1U;
        }
    } else if ((g_pwr_boot_high_esr != 0U || batt_mv < POWER_BATT_DOWN_MID_MV) &&
               target == PWR_PERF_HIGH) {
        target = PWR_PERF_MID;
    }
    if (target < g_pwr_profile) {
        (void)power_apply_profile(target, true);
    }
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
            /* 5V disconnected: power down charger, re-enable battery DC-DC, and throttle */
            HW_POWER_CHARGE_SET(BM_POWER_CHARGE_PWD_BATTCHRG);
            g_chargeEnable = false;
            HW_POWER_VDDDCTRL.B.DISABLE_FET = 0;
            HW_POWER_5VCTRL_SET(BM_POWER_5VCTRL_ENABLE_DCDC);
            clkctrl_set_brownout_floor_isr(2U);
        }
        g_pwr_5v_change_pending = 1U;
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
        g_pwr_5v_change_pending = 1U;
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

        uint32_t irq_state = power_irq_save();
        HW_POWER_VDDDCTRL.B.ENABLE_LINREG = 1;
        HW_POWER_VDDACTRL.B.ENABLE_LINREG = 1;
        HW_POWER_VDDDCTRL.B.DISABLE_FET = 0;
        HW_POWER_5VCTRL_SET(BM_POWER_5VCTRL_ENABLE_DCDC);
        power_irq_restore(irq_state);
        HW_POWER_CHARGE_CLR(BM_POWER_CHARGE_PWD_BATTCHRG);
        g_chargeEnable = true;
    } else {
        HW_POWER_CHARGE_SET(BM_POWER_CHARGE_PWD_BATTCHRG);
        g_chargeEnable = false;

        /* Only switch back to 5V linear regulators if 5V is actually present */
        uint32_t irq_state = power_irq_save();
        if (HW_POWER_STS.B.VDD5V_GT_VDDIO != 0U) {
            HW_POWER_VDDDCTRL.B.ENABLE_LINREG = 1;
            HW_POWER_VDDACTRL.B.ENABLE_LINREG = 1;
            HW_POWER_VDDDCTRL.B.DISABLE_FET = 1;
            HW_POWER_5VCTRL_CLR(BM_POWER_5VCTRL_ENABLE_DCDC);
        }
        power_irq_restore(irq_state);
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

static void power_handle_bo_irq(uint32_t irq_mask, uint32_t en_mask, uint32_t sts_mask,
                                volatile uint32_t *cnt)
{
    (void)sts_mask;
    (*cnt)++;
    clkctrl_brownout_throttle_isr();
    g_pwr_bo_seq++;
    /* Unconditionally mask this BO IRQ until portPowerService100ms() cooldown clears. */
    HW_POWER_CTRL_CLR(irq_mask | en_mask);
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
        power_handle_bo_irq(BM_POWER_CTRL_VDDA_BO_IRQ, BM_POWER_CTRL_ENIRQ_VDDA_BO,
                            BM_POWER_STS_VDDA_BO, &g_pwr_vdda_bo_irq_cnt);
        break;

    case HW_IRQ_VDDD_BRNOUT:
        power_handle_bo_irq(BM_POWER_CTRL_VDDD_BO_IRQ, BM_POWER_CTRL_ENIRQ_VDDD_BO,
                            BM_POWER_STS_VDDD_BO, &g_pwr_vddd_bo_irq_cnt);
        break;

    case HW_IRQ_VDDIO_BRNOUT:
        power_handle_bo_irq(BM_POWER_CTRL_VDDIO_BO_IRQ, BM_POWER_CTRL_ENIRQ_VDDIO_BO,
                            BM_POWER_STS_VDDIO_BO, &g_pwr_vddio_bo_irq_cnt);
        break;

    case HW_IRQ_BATT_BRNOUT:
        power_handle_bo_irq(BM_POWER_CTRL_BATT_BO_IRQ, BM_POWER_CTRL_ENIRQBATT_BO,
                            BM_POWER_STS_BATT_BO, &g_pwr_batt_bo_irq_cnt);
        break;

    case 63: {
        uint32_t clr_mask = 0U;
        uint32_t sts = HW_POWER_STS_RD();

        g_pwr_misc_irq_cnt++;
        power_ack_5v_irqs(ctrl);

        if ((ctrl & BM_POWER_CTRL_DC_OK_IRQ) != 0U) {
            clr_mask |= BM_POWER_CTRL_DC_OK_IRQ;
        }
        if ((ctrl & BM_POWER_CTRL_LINREG_OK_IRQ) != 0U) {
            if ((sts & BM_POWER_STS_LINREG_OK) != 0U) {
                HW_POWER_CTRL_CLR(BM_POWER_CTRL_POLARITY_LINREG_OK);
            } else {
                HW_POWER_CTRL_SET(BM_POWER_CTRL_POLARITY_LINREG_OK);
            }
            clr_mask |= BM_POWER_CTRL_LINREG_OK_IRQ;
        }
        if ((ctrl & BM_POWER_CTRL_PSWITCH_IRQ) != 0U) {
            if ((sts & BM_POWER_STS_PSWITCH) != 0U) {
                HW_POWER_CTRL_CLR(BM_POWER_CTRL_POLARITY_PSWITCH);
            } else {
                HW_POWER_CTRL_SET(BM_POWER_CTRL_POLARITY_PSWITCH);
            }
            clr_mask |= BM_POWER_CTRL_PSWITCH_IRQ;
        }
        if (clr_mask != 0U) {
            HW_POWER_CTRL_CLR(clr_mask);
        }
        if ((ctrl & BM_POWER_CTRL_VDDA_BO_IRQ) != 0U) {
            power_handle_bo_irq(BM_POWER_CTRL_VDDA_BO_IRQ, BM_POWER_CTRL_ENIRQ_VDDA_BO,
                                BM_POWER_STS_VDDA_BO, &g_pwr_vdda_bo_irq_cnt);
        }
        if ((ctrl & BM_POWER_CTRL_VDDD_BO_IRQ) != 0U) {
            power_handle_bo_irq(BM_POWER_CTRL_VDDD_BO_IRQ, BM_POWER_CTRL_ENIRQ_VDDD_BO,
                                BM_POWER_STS_VDDD_BO, &g_pwr_vddd_bo_irq_cnt);
        }
        if ((ctrl & BM_POWER_CTRL_VDDIO_BO_IRQ) != 0U) {
            power_handle_bo_irq(BM_POWER_CTRL_VDDIO_BO_IRQ, BM_POWER_CTRL_ENIRQ_VDDIO_BO,
                                BM_POWER_STS_VDDIO_BO, &g_pwr_vddio_bo_irq_cnt);
        }
        if ((ctrl & BM_POWER_CTRL_BATT_BO_IRQ) != 0U) {
            power_handle_bo_irq(BM_POWER_CTRL_BATT_BO_IRQ, BM_POWER_CTRL_ENIRQBATT_BO,
                                BM_POWER_STS_BATT_BO, &g_pwr_batt_bo_irq_cnt);
        }
        break;
    }

    default:
        break;
    }
}

/* User requests include idle/low-battery requests from System. The Loader's
 * critical-battery path must still attempt PWD even when storage fails. */
/* Only a data owner or USB-only operation can veto battery shutdown.
 * Transient VBUS indications may delay a cut but cannot lock the UI.
 * All initial source switching and BO/DCDC IRQ handling stay intact. */
static bool off_protected(void)
{
    return usb_maintenance_enabled() || usb_service_is_active() ||
           usb_host_busy() || (portGetBatterVoltage_mv() < POWER_BATT_PRESENT_MIN_MV &&
           (HW_POWER_STS_RD() & (BM_POWER_STS_VBUSVALID |
            BM_POWER_STS_VBUSVALID_STATUS | BM_POWER_STS_VDD5V_GT_VDDIO)));
}

/* Give a decaying 5V input time to settle BEFORE PWD. Never infer intent
 * at the next boot from how long ON happened to be held. */
static void settle_rail(void)
{
    for (unsigned n=0; n<75; ++n) {
        if (!(HW_POWER_STS_RD() & (BM_POWER_STS_VBUSVALID |
                BM_POWER_STS_VBUSVALID_STATUS | BM_POWER_STS_VDD5V_GT_VDDIO)) ||
            off_protected() || portVbusLow()) break;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

static bool wake_asserted(void)
{
    return portOnKeyPressed() || ((HW_POWER_STS_RD() & BM_POWER_STS_PSWITCH) != 0U);
}

/* Successful PWD never returns. There is no software acknowledgement.
 * Allow time for the rail to fall; bound even the fallback timer loop.
 * No RTOS, NAND, console or RTC operations with interrupts masked. */
static int __attribute__((noinline)) power_try_cut(bool user)
{
    if (HW_POWER_CTRL_RD() & BM_POWER_CTRL_CLKGATE)
        HW_POWER_CTRL_CLR(BM_POWER_CTRL_CLKGATE);
    for (unsigned attempt = 0; attempt < 4; ++attempt) {
        if (user && off_protected()) return (int32_t)LL_PWR_OFF_USB;
        if (user && wake_asserted()) return -1;
        HW_POWER_RESET_WR(BF_POWER_RESET_UNLOCK(BV_POWER_RESET_UNLOCK__KEY) | BM_POWER_RESET_PWD);
        mmu_drain_buffer();
        uint32_t start = HW_DIGCTL_MICROSECONDS_RD();
        for (unsigned n = 0; n < 1000000U; ++n) {
            if (HW_DIGCTL_MICROSECONDS_RD() - start >= 50000U) break;
        }
    }
    return (int32_t)LL_PWR_OFF_NO_ACK;
}

static int __attribute__((noinline)) power_quiesce_and_cut(bool user)
{
    const bool batt_dcdc = !off_protected() &&
        ((HW_POWER_5VCTRL_RD() & BM_POWER_5VCTRL_ENABLE_DCDC) != 0U) &&
        (HW_POWER_VDDDCTRL.B.DISABLE_FET == 0U) &&
        (HW_POWER_STS.B.DC_OK != 0U);
    uint32_t saved_5v = HW_POWER_5VCTRL_RD();
    uint32_t saved_vddd = HW_POWER_VDDDCTRL_RD();
    uint32_t saved_vdda = HW_POWER_VDDACTRL_RD();
    if (batt_dcdc) {
        /* Cut controllable 5V-side linear regulators & OTG VBUS comparators to
         * eliminate internal VDDD/VDDA -> VDD5V backfeed during PWD collapse. */
        HW_POWER_VDDDCTRL_CLR(BM_POWER_VDDDCTRL_ENABLE_LINREG);
        HW_POWER_VDDACTRL_CLR(BM_POWER_VDDACTRL_ENABLE_LINREG);
        HW_POWER_5VCTRL_CLR(BM_POWER_5VCTRL_OTG_PWRUP_CMPS);
        HW_POWER_5VCTRL_SET(BM_POWER_5VCTRL_ILIMIT_EQ_ZERO);
        portDelayus(2000U);
    }
    int rc = power_try_cut(user);
    if (batt_dcdc) {
        HW_POWER_VDDDCTRL_WR(saved_vddd);
        HW_POWER_VDDACTRL_WR(saved_vdda);
        HW_POWER_5VCTRL_WR(saved_5v);
    }
    return rc;
}

static int power_off_ex(bool user, bool allow_sync_bypass)
{
    uint32_t irq_state = power_irq_save();
    if (g_pwr_shutting_down) {
        power_irq_restore(irq_state);
        return (int32_t)LL_PWR_OFF_PENDING;
    }
    g_pwr_shutting_down = 1U;
    power_irq_restore(irq_state);

    HW_POWER_CHARGE_CLR(BM_POWER_CHARGE_BATTCHRG_I |
                        BM_POWER_CHARGE_STOP_ILIMIT |
                        BM_POWER_CHARGE_ENABLE_FAULT_DETECT);
    HW_POWER_CHARGE_SET(BM_POWER_CHARGE_PWD_BATTCHRG);
    g_chargeEnable = false;
    clkctrl_set_shutdown_floor(CPU_DIVIDE_PWRSAVE);
    int rc = (int32_t)LL_PWR_OFF_USB;
    if (user && off_protected()) goto cancel;
    if (!board_safe_ftl_sync() && user && !allow_sync_bypass) {
        rc = (int32_t)LL_PWR_CLOCKLESS_FTL_ERROR;
        goto cancel;
    }
    rtc_prepare_poweroff(user);
    if (user) {
        unsigned up = 0U;
        bool saw_wake = false;
        bool ever_up = false;
        unsigned need = 6U;
        unsigned limit = 100U;
        for (unsigned i = 0U; i < limit; ++i) {
            if (wake_asserted()) {
                saw_wake = true;
                need = 30U; /* 150 ms continuous quiet release against dome bounce */
                up = 0U;
            } else {
                ever_up = true;
                if (saw_wake && limit < 400U) limit = 400U;
                if (++up >= need) break;
            }
            vTaskDelay(pdMS_TO_TICKS(5));
        }
        if (up < need || !ever_up) {
            rc = -1;
            goto cancel;
        }
    }
    if (user) {
        settle_rail();
        /* The settling interval can last hundreds of milliseconds. A late
         * key or data owner must veto before we put the panel to sleep. */
        if (off_protected()) goto cancel;
        if (HW_POWER_STS_RD() & BM_POWER_STS_PSWITCH) { rc = -1; goto cancel; }
    }
    if (!off_protected()) {
        DisplayPowerOff();
        usb_phy_enable(false);
    }
    irq_state = power_disable_irqs();
    uint32_t saved_ctrl_en = HW_POWER_CTRL_RD() & POWER_CTRL_ALL_ENIRQ_MASK;
    HW_POWER_CTRL_CLR(POWER_CTRL_ALL_ENIRQ_MASK | POWER_CTRL_ALL_IRQ_MASK);
    rc = power_quiesce_and_cut(user);
    if (saved_ctrl_en) {
        HW_POWER_CTRL_SET(saved_ctrl_en);
    }
    power_irq_restore(irq_state);
    DisplayCancelPowerOff();
cancel:
    clkctrl_set_shutdown_floor(1U);
    g_pwr_shutting_down = 0U;
    return rc;
}

void portBoardPowerOff(void) { (void)power_off_ex(false, true); }
int portBoardPowerOffUser(void) { return power_off_ex(true, false); }
int portBoardPowerOffClockless(void) { return power_off_ex(true, false); }
int portBoardPowerOffForce(void) { return power_off_ex(true, true); }

void portPowerInit(void)
{
    BF_CLR(POWER_CTRL, CLKGATE);

    /* Keep all power IRQs masked until rails are configured and settled */
    HW_POWER_CTRL_CLR(POWER_CTRL_ALL_ENIRQ_MASK);

    /* Sample battery voltage via LRADC (already initialized) before choosing DVFS tier */
    (void)portLRADCConvCh(7, 4);
    portDelayus(50);
    uint32_t batt_mv = portGetBatterVoltage_mv();
    bool has_5v = power_has_valid_5v();
    bool on_5v = power_on_5v_supply(batt_mv);
    if (!on_5v && batt_mv >= POWER_BATT_PRESENT_MIN_MV && batt_mv < POWER_BATT_BOOT_CUTOFF_MV) {
        (void)portLRADCConvCh(7, 4);
        portDelayus(50);
        batt_mv = portGetBatterVoltage_mv();
        has_5v = power_has_valid_5v();
        on_5v = power_on_5v_supply(batt_mv);
        if (!on_5v && batt_mv >= POWER_BATT_PRESENT_MIN_MV && batt_mv < POWER_BATT_BOOT_CUTOFF_MV) {
            HW_POWER_CHARGE_SET(BM_POWER_CHARGE_PWD_BATTCHRG);
            g_chargeEnable = false;
            usb_phy_enable(false);
            uint32_t irq_state = power_disable_irqs();
            (void)power_quiesce_and_cut(false);
            power_irq_restore(irq_state);
        }
    }
    PowerPerfLevel_t init_prof = power_select_batt_profile(on_5v, batt_mv);
    g_pwr_boot_ocv_mv = on_5v ? 0U : (uint16_t)batt_mv;
    g_pwr_boot_high_esr = 0U;

    portDelayus(100);

    BF_WR(POWER_DCLIMITS, POSLIMIT_BOOST, 0xF);
    BF_WR(POWER_DCLIMITS, POSLIMIT_BUCK, 0xF);
    BF_WR(POWER_DCLIMITS, NEGLIMIT, 0x6F);

    HW_POWER_5VCTRL.B.EN_BATT_PULLDN = 1;
    HW_POWER_5VCTRL.B.DCDC_XFER = 1;
    HW_POWER_5VCTRL.B.ENABLE_ILIMIT = 0;
    HW_POWER_LOOPCTRL.B.EN_RCSCALE = 2;
    HW_POWER_LOOPCTRL.B.DC_C = 0;

    HW_POWER_5VCTRL.B.OTG_PWRUP_CMPS = 1;
    HW_POWER_5VCTRL.B.VBUSVALID_5VDETECT = 1;
    HW_POWER_5VCTRL.B.ILIMIT_EQ_ZERO = 0;
    HW_POWER_5VCTRL.B.PWDN_5VBRNOUT = 0;

    has_5v = power_has_valid_5v();
    bool use_5v_linreg = power_on_5v_supply(batt_mv);
    g_pwr_using_5v_rail = use_5v_linreg ? 1U : 0U;
    if (use_5v_linreg) {
        HW_POWER_5VCTRL_CLR(BM_POWER_5VCTRL_ENABLE_DCDC);
    } else {
        HW_POWER_5VCTRL_SET(BM_POWER_5VCTRL_ENABLE_DCDC);
        if (has_5v) {
            g_pwr_5v_change_pending = 1U;
        }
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
    portDelayus(50);

    /*
     * On 5V USB power, disable VDDD DC-DC FET so 5V linear regulators supply rails
     * cleanly (including USB-only no-battery sbloader recovery).
     * On battery power without 5V, keep DC-DC FET enabled for efficient VDDD supply.
     */
    if (use_5v_linreg) {
        HW_POWER_VDDDCTRL.B.DISABLE_FET = 1;
    } else {
        HW_POWER_VDDDCTRL.B.DISABLE_FET = 0;
    }

    /* Smoothly ramp VDDD in 50 mV steps and configure matching DCFUNCV operating points */
    /* Boot CPU is floor-capped at DIV>=2 (<=216 MHz), well inside 1375 mV spec.
     * Cap initial battery VDDD at MID (1375 mV) to reduce cold-start boost inrush;
     * portPowerCompleteBoot() ramps to 1475 mV after first frame if rail stays solid. */
    uint32_t init_vddd = power_profile_vddd_mv(init_prof);
    if (!use_5v_linreg && init_vddd > POWER_VDDD_MID_MV) {
        init_vddd = POWER_VDDD_MID_MV;
    }
    power_set_vddd_and_dcfuncv(init_vddd);
    g_pwr_profile = init_prof;
    portDelayus(200);
    BF_WR(POWER_VDDACTRL, TRG, POWER_VDDA_TRG_VAL);
    portDelayus(200);
    BF_WR(POWER_VDDIOCTRL, TRG, POWER_VDDIO_TRG_VAL);
    portDelayus(200);

    INFO("PWR p=%u bat=%lu 5V=%u vd=%lu\n",
         (unsigned int)g_pwr_profile, (unsigned long)batt_mv,
         (unsigned int)use_5v_linreg, (unsigned long)g_pwr_vddd_target_mv);

    /* Clear all stale IRQ flags and align 5V polarities to detect state changes only */
    HW_POWER_CTRL_CLR(POWER_CTRL_ALL_IRQ_MASK);
    power_align_5v_polarities();
    HW_POWER_CTRL_CLR(BM_POWER_CTRL_VDD5V_GT_VDDIO_IRQ |
                      BM_POWER_CTRL_VBUSVALID_IRQ);

    /* Arm 5V change IRQs and only currently-healthy rail brownout IRQs */
    HW_POWER_CTRL_SET(BM_POWER_CTRL_ENIRQ_VDD5V_GT_VDDIO |
                      BM_POWER_CTRL_ENIRQ_VBUS_VALID);
    power_arm_healthy_bo_irqs(use_5v_linreg, batt_mv);

    /* Enable valid STMP3770 ICOLL power vectors (0..63; do NOT touch >=64 which overlaps VBASE) */
    portEnableIRQ(HW_IRQ_VDD5V, true);
    portEnableIRQ(HW_IRQ_VDD18_BRNOUT, true);
    portEnableIRQ(HW_IRQ_VDDD_BRNOUT, true);
    portEnableIRQ(HW_IRQ_VDDIO_BRNOUT, true);
    portEnableIRQ(HW_IRQ_BATT_BRNOUT, true);
    portEnableIRQ(63, true);
}

PowerPerfLevel_t portPowerGetProfile(void)
{
    return g_pwr_profile;
}

uint32_t portPowerGetVdddTargetMv(void)
{
    return g_pwr_vddd_target_mv;
}

void portPowerGetBrownoutCounts(uint32_t *vddd, uint32_t *vddio,
                                uint32_t *vdda, uint32_t *batt)
{
    if (vddd != NULL) {
        *vddd = g_pwr_vddd_bo_irq_cnt;
    }
    if (vddio != NULL) {
        *vddio = g_pwr_vddio_bo_irq_cnt;
    }
    if (vdda != NULL) {
        *vdda = g_pwr_vdda_bo_irq_cnt;
    }
    if (batt != NULL) {
        *batt = g_pwr_batt_bo_irq_cnt;
    }
}

void portPowerCompleteBoot(void)
{
    if (g_pwr_shutting_down != 0U) {
        return;
    }
    (void)portLRADCConvCh(7, 4);
    uint32_t batt_mv = portGetBatterVoltage_mv();
    bool on_5v = power_on_5v_supply(batt_mv);
    portPowerNoteBootLoad(batt_mv);

    PowerPerfLevel_t target = power_select_batt_profile(on_5v, batt_mv);
    if (!on_5v) {
        if ((g_pwr_bo_seq != g_pwr_bo_seen_seq) || g_pwr_bo_locked_on_batt != 0U) {
            target = PWR_PERF_LOW;
        } else if (g_pwr_boot_high_esr != 0U) {
            if (batt_mv < POWER_BATT_DOWN_MID_MV) {
                target = PWR_PERF_LOW;
            } else if (target == PWR_PERF_HIGH) {
                target = PWR_PERF_MID;
            }
            g_pwr_bo_locked_on_batt = 1U;
        }
    }

    if (!power_apply_profile(target, true) && !on_5v && target == PWR_PERF_HIGH) {
        /* Raising VDDD 1375->1475 mV tripped BO or clock failed: stay safely in MID. */
        g_pwr_bo_locked_on_batt = 1U;
        (void)power_apply_profile(PWR_PERF_MID, true);
    }
    clkctrl_set_boot_floor(1U);
    power_arm_healthy_bo_irqs(on_5v, batt_mv);
}

bool portPowerService100ms(void)
{
    if (g_pwr_shutting_down != 0U) {
        return false;
    }
    bool changed = false;

    if (g_pwr_using_5v_rail != 0U && !portPowerOn5VSupply()) {
        g_pwr_5v_change_pending = 1U;
    }

    if (g_pwr_5v_change_pending != 0U) {
        /* Atomically sample 5V and switch FET/DCDC with IRQs masked so a concurrent
         * 5V-unplug ISR cannot race with HW_POWER_VDDDCTRL software RMW. */
        uint32_t batt_mv_hint = portGetBatterVoltage_mv();
        uint32_t irq_state = power_irq_save();
        g_pwr_5v_change_pending = 0U;
        bool has_5v_now = power_has_valid_5v();
        bool on_5v_now = has_5v_now &&
            (batt_mv_hint < POWER_BATT_PRESENT_MIN_MV || HW_POWER_STS.B.LINREG_OK != 0U);
        if (on_5v_now) {
            HW_POWER_VDDDCTRL.B.DISABLE_FET = 1;
            HW_POWER_5VCTRL_CLR(BM_POWER_5VCTRL_ENABLE_DCDC);
        } else {
            HW_POWER_VDDDCTRL.B.DISABLE_FET = 0;
            HW_POWER_5VCTRL_SET(BM_POWER_5VCTRL_ENABLE_DCDC);
            if (has_5v_now) {
                g_pwr_5v_change_pending = 1U;
            }
        }
        power_irq_restore(irq_state);

        if (on_5v_now) {
            g_pwr_using_5v_rail = 1U;
            g_pwr_bo_locked_on_batt = 0U;
            g_pwr_boot_high_esr = 0U;
            g_pwr_bo_recent_events = 0U;
            g_pwr_crit_bo_streak = 0U;
            g_pwr_bo_cooldown_100ms = 0U;
            clkctrl_clear_brownout_floor();
            changed |= power_apply_profile(PWR_PERF_HIGH, true);
            power_arm_healthy_bo_irqs(true, portGetBatterVoltage_mv());
            usb_service_notify_5v(true);
        } else if (!has_5v_now || g_pwr_using_5v_rail != 0U) {
            g_pwr_using_5v_rail = 0U;
            (void)portLRADCConvCh(7, 2);
            uint32_t batt_mv = portGetBatterVoltage_mv();
            changed |= power_apply_profile(power_select_batt_profile(false, batt_mv), true);
            if (g_pwr_bo_cooldown_100ms < 10U) {
                g_pwr_bo_cooldown_100ms = 10U; /* 1 s smooth battery handover */
            }
            power_arm_healthy_bo_irqs(false, batt_mv);
            changed = true;
            usb_service_notify_5v(false);
        }
    }

    /* A disconnect interrupt can arrive before s_usb_active is set.
     * Repair this race using the ordinary TinyUSB detach path, only
     * after 3 consecutive absent samples, at most once per 300 ms. */
    static uint8_t missed_detach;
    if (usb_service_is_active() && !msc_busy() && !usb_maintenance_enabled() &&
        !(HW_POWER_STS_RD() & (BM_POWER_STS_VBUSVALID | BM_POWER_STS_VBUSVALID_STATUS |
                               BM_POWER_STS_VDD5V_GT_VDDIO)) && portVbusLow()) {
        if (++missed_detach >= 3U) {
            missed_detach = 0;
            usb_service_notify_5v(false);
        }
    } else missed_detach = 0;
    bool on_5v = portPowerOn5VSupply();
    uint32_t bo_seq = g_pwr_bo_seq;
    if (bo_seq != g_pwr_bo_seen_seq) {
        uint32_t delta = bo_seq - g_pwr_bo_seen_seq;
        g_pwr_bo_seen_seq = bo_seq;
        g_pwr_bo_cooldown_100ms = POWER_BO_COOLDOWN_TICKS;
        uint32_t total = (uint32_t)g_pwr_bo_recent_events + delta;
        g_pwr_bo_recent_events = (total > 250U) ? 250U : (uint8_t)total;
        if (!on_5v) {
            g_pwr_bo_locked_on_batt = 1U;
            if (g_pwr_profile == PWR_PERF_HIGH) {
                changed |= power_apply_profile(PWR_PERF_MID, true);
            } else if (g_pwr_profile == PWR_PERF_MID) {
                changed |= power_apply_profile(PWR_PERF_LOW, true);
            }
        }
        changed = true;
    }

    bool monitor_crit = !on_5v &&
                        (g_pwr_bo_cooldown_100ms > 0U ||
                         g_pwr_profile != PWR_PERF_HIGH ||
                         g_pwr_boot_high_esr != 0U ||
                         (HW_POWER_STS_RD() & BM_POWER_STS_BATT_BO) != 0U);
    if (monitor_crit) {
        (void)portLRADCConvCh(7, 1);
        uint32_t batt_mv = portGetBatterVoltage_mv();
        bool crit_batt = (HW_POWER_STS.B.BATT_BO != 0U) ||
                         (batt_mv >= POWER_BATT_PRESENT_MIN_MV && batt_mv < POWER_BATT_CRITICAL_MV) ||
                         (g_pwr_bo_recent_events >= 3U &&
                          batt_mv >= POWER_BATT_PRESENT_MIN_MV &&
                          batt_mv < POWER_BATT_BO_SHUTDOWN_MV);
        if (crit_batt) {
            g_pwr_crit_bo_streak++;
            if (g_pwr_crit_bo_streak >= 3U) {
                portBoardPowerOff();
            }
        } else {
            g_pwr_crit_bo_streak = 0U;
        }
    } else {
        g_pwr_crit_bo_streak = 0U;
    }

    if (g_pwr_bo_cooldown_100ms > 0U) {
        g_pwr_bo_cooldown_100ms--;
        if (g_pwr_bo_cooldown_100ms == 0U) {
            uint32_t sts = HW_POWER_STS_RD();
            uint32_t bo_mask = BM_POWER_STS_VDDD_BO | BM_POWER_STS_VDDIO_BO | BM_POWER_STS_VDDA_BO;
            if (!on_5v) {
                bo_mask |= BM_POWER_STS_BATT_BO;
            }
            if ((sts & bo_mask) == 0U) {
                clkctrl_clear_brownout_floor();
                g_pwr_bo_recent_events = 0U;
                power_arm_healthy_bo_irqs(on_5v, portGetBatterVoltage_mv());
                changed = true;
            } else {
                g_pwr_bo_cooldown_100ms = 10U;
            }
        }
    }

    return changed;
}

bool portPowerUpdateForBattery(uint32_t batt_mv)
{
    if (g_pwr_shutting_down != 0U) {
        return false;
    }
    if (power_on_5v_supply(batt_mv)) {
        g_pwr_bo_locked_on_batt = 0U;
        return power_apply_profile(PWR_PERF_HIGH, true);
    }

    if (batt_mv < POWER_BATT_PRESENT_MIN_MV) {
        return false;
    }

    PowerPerfLevel_t next = g_pwr_profile;
    if (g_pwr_profile == PWR_PERF_HIGH) {
        if (batt_mv < POWER_BATT_DOWN_LOW_MV) {
            next = PWR_PERF_LOW;
        } else if (batt_mv < POWER_BATT_DOWN_MID_MV) {
            next = PWR_PERF_MID;
        }
    } else if (g_pwr_profile == PWR_PERF_MID) {
        if (batt_mv < POWER_BATT_DOWN_LOW_MV) {
            next = PWR_PERF_LOW;
        } else if (batt_mv >= POWER_BATT_UP_HIGH_MV &&
                   g_pwr_bo_cooldown_100ms == 0U &&
                   g_pwr_bo_locked_on_batt == 0U) {
            next = PWR_PERF_HIGH;
        }
    } else {
        if (batt_mv >= POWER_BATT_UP_MID_MV &&
            g_pwr_bo_cooldown_100ms == 0U &&
            g_pwr_bo_locked_on_batt == 0U) {
            next = PWR_PERF_MID;
        }
    }

    bool changed = power_apply_profile(next, true);
    if (g_pwr_bo_cooldown_100ms == 0U) {
        power_arm_healthy_bo_irqs(false, batt_mv);
    }
    return changed;
}
