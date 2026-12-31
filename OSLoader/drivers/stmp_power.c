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
#define POWER_VDDD_MID_MV               (1375U) /* TRG=23 (261.82 MHz balanced tier) */
#define POWER_VDDD_HIGH_MV              (1450U) /* TRG=26: published maximum, 320 MHz */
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
#error HP39gII cannot identify cell chemistry; Power R2 supports charger-off only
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

/* Identical hardware action in boot, IRQ, shutdown and the disabled
 * charging API. Never use the optional rail-selection code from an ISR. */
static void __attribute__((noinline)) power_charger_off(void)
{
    HW_POWER_CHARGE_SET(BM_POWER_CHARGE_PWD_BATTCHRG);
    g_chargeEnable = false;
}

/* Adaptive DVFS and brownout recovery state */
static PowerPerfLevel_t g_pwr_profile = PWR_PERF_MID;
static uint32_t g_pwr_vddd_target_mv = POWER_VDDD_MID_MV;
static volatile uint32_t g_pwr_bo_seq = 0U;
static uint32_t g_pwr_bo_seen_seq = 0U;
static volatile uint8_t g_pwr_5v_change_pending = 0U;
static uint8_t g_pwr_bo_cooldown_100ms = 0U;
static uint8_t g_pwr_bo_recent_events = 0U;
static uint8_t g_pwr_bo_locked_on_batt = 0U;
static uint8_t g_pwr_bo_recover_secs = 0U;
static uint8_t g_pwr_batt_miss_streak = 0U;
static uint8_t g_pwr_crit_bo_streak = 0U;
enum { SHUTDOWN_IDLE, SHUTDOWN_ACTIVE, SHUTDOWN_CRITICAL };
static volatile uint8_t g_pwr_shutting_down = SHUTDOWN_IDLE;
/* Internal retained state: current ADC unknown, previous fresh 5V proof.
 * Bit 2 distinguishes it from UNKNOWN; the externally visible sampler
 * still reports only UNKNOWN/LOW/PRESENT. */
#define VBUS_RETAINED 4U
static volatile uint8_t g_pwr_vbus = VBUS_UNKNOWN;
static volatile uint32_t g_pwr_vbus_epoch;
static uint16_t g_pwr_boot_ocv_mv __attribute__((section(".rtc_boot_bss")));
static volatile uint8_t g_pwr_boot_high_esr __attribute__((section(".rtc_boot_bss")));
static uint8_t g_pwr_using_5v_rail __attribute__((section(".rtc_boot_bss")));

/* STMP3770 DCFUNCV = 4*V1*V2 / ((Vhi-Vlo)*25), clamped to 10 bits.
 * All callers choose one of the three existing fixed voltage tiers. Fold
 * the exact integer calculation at compile time, not during a rail change. */
#define DC_RATIO(a,b,hi,lo) (4U*(a)*(b)/(((hi)-(lo))*25U))
#define DC_CLAMP(v) ((v)>POWER_DCFUNCV_MAX ? POWER_DCFUNCV_MAX : (v))
#define DC_VALUE(v) (BF_POWER_DCFUNCV_VDDD(DC_CLAMP(DC_RATIO((v),POWER_VDDA_TARGET_MV,POWER_VDDA_TARGET_MV,(v)))) | BF_POWER_DCFUNCV_VDDIO(DC_CLAMP(DC_RATIO(POWER_VDDIO_TARGET_MV,POWER_VDDA_TARGET_MV,POWER_VDDIO_TARGET_MV,(v)))))
#define VDDD_TRG(v) (((v)-800U)/25U)
_Static_assert(PWR_PERF_LOW == 0 && PWR_PERF_MID == 1 && PWR_PERF_HIGH == 2,
               "VDDD tier index");
static const struct {
    uint16_t mv;
    uint8_t trg, frac;
    uint32_t dcfuncv;
} power_tiers[] = {
    {POWER_VDDD_LOW_MV, VDDD_TRG(POWER_VDDD_LOW_MV), 30, DC_VALUE(POWER_VDDD_LOW_MV)},
    {POWER_VDDD_MID_MV, VDDD_TRG(POWER_VDDD_MID_MV), 33, DC_VALUE(POWER_VDDD_MID_MV)},
    {POWER_VDDD_HIGH_MV, VDDD_TRG(POWER_VDDD_HIGH_MV), 27, DC_VALUE(POWER_VDDD_HIGH_MV)}
};

#define POWER_5V_HINT_MASK (BM_POWER_STS_VBUSVALID | BM_POWER_STS_VBUSVALID_STATUS | BM_POWER_STS_VDD5V_GT_VDDIO)

/* Digital comparator and debug bits may lie. Require independent voltage
 * evidence before selecting high performance or suppressing battery safety.
 * The raw comparator still protects the rail handover against a live drop. */
static bool power_raw_5v(void)
{
    return HW_POWER_STS.B.VDD5V_GT_VDDIO != 0U &&
           HW_POWER_STS.B.VDD5V_FAULT == 0U;
}

static bool power_has_valid_5v(void)
{
    return g_pwr_vbus == VBUS_PRESENT && HW_POWER_STS.B.VDD5V_FAULT == 0U;
}

static bool __attribute__((noinline)) power_on_5v_supply(uint32_t batt_mv)
{
    uint32_t sts = HW_POWER_STS_RD();
    return power_has_valid_5v() && (batt_mv < POWER_BATT_PRESENT_MIN_MV ||
        ((sts & (BM_POWER_STS_VDD5V_GT_VDDIO | BM_POWER_STS_DC_OK | BM_POWER_STS_VDDD_BO |
                 BM_POWER_STS_VDDA_BO | BM_POWER_STS_VDDIO_BO)) ==
                 (BM_POWER_STS_VDD5V_GT_VDDIO | BM_POWER_STS_DC_OK)));
}

/* DC_OK qualifies a move to 5V, not continuous ownership of an already
 * measured rail. Do not oscillate sources on an isolated DC_OK low
 * sample. An edge, a measured low, or a real core brownout ends retention. */
static bool power_hold_confirmed_5v(void)
{
    return g_pwr_using_5v_rail && (g_pwr_vbus == VBUS_PRESENT || g_pwr_vbus == VBUS_RETAINED ||
           usb_service_link_present()) &&
           power_raw_5v() && !(HW_POWER_STS_RD() &
           (BM_POWER_STS_VDDD_BO | BM_POWER_STS_VDDA_BO | BM_POWER_STS_VDDIO_BO));
}

/* If independent evidence is temporarily unavailable, keep an established
 * rail or no-battery USB recovery alive. This is not confirmed 5V and cannot
 * grant high speed or suppress a measured critical battery. */
static bool power_select_5v_rail(uint32_t batt_mv)
{
    return power_on_5v_supply(batt_mv) || power_hold_confirmed_5v() ||
           (power_raw_5v() && (batt_mv < POWER_BATT_PRESENT_MIN_MV ||
            (g_pwr_using_5v_rail && (g_pwr_vbus & 3U) == VBUS_UNKNOWN)));
}

/* ADC conversion may yield to a real unplug IRQ. Never publish an old
 * pre-edge high sample over the ISR's invalidation. */
static VbusEvidence_t power_read_vbus(void)
{
    uint32_t epoch = g_pwr_vbus_epoch;
    VbusEvidence_t sample = portVbusSample();
    uint32_t irq = board_disable_irqs();
    if (epoch != g_pwr_vbus_epoch) sample = VBUS_UNKNOWN;
    g_pwr_vbus = (sample == VBUS_UNKNOWN &&
        (g_pwr_vbus & (VBUS_PRESENT | VBUS_RETAINED))) ? VBUS_RETAINED : sample;
    board_restore_irqs(irq);
    return sample;
}

static bool __attribute__((noinline)) power_data_owned(void)
{
    return usb_maintenance_enabled() || msc_busy();
}

static void power_sample_vbus(uint32_t batt_mv)
{
    if (batt_mv < POWER_BATT_PRESENT_MIN_MV ||
        (HW_POWER_STS_RD() & POWER_5V_HINT_MASK) || g_pwr_using_5v_rail != 0U ||
        usb_service_is_active() || power_data_owned())
        (void)power_read_vbus();
    else
        g_pwr_vbus = VBUS_UNKNOWN;
}

bool portPowerOn5VSupply(void)
{
    return g_pwr_using_5v_rail != 0U &&
           power_on_5v_supply(portGetBatterVoltage_mv());
}

/* Distinguish a previously proven, still healthy external rail from a
 * never-confirmed raw high. Only battery safety may retain this evidence
 * through ADC uncertainty, not performance or normal cut eligibility.
 * Any edge, successful low sample or core BO invalidates the exemption. */
bool portPowerBatterySupported(void)
{
    return portPowerOn5VSupply() || power_hold_confirmed_5v();
}

/* A transient brownout still disqualifies fast panel timing after
 * the live bit clears. Fresh >=1550 mV cells and confirmed 5V are capped to
 * MID for FET/linear-rail headroom, not because they are weak. */
bool portPowerFastBootOK(void)
{
    const uint32_t bo_mask = BM_POWER_STS_BATT_BO | BM_POWER_STS_VDDD_BO |
                             BM_POWER_STS_VDDA_BO | BM_POWER_STS_VDDIO_BO;
    if (g_pwr_bo_seq || g_pwr_boot_high_esr || g_pwr_5v_change_pending ||
        (HW_POWER_STS_RD() & bo_mask)) {
        return false;
    }
    if (power_has_valid_5v()) {
        return g_pwr_using_5v_rail != 0U || HW_POWER_STS.B.DC_OK != 0U;
    }
    return !g_pwr_bo_locked_on_batt &&
           portGetBatterVoltage_mv() >= POWER_BATT_DOWN_MID_MV;
}

bool portPowerHas5V(void)
{
    /* Explicit F2/F3 recovery remains possible if ADC conversion fails.
     * A successful low conversion, however, overrides raw false-high hints. */
    return power_has_valid_5v() || usb_service_link_present() ||
           ((g_pwr_vbus & 3U) == VBUS_UNKNOWN && power_raw_5v());
}

bool portPowerNeedsDisplayThrottle(void)
{
    if (portPowerOn5VSupply()) {
        return false;
    }
    if (g_pwr_profile == PWR_PERF_LOW || g_pwr_boot_high_esr != 0U ||
        g_pwr_bo_locked_on_batt != 0U || g_pwr_bo_seq != g_pwr_bo_seen_seq ||
        g_pwr_shutting_down != 0U) {
        return true;
    }
    uint32_t mv = portGetBatterVoltage_mv();
    return (mv >= POWER_BATT_PRESENT_MIN_MV && mv < POWER_BATT_DOWN_MID_MV);
}

bool portPowerCanOverlapBoot(void)
{
    return portPowerFastUnlockOK();
}

bool portPowerFastUnlockOK(void)
{
    return portPowerFastBootOK();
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
    return power_tiers[prof].mv;
}

uint32_t portPowerProfileFrac(PowerPerfLevel_t prof)
{
    return power_tiers[prof].frac;
}

static uint32_t power_profile_div_floor(PowerPerfLevel_t prof)
{
    return (prof == PWR_PERF_LOW) ? 2U : 1U;
}

/* This board is a one-cell alkaline/NiMH PMU topology. Table 1111:
 * do not enable the VDDD switch FET on a cell at/above VDDD+100mV.
 * Keep the VDDA-fed linear regulator available on fresh/unknown cells. */
static bool power_fet_safe(uint32_t batt_mv, uint32_t target_mv)
{
    return !g_pwr_using_5v_rail && batt_mv >= POWER_BATT_PRESENT_MIN_MV &&
           batt_mv < target_mv + 100U;
}

static void power_vddd_path(uint32_t batt_mv, uint32_t target_mv)
{
    if (power_fet_safe(batt_mv, target_mv)) HW_POWER_VDDDCTRL_CLR(BM_POWER_VDDDCTRL_DISABLE_FET);
    else HW_POWER_VDDDCTRL_SET(BM_POWER_VDDDCTRL_DISABLE_FET);
}

static void power_prepare_handoff(bool cell)
{
    if (cell) {
        HW_POWER_5VCTRL_SET(BM_POWER_5VCTRL_DCDC_XFER);
        HW_POWER_5VCTRL_CLR(BM_POWER_5VCTRL_PWDN_5VBRNOUT);
    } else {
        /* Digital reset may inherit the previous battery-mode PMU fields. */
        HW_POWER_5VCTRL_SET(BM_POWER_5VCTRL_PWDN_5VBRNOUT);
        HW_POWER_5VCTRL_CLR(BM_POWER_5VCTRL_DCDC_XFER);
    }
}

static bool power_set_vddd_and_dcfuncv(uint32_t target_mv)
{
    unsigned tier = target_mv == POWER_VDDD_HIGH_MV ? PWR_PERF_HIGH :
                    target_mv == POWER_VDDD_MID_MV ? PWR_PERF_MID : PWR_PERF_LOW;
    uint32_t dst_trg = power_tiers[tier].trg;
    uint32_t cur_trg = HW_POWER_VDDDCTRL.B.TRG;
    bool rearm_bo = ((HW_POWER_CTRL_RD() & BM_POWER_CTRL_ENIRQ_VDDD_BO) != 0U);

    if (rearm_bo) {
        HW_POWER_CTRL_CLR(BM_POWER_CTRL_ENIRQ_VDDD_BO);
    }

    uint32_t irq_state = board_disable_irqs();
    if (cur_trg > VDDD_TRG(POWER_VDDD_HIGH_MV)) cur_trg = VDDD_TRG(POWER_VDDD_HIGH_MV);
    uint32_t v = (HW_POWER_VDDDCTRL_RD() & ~(BM_POWER_VDDDCTRL_TRG | BM_POWER_VDDDCTRL_BO_OFFSET |
                       BM_POWER_VDDDCTRL_DISABLE_FET)) | BF_POWER_VDDDCTRL_TRG(cur_trg) |
                       BF_POWER_VDDDCTRL_BO_OFFSET(POWER_VDDD_BO_OFFSET);
    /* Pick the lower endpoint, including in the FIRST write on an inherited overvoltage. */
    if (!power_fet_safe(portGetBatterVoltage_mv(), 800U + (cur_trg<dst_trg?cur_trg:dst_trg)*25U))
        v |= BM_POWER_VDDDCTRL_DISABLE_FET;
    HW_POWER_VDDDCTRL_WR(v);
    board_restore_irqs(irq_state);
    /* Step VDDD by 25 mV (1 step) every 100 us to minimize boost inrush spikes */
    while (cur_trg != dst_trg) {
        if (cur_trg < dst_trg) {
            cur_trg++;
        } else {
            cur_trg--;
        }
        irq_state = board_disable_irqs();
        HW_POWER_VDDDCTRL_WR((HW_POWER_VDDDCTRL_RD() & ~BM_POWER_VDDDCTRL_TRG) | BF_POWER_VDDDCTRL_TRG(cur_trg));
        board_restore_irqs(irq_state);
        portDelayus(100);
    }

    HW_POWER_DCFUNCV_WR(power_tiers[tier].dcfuncv);
    uint32_t reached = HW_POWER_VDDDCTRL.B.TRG;
    bool applied = reached == dst_trg;
    power_vddd_path(portGetBatterVoltage_mv(), 800U + reached * 25U);
    g_pwr_vddd_target_mv = applied ? target_mv : 0U;

    if (rearm_bo) {
        portDelayus(100);
        if ((HW_POWER_STS_RD() & BM_POWER_STS_VDDD_BO) == 0U) {
            HW_POWER_CTRL_CLR(BM_POWER_CTRL_VDDD_BO_IRQ);
            HW_POWER_CTRL_SET(BM_POWER_CTRL_ENIRQ_VDDD_BO);
        }
    }
    return applied;
}

/* Healthy status inputs map to interleaved enable/IRQ pairs.
 * Clear the corresponding stale IRQ before enabling it, exactly as before. */
_Static_assert((BM_POWER_STS_VDDD_BO << 1) == BM_POWER_CTRL_ENIRQ_VDDD_BO &&
               (BM_POWER_STS_VDDA_BO << 2) == BM_POWER_CTRL_ENIRQ_VDDA_BO &&
               (BM_POWER_STS_VDDIO_BO << 3) == BM_POWER_CTRL_ENIRQ_VDDIO_BO &&
               (BM_POWER_CTRL_ENIRQ_VDDD_BO << 1) == BM_POWER_CTRL_VDDD_BO_IRQ &&
               (BM_POWER_CTRL_ENIRQ_VDDA_BO << 1) == BM_POWER_CTRL_VDDA_BO_IRQ &&
               (BM_POWER_CTRL_ENIRQ_VDDIO_BO << 1) == BM_POWER_CTRL_VDDIO_BO_IRQ &&
               (BM_POWER_CTRL_ENIRQBATT_BO << 1) == BM_POWER_CTRL_BATT_BO_IRQ,
               "STMP3770 BO IRQ pairs");
static void power_arm_healthy_bo_irqs(bool has_5v, uint32_t batt_mv)
{
    uint32_t healthy = ~HW_POWER_STS_RD();
    uint32_t en = ((healthy & BM_POWER_STS_VDDD_BO) << 1) |
                  ((healthy & BM_POWER_STS_VDDA_BO) << 2) |
                  ((healthy & BM_POWER_STS_VDDIO_BO) << 3);
    if (!has_5v && batt_mv >= POWER_BATT_CRITICAL_MV && (healthy & BM_POWER_STS_BATT_BO))
        en |= BM_POWER_CTRL_ENIRQBATT_BO;
    else
        HW_POWER_CTRL_CLR(BM_POWER_CTRL_ENIRQBATT_BO);
    if (en) {
        HW_POWER_CTRL_CLR(en << 1);
        HW_POWER_CTRL_SET(en);
    }
}

static PowerPerfLevel_t power_select_batt_profile(bool has_5v, uint32_t batt_mv)
{
    /* Offset 1X places the handoff-ready linear rail one step below TRG.
     * At nominal 1.425V it is not the specified 320MHz/1.450V point. */
    if (has_5v || batt_mv >= POWER_VDDD_HIGH_MV + 100U) return PWR_PERF_MID;
    if (batt_mv >= POWER_BATT_INIT_HIGH_MV) {
        return PWR_PERF_HIGH;
    }
    if (batt_mv >= POWER_BATT_INIT_MID_MV) {
        return PWR_PERF_MID;
    }
    return PWR_PERF_LOW;
}

static bool power_apply_profile(PowerPerfLevel_t next)
{
    uint32_t target = power_profile_vddd_mv(next);
    if (next <= g_pwr_profile && target <= g_pwr_vddd_target_mv) {
        if (!clkctrl_set_power_floor(power_profile_div_floor(next))) return false;
        if (next == g_pwr_profile && target == g_pwr_vddd_target_mv &&
            !(HW_CLKCTRL_CLKSEQ_RD() & BM_CLKCTRL_CLKSEQ_BYPASS_CPU)) return false;
        /* Verify the slower clock before lowering VDDD. Also recover a
         * previous incomplete transition even when the tier did not change. */
        if (!setCPUFracDivider(portPowerProfileFrac(next))) return false;
        if (target != g_pwr_vddd_target_mv && !power_set_vddd_and_dcfuncv(target)) return false;
        g_pwr_profile = next;
        return true;
    }

    /* Upgrade: raise VDDD first, wait for rail settle, verify no BO, then raise clock */
    uint32_t prev_mv = g_pwr_vddd_target_mv;
    if (!power_set_vddd_and_dcfuncv(target)) return false;
    portDelayus(200);
    if ((!g_pwr_using_5v_rail && !HW_POWER_STS.B.DC_OK) ||
        (next == PWR_PERF_HIGH && HW_POWER_VDDDCTRL.B.DISABLE_FET) ||
        (HW_POWER_STS.B.VDDD_BO != 0U) || (HW_POWER_STS.B.VDDIO_BO != 0U) ||
        (!portPowerOn5VSupply() && HW_POWER_STS.B.BATT_BO != 0U)) {
        if (prev_mv) (void)power_set_vddd_and_dcfuncv(prev_mv);
        return false;
    }

    /* A clock handshake failure is not permission to drop the voltage. */
    if (!setCPUFracDivider(portPowerProfileFrac(next)) ||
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
        (void)power_apply_profile(target);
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

static void __attribute__((noinline)) power_invalidate_vbus(void)
{
    ++g_pwr_vbus_epoch;
    g_pwr_vbus = VBUS_UNKNOWN;
}

static void power_ack_5v_irqs(uint32_t ctrl)
{
    uint32_t clr = ctrl & (BM_POWER_CTRL_VDD5V_GT_VDDIO_IRQ | BM_POWER_CTRL_VBUSVALID_IRQ);
    if (!clr) return;
    power_invalidate_vbus();
    g_pwr_5v_change_pending = 1U;
    const uint32_t sts = HW_POWER_STS_RD();
    if (clr & BM_POWER_CTRL_VDD5V_GT_VDDIO_IRQ) {
        if (sts & BM_POWER_STS_VDD5V_GT_VDDIO) {
            HW_POWER_CTRL_CLR(BM_POWER_CTRL_POLARITY_VDD5V_GT_VDDIO);
        } else {
            HW_POWER_CTRL_SET(BM_POWER_CTRL_POLARITY_VDD5V_GT_VDDIO);
            power_charger_off();
            /* The prearmed handoff and linear backup bridge this edge.
             * A fresh task sample, not this IRQ, selects the battery FET. */
            clkctrl_set_brownout_floor_isr(2U);
            HW_POWER_5VCTRL_SET(BM_POWER_5VCTRL_ENABLE_DCDC);
        }
    }
    if (clr & BM_POWER_CTRL_VBUSVALID_IRQ) {
        if (sts & BM_POWER_STS_VBUSVALID) {
            HW_POWER_CTRL_CLR(BM_POWER_CTRL_POLARITY_VBUSVALID);
        } else {
            HW_POWER_CTRL_SET(BM_POWER_CTRL_POLARITY_VBUSVALID);
            power_charger_off();
        }
    }
    HW_POWER_CTRL_CLR(clr);
}

void portChargeEnable(bool enable)
{
    (void)enable;
    power_charger_off();
}

/* Dedicated BO vectors are contiguous. MISC can report several at once.
 * The acknowledge bit lies immediately above its enable bit (see static asserts). */
static const uint16_t bo_irq[] = { BM_POWER_CTRL_BATT_BO_IRQ, BM_POWER_CTRL_VDDD_BO_IRQ,
                                  BM_POWER_CTRL_VDDIO_BO_IRQ, BM_POWER_CTRL_VDDA_BO_IRQ };
_Static_assert(HW_IRQ_VDDD_BRNOUT == HW_IRQ_BATT_BRNOUT+1 &&
               HW_IRQ_VDDIO_BRNOUT == HW_IRQ_BATT_BRNOUT+2 &&
               HW_IRQ_VDD18_BRNOUT == HW_IRQ_BATT_BRNOUT+3, "BO vectors");
static volatile uint32_t bo_count[4] __attribute__((section(".cached_bss.bo_counts")));
static void power_bo(unsigned i)
{
    uint32_t mask = bo_irq[i];
    bo_count[i]++;
    clkctrl_brownout_throttle_isr();
    g_pwr_bo_seq++;
    HW_POWER_CTRL_CLR(mask | (mask >> 1));
}

void portPowerIRQ(uint32_t nirq)
{
    uint32_t ctrl = HW_POWER_CTRL_RD();
    unsigned i = nirq-HW_IRQ_BATT_BRNOUT;
    if (i < 4U) { power_bo(i); return; }
    if (nirq == HW_IRQ_VDD5V_DROOP) {
        power_invalidate_vbus();
        power_charger_off();
        power_ack_5v_irqs(ctrl);
        return;
    }
    if (nirq != HW_IRQ_VDD5V && nirq != 63U) return;
    power_ack_5v_irqs(ctrl);
    uint32_t clr = ctrl & (BM_POWER_CTRL_DC_OK_IRQ | BM_POWER_CTRL_LINREG_OK_IRQ |
                           BM_POWER_CTRL_PSWITCH_IRQ);
    uint32_t sts = HW_POWER_STS_RD();
    if (clr & BM_POWER_CTRL_LINREG_OK_IRQ) {
        if (sts & BM_POWER_STS_LINREG_OK) HW_POWER_CTRL_CLR(BM_POWER_CTRL_POLARITY_LINREG_OK);
        else HW_POWER_CTRL_SET(BM_POWER_CTRL_POLARITY_LINREG_OK);
    }
    if (clr & BM_POWER_CTRL_PSWITCH_IRQ) {
        if (sts & BM_POWER_STS_PSWITCH) HW_POWER_CTRL_CLR(BM_POWER_CTRL_POLARITY_PSWITCH);
        else HW_POWER_CTRL_SET(BM_POWER_CTRL_POLARITY_PSWITCH);
    }
    if (clr) HW_POWER_CTRL_CLR(clr);
    if (nirq == 63U) {
        for (i=0; i<4U; ++i) if (ctrl & bo_irq[i]) power_bo(i);
    } else if ((clr & BM_POWER_CTRL_DC_OK_IRQ) && (HW_POWER_CTRL_RD() & BM_POWER_CTRL_DC_OK_IRQ))
        HW_POWER_CTRL_CLR(BM_POWER_CTRL_ENIRQ_DC_OK);
}

/* One shutdown owner. Force bypasses failed storage only, never data
 * ownership or a real held ON. A critical voltage request can promote an
 * in-progress orderly request, without starting a second writer/cutter. */
typedef enum {
    POWER_ORDERLY,
    POWER_FORCE,
    POWER_CRITICAL,
    POWER_MAINTENANCE
} PowerOffRequest_t;

static bool shutdown_critical(void)
{
    return g_pwr_shutting_down == SHUTDOWN_CRITICAL;
}

static bool shutdown_data_owned(PowerOffRequest_t request)
{
    if (request == POWER_FORCE) {
        /* Force bypasses unplugged F3 EDB or stopped F2 MSC, but never
         * cuts mid-transfer or while a live USB host link owns data. */
        return msc_in_flight() ||
               ((msc_data_requested() || usb_maintenance_enabled()) &&
                usb_service_link_present());
    }
    return msc_busy() ||
           (usb_maintenance_enabled() && request != POWER_MAINTENANCE);
}

/* The PMU accepts PWD independently of the battery monitor, USB comparators,
 * RTC or real wake voltages. Only a data owner, unsafe normal save, or a
 * real held/re-pressed ON can legitimately postpone an ordinary request. */
enum { KEY_IGNORE = 0, KEY_GUARD = 1 };

static int shutdown_wait_release(bool force)
{
    if (shutdown_critical()) return KEY_IGNORE;
    if (!portOnKeyPressed()) return KEY_GUARD;  /* usual case: no wait */

    unsigned released = 0, mismatch = 0;
    const unsigned max_iters = force ? 150U : 600U;
    for (unsigned i = 0; i < max_iters; ++i) {
        vTaskDelay(pdMS_TO_TICKS(10));
        if (shutdown_critical()) return KEY_IGNORE;
        if (!portOnKeyPressed()) {
            mismatch = 0;
            if (++released >= 3) return KEY_GUARD;
        } else {
            released = 0;
            if (HW_POWER_STS.B.PSWITCH) mismatch = 0;
            else if (++mismatch >= 15) return KEY_GUARD;
        }
    }
    return force ? KEY_IGNORE : (int32_t)LL_PWR_OFF_KEY_HELD;
}

/* Do not wait for the RTC, ADC, RTOS, USB or a power-good interrupt here.
 * A PWD write including PWD_OFF=0 and the key starts hardware power-down
 * (STMP3770 §29.4.2). Continued execution is not a successful power-off. */
static void power_bounded_delay(uint32_t us, unsigned polls)
{
    uint32_t start = HW_DIGCTL_MICROSECONDS_RD();
    while (polls-- && HW_DIGCTL_MICROSECONDS_RD() - start < us) { }
}

static int __attribute__((noinline)) power_try_cut(int guard)
{
    HW_POWER_CTRL_CLR(BM_POWER_CTRL_CLKGATE);
    for (unsigned attempt = 0; attempt < 2; ++attempt) {
        if (guard && portOnKeyPressed() && HW_POWER_STS.B.PSWITCH)
            return (int32_t)LL_PWR_OFF_KEY_HELD;
        HW_POWER_RESET_WR(BF_POWER_RESET_UNLOCK(BV_POWER_RESET_UNLOCK__KEY) | BM_POWER_RESET_PWD);
        mmu_drain_buffer();
        power_bounded_delay(50000U, 1000000U);
    }
    return (int32_t)LL_PWR_OFF_NO_ACK;
}

static int power_off_ex(PowerOffRequest_t request)
{
    uint32_t irq = board_disable_irqs();
    if (g_pwr_shutting_down) {
        if (request == POWER_CRITICAL) g_pwr_shutting_down = SHUTDOWN_CRITICAL;
        board_restore_irqs(irq);
        return (int32_t)LL_PWR_OFF_PENDING;
    }
    g_pwr_shutting_down = request == POWER_CRITICAL ? SHUTDOWN_CRITICAL : SHUTDOWN_ACTIVE;
    board_restore_irqs(irq);

    int rc = (int32_t)LL_PWR_OFF_USB;
    if (shutdown_data_owned(request) && !shutdown_critical()) goto done;
    power_charger_off();
    clkctrl_set_shutdown_floor(CPU_DIVIDE_PWRSAVE);

    /* The Loader barrier flushes writes that the System does not own.
     * Only explicit Force or genuine critical low voltage may bypass failure. */
    if (request != POWER_FORCE && !shutdown_critical() && !board_safe_ftl_sync()) {
        rc = (int32_t)LL_PWR_CLOCKLESS_FTL_ERROR;
        goto restore;
    }
    int guard = shutdown_wait_release(request == POWER_FORCE);
    if (guard < 0 && !shutdown_critical()) { rc = guard; goto restore; }
    rtc_prepare_poweroff(!shutdown_critical());
    if (!power_data_owned()) {
        if (usb_service_is_active()) usb_service_notify_5v(false);
        DisplayPowerOff();
    }
    /* Only an explicit F3 host command protects its own maintenance link
     * this way. No calculator, Force, or critical path calls the ADC here. */
    if (request == POWER_MAINTENANCE && !shutdown_critical() &&
        (power_read_vbus() != VBUS_LOW || usb_service_link_present())) goto restore;

    irq = board_disable_irqs();
    if (shutdown_critical() || !shutdown_data_owned(request)) {
        if (!power_data_owned() && !usb_service_is_active()) usb_phy_enable(false);
        rc = power_try_cut(shutdown_critical() ? KEY_IGNORE : guard);
    }
    board_restore_irqs(irq);
restore:
    DisplayCancelPowerOff();
    clkctrl_set_shutdown_floor(1U);
done:
    irq = board_disable_irqs();
    g_pwr_shutting_down = SHUTDOWN_IDLE;
    board_restore_irqs(irq);
    return rc;
}

void portBoardPowerOff(void) { (void)power_off_ex(POWER_CRITICAL); }
int portBoardPowerOffUser(void) { return power_off_ex(POWER_ORDERLY); }
int portBoardPowerOffClockless(void) { return power_off_ex(POWER_ORDERLY); }
int portBoardPowerOffForce(void) { return power_off_ex(POWER_FORCE); }
int portBoardPowerOffMaintenance(void) { return power_off_ex(POWER_MAINTENANCE); }

void portPowerInit(void)
{
    BF_CLR(POWER_CTRL, CLKGATE);

    /* Keep all power IRQs masked until rails are configured and settled */
    HW_POWER_CTRL_CLR(POWER_CTRL_ALL_ENIRQ_MASK);

    /* Confirm the original cold threshold twice. If PWD is ignored,
     * remain at the ROM/boot clock and retry/re-evaluate supply; never proceed
     * into PLL, NAND or application work on confirmed extreme low battery. */
    uint32_t batt_mv, batt_hint;
    bool on_5v;
    unsigned low_samples = 2U;
    for (;;) {
        /* BAT_VAL is the LAST ch7 result in automatic mode. Averaging four
         * conversions and discarding the average did not confirm four voltages.
         * A cached BAT_VAL after an ADC timeout is not a fresh battery sample. */
        bool fresh = portLRADCConvCh(7, 1) != 0U;
        batt_hint = portGetBatterVoltage_mv();
        batt_mv = fresh ? batt_hint : 0U;
        /* Sample LRADC ch5 once per iteration: always probe directly when
         * battery is below cutoff (OTG_PWRUP_CMPS is not yet powered),
         * otherwise only when 5V hints are present. */
        if (batt_mv < POWER_BATT_BOOT_CUTOFF_MV) {
            (void)power_read_vbus();
        } else {
            power_sample_vbus(batt_mv);
        }
        on_5v = power_on_5v_supply(batt_hint);
        if (on_5v || batt_mv >= POWER_BATT_BOOT_CUTOFF_MV ||
            (low_samples && batt_mv < POWER_BATT_PRESENT_MIN_MV)) break;
        /* Before OTG_PWRUP_CMPS is enabled, VDD5V_GT_VDDIO / DC_OK can read 0.
         * Accept fresh LRADC ch5 5V proof so dead battery + USB escapes the loop. */
        if (power_has_valid_5v()) break;
        /* Automatic ch7 updates BAT_VAL on conversion (table 1095).
         * A healthy reading needs no second settling pause. Keep separation
         * between the TWO low samples which authorize an early cut. */
        if (low_samples && --low_samples) { portDelayus(50U); continue; }

        power_charger_off();
        rtc_prepare_poweroff(false);
        usb_phy_enable(false);
        uint32_t irq = board_disable_irqs();
        (void)power_try_cut(KEY_IGNORE);
        board_restore_irqs(irq);
        power_bounded_delay(250000U, 1000000U);
    }

    /* Table 1105: power comparators BEFORE selecting VBUSVALID.
     * Reuse the existing rail-settle interval. */
    HW_POWER_5VCTRL_SET(BM_POWER_5VCTRL_OTG_PWRUP_CMPS);
    portDelayus(100);

    HW_POWER_DCLIMITS_WR((HW_POWER_DCLIMITS_RD() &
        ~(BM_POWER_DCLIMITS_POSLIMIT_BOOST | BM_POWER_DCLIMITS_POSLIMIT_BUCK | BM_POWER_DCLIMITS_NEGLIMIT)) |
        BF_POWER_DCLIMITS_POSLIMIT_BOOST(0xFU) | BF_POWER_DCLIMITS_POSLIMIT_BUCK(0xFU) |
        BF_POWER_DCLIMITS_NEGLIMIT(0x6FU));

    HW_POWER_5VCTRL_SET(BM_POWER_5VCTRL_EN_BATT_PULLDN);
    HW_POWER_5VCTRL_CLR(BM_POWER_5VCTRL_ENABLE_ILIMIT);
    HW_POWER_LOOPCTRL_WR((HW_POWER_LOOPCTRL_RD() &
        ~(BM_POWER_LOOPCTRL_EN_RCSCALE | BM_POWER_LOOPCTRL_DC_C)) | BF_POWER_LOOPCTRL_EN_RCSCALE(2U));

    HW_POWER_5VCTRL_WR((HW_POWER_5VCTRL_RD() & ~BM_POWER_5VCTRL_VBUSVALID_TRSH) | BF_POWER_5VCTRL_VBUSVALID_TRSH(1U));
    HW_POWER_5VCTRL_SET(BM_POWER_5VCTRL_VBUSVALID_5VDETECT);
    /* §29.3.2.2: set all three offsets BELOW the DC/DC targets before
     * enabling automatic handoff or overriding power-down-on-unplug. */
    /* First VDDD register write must not echo an unsafe inherited TRG/FET
     * pair (the VDDDCTRL header implements SET/CLR as software RMW). */
    uint32_t boot_vddd = HW_POWER_VDDDCTRL_RD();
    uint32_t boot_trg = boot_vddd & BM_POWER_VDDDCTRL_TRG;
    if (boot_trg > VDDD_TRG(POWER_VDDD_HIGH_MV)) boot_trg = VDDD_TRG(POWER_VDDD_HIGH_MV);
    if (!power_fet_safe(batt_mv, 800U + boot_trg * 25U))
        boot_vddd |= BM_POWER_VDDDCTRL_DISABLE_FET;
    HW_POWER_VDDDCTRL_WR((boot_vddd & ~(BM_POWER_VDDDCTRL_TRG |
        BM_POWER_VDDDCTRL_LINREG_OFFSET |
        BM_POWER_VDDDCTRL_ALKALINE_CHARGE | BM_POWER_VDDDCTRL_LINREG_FROM_BATT)) |
        boot_trg | BF_POWER_VDDDCTRL_LINREG_OFFSET(2U) | BM_POWER_VDDDCTRL_ENABLE_LINREG);
    HW_POWER_VDDACTRL_WR((HW_POWER_VDDACTRL_RD() & ~BM_POWER_VDDACTRL_LINREG_OFFSET) |
        BF_POWER_VDDACTRL_LINREG_OFFSET(2U) | BM_POWER_VDDACTRL_ENABLE_LINREG);
    HW_POWER_VDDIOCTRL_WR((HW_POWER_VDDIOCTRL_RD() & ~BM_POWER_VDDIOCTRL_LINREG_OFFSET) |
        BF_POWER_VDDIOCTRL_LINREG_OFFSET(2U));
    power_prepare_handoff(batt_mv >= POWER_BATT_PRESENT_MIN_MV);
    HW_POWER_5VCTRL_CLR(BM_POWER_5VCTRL_ILIMIT_EQ_ZERO);

    bool use_5v_linreg = (power_has_valid_5v() && power_raw_5v()) || power_select_5v_rail(batt_mv);
    g_pwr_using_5v_rail = use_5v_linreg ? 1U : 0U;
    PowerPerfLevel_t init_prof = power_select_batt_profile(use_5v_linreg, batt_mv);
    g_pwr_boot_ocv_mv = use_5v_linreg ? 0U : (uint16_t)batt_mv;
    g_pwr_boot_high_esr = 0U;
    if (use_5v_linreg) {
        HW_POWER_5VCTRL_CLR(BM_POWER_5VCTRL_ENABLE_DCDC);
    } else {
        HW_POWER_5VCTRL_SET(BM_POWER_5VCTRL_ENABLE_DCDC);
        if (portPowerHas5V()) g_pwr_5v_change_pending = 1U;
    }

    portDelayus(100);

    /* Keep threshold 0.79 V and PWDN_BATTBRNOUT=1 for USB-only recovery. */
    HW_POWER_BATTMONITOR_WR((HW_POWER_BATTMONITOR_RD() &
        ~(BM_POWER_BATTMONITOR_BRWNOUT_LVL | BM_POWER_BATTMONITOR_BRWNOUT_PWD)) |
        BM_POWER_BATTMONITOR_EN_BATADJ | BM_POWER_BATTMONITOR_PWDN_BATTBRNOUT);

    /* Charger starts powered down in all configurations */
    g_chargeEnable = false;
    HW_POWER_CHARGE_CLR(BM_POWER_CHARGE_BATTCHRG_I |
                        BM_POWER_CHARGE_STOP_ILIMIT |
                        BM_POWER_CHARGE_CHRG_STS_OFF);
    HW_POWER_CHARGE_SET(BM_POWER_CHARGE_PWD_BATTCHRG |
                        BM_POWER_CHARGE_USE_EXTERN_R);


    portDelayus(600);

    /* Smoothly ramp VDDD in 25 mV steps and configure matching DCFUNCV operating points.
     * power_set_vddd_and_dcfuncv() sets DISABLE_FET safely on its first write and again at
     * the final target. Boot CPU is floor-capped at DIV>=2 (<=160 MHz), well inside 1375 mV
     * spec; portPowerCompleteBootWithBattery() ramps to 1450 mV after first frame if solid. */
    power_set_vddd_and_dcfuncv(power_profile_vddd_mv(
        init_prof == PWR_PERF_LOW ? PWR_PERF_LOW : PWR_PERF_MID));
    g_pwr_profile = init_prof;
    portDelayus(200);
    if (HW_POWER_VDDACTRL.B.TRG != POWER_VDDA_TRG_VAL) {
        HW_POWER_VDDACTRL_WR((HW_POWER_VDDACTRL_RD() & ~BM_POWER_VDDACTRL_TRG) | BF_POWER_VDDACTRL_TRG(POWER_VDDA_TRG_VAL));
        portDelayus(200);
    }
    if (HW_POWER_VDDIOCTRL.B.TRG != POWER_VDDIO_TRG_VAL) {
        HW_POWER_VDDIOCTRL_WR((HW_POWER_VDDIOCTRL_RD() & ~BM_POWER_VDDIOCTRL_TRG) | BF_POWER_VDDIOCTRL_TRG(POWER_VDDIO_TRG_VAL));
        portDelayus(200);
    }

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
    for (uint32_t n = HW_IRQ_BATT_BRNOUT; n <= HW_IRQ_VDD18_BRNOUT; ++n) portEnableIRQ(n, true);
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
        *vddd = bo_count[1];
    }
    if (vddio != NULL) {
        *vddio = bo_count[2];
    }
    if (vdda != NULL) {
        *vdda = bo_count[3];
    }
    if (batt != NULL) {
        *batt = bo_count[0];
    }
}

void portPowerCompleteBootWithBattery(uint32_t batt_mv)
{
    if (g_pwr_shutting_down != 0U) return;
    power_sample_vbus(batt_mv);
    bool on_5v = portPowerOn5VSupply();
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

    if (!power_apply_profile(target) && !on_5v && target == PWR_PERF_HIGH) {
        /* Raising VDDD 1375->1450 mV tripped BO or clock failed: stay safely in MID. */
        g_pwr_bo_locked_on_batt = 1U;
        (void)power_apply_profile(PWR_PERF_MID);
    }
    /* Always release the one-shot boot floor; any real VDDD or DC_OK deficit
     * is enforced via the recoverable power/brownout floor instead of
     * permanently stranding the CPU at DIV>=2 until reboot. */
    if (g_pwr_vddd_target_mv < power_profile_vddd_mv(g_pwr_profile)) {
        (void)clkctrl_set_power_floor(2U);
    } else if (!on_5v && !HW_POWER_STS.B.DC_OK) {
        clkctrl_set_brownout_floor_isr(2U);
        if (g_pwr_bo_cooldown_100ms < 10U) g_pwr_bo_cooldown_100ms = 10U;
    }
    clkctrl_set_boot_floor(1U);
    if (!g_pwr_bo_seq && batt_mv >= POWER_BATT_UP_MID_MV) {
        g_pwr_boot_high_esr = 0U;
    }
    power_arm_healthy_bo_irqs(on_5v, batt_mv);
}

/* This monitor also runs during a shutdown owned by the LLAPI/keys task.
 * It latches critical intent; the current bounded owner observes it at its
 * next stage. No second FTL operation or irreversible concurrent cut. */
static void power_monitor_critical(bool on_5v)
{
    uint32_t batt_mv = portGetBatterVoltage_mv();
    const uint32_t rail_bo = BM_POWER_STS_VDDD_BO | BM_POWER_STS_VDDA_BO |
                             BM_POWER_STS_VDDIO_BO;
    uint32_t sts = HW_POWER_STS_RD();
    bool rail_bad = (sts & rail_bo) != 0U;
    /* Check a low cached sample even at HIGH/MID with no brownout IRQ. */
    if ((!on_5v || rail_bad) &&
        (rail_bad || g_pwr_bo_cooldown_100ms > 0U ||
         g_pwr_profile == PWR_PERF_LOW || g_pwr_boot_high_esr != 0U ||
         (sts & BM_POWER_STS_BATT_BO) ||
         (batt_mv >= POWER_BATT_PRESENT_MIN_MV && batt_mv < POWER_BATT_DOWN_MID_MV))) {
        batt_mv = portLRADCConvCh(7, 1) ? portGetBatterVoltage_mv() : 0U;
        sts = HW_POWER_STS_RD();
        bool present = batt_mv >= POWER_BATT_PRESENT_MIN_MV;
        bool critical = !on_5v && (present ?
            (batt_mv < POWER_BATT_CRITICAL_MV ||
             ((sts & BM_POWER_STS_BATT_BO) && batt_mv < POWER_BATT_BO_SHUTDOWN_MV) ||
             (g_pwr_bo_recent_events >= 3U && batt_mv < POWER_BATT_BO_SHUTDOWN_MV)) :
            ((sts & BM_POWER_STS_BATT_BO) && !portPowerHas5V()));
        /* Persistently failing core rails are critical even on external 5V. */
        critical |= (sts & rail_bo) != 0U &&
            (g_pwr_bo_recent_events + (g_pwr_bo_seq - g_pwr_bo_seen_seq)) >= 3U;
        if (critical) {
            if (g_pwr_crit_bo_streak < 3U) ++g_pwr_crit_bo_streak;
            if (g_pwr_crit_bo_streak >= 3U) portBoardPowerOff();
            return;
        }
    }
    g_pwr_crit_bo_streak = 0U;
}

bool portPowerService100ms(void)
{
    static uint8_t vbus_low_skip;
    uint32_t batt_mv_hint = portGetBatterVoltage_mv();
    bool was_confirmed = g_pwr_using_5v_rail && power_on_5v_supply(batt_mv_hint);
    /* Decimate ch5 polling to 1 Hz on aged boards with stuck 07H comparator bits
     * once VBUS is already confirmed LOW with no 5V IRQ or active USB session. */
    bool decimate_vbus = g_pwr_vbus == VBUS_LOW && !g_pwr_5v_change_pending &&
                         !g_pwr_using_5v_rail && !usb_service_is_active() &&
                         !power_data_owned();
    if (!decimate_vbus || ++vbus_low_skip >= 10U) {
        vbus_low_skip = 0U;
        power_sample_vbus(batt_mv_hint);
    }
    if (g_pwr_shutting_down != 0U) {
        power_monitor_critical(portPowerBatterySupported());
        return false;
    }
    bool changed = false;
    const bool was_5v = g_pwr_using_5v_rail != 0U;
    bool want_5v = power_select_5v_rail(batt_mv_hint);
    if (g_pwr_5v_change_pending != 0U || want_5v != was_5v ||
        (want_5v && !was_confirmed && power_on_5v_supply(batt_mv_hint))) {
        /* ADC sampled before masking; a disconnect IRQ invalidates old
         * evidence. Recheck rail selection with IRQs masked, not an ADC. */
        /* Lower the CPU before moving it to the offset linear rail. If
         * the divider handshake fails, keep the existing source. */
        if (want_5v && g_pwr_profile == PWR_PERF_HIGH &&
            !power_apply_profile(PWR_PERF_MID)) return false;
        uint32_t irq_state = board_disable_irqs();
        g_pwr_5v_change_pending = 0U;
        want_5v = power_select_5v_rail(batt_mv_hint);
        if (want_5v && g_pwr_profile == PWR_PERF_HIGH) {
            g_pwr_5v_change_pending = 1;
            board_restore_irqs(irq_state);
            return false;
        }
        g_pwr_using_5v_rail = want_5v;
        power_vddd_path(batt_mv_hint, 800U + HW_POWER_VDDDCTRL.B.TRG * 25U);
        if (want_5v) {
            HW_POWER_5VCTRL_CLR(BM_POWER_5VCTRL_ENABLE_DCDC);
        } else {
            HW_POWER_5VCTRL_SET(BM_POWER_5VCTRL_ENABLE_DCDC);
        }
        board_restore_irqs(irq_state);

        bool confirmed = portPowerOn5VSupply();
        if (confirmed && (!was_5v || !was_confirmed)) {
            g_pwr_bo_locked_on_batt = 0U;
            g_pwr_boot_high_esr = 0U;
            g_pwr_bo_recent_events = 0U;
            g_pwr_crit_bo_streak = 0U;
            g_pwr_bo_cooldown_100ms = 0U;
            clkctrl_clear_brownout_floor();
            changed |= power_apply_profile(PWR_PERF_MID);
            power_arm_healthy_bo_irqs(true, portGetBatterVoltage_mv());
        } else if (was_5v && !want_5v) {
            uint32_t batt_mv = portLRADCConvCh(7, 1) ? portGetBatterVoltage_mv() : 0U;
            changed |= power_apply_profile(power_select_batt_profile(false, batt_mv));
            if (g_pwr_bo_cooldown_100ms < 10U) g_pwr_bo_cooldown_100ms = 10U;
            power_arm_healthy_bo_irqs(false, batt_mv);
            changed = true;
        }
        if (portPowerHas5V()) usb_service_notify_5v(true);
    }

    /* Repair a missed detach only after repeated low evidence or loss
     * of both usable hints, and never over a working B-session link. A stuck digital comparator cannot keep a stale session alive.
     * The USB service performs normal detach; an explicit MSC/EDB owner is
     * not implicitly released or returned to System. */
    static uint8_t missed_detach;
    if (usb_service_is_active() && power_data_owned() &&
        (g_pwr_vbus == VBUS_LOW || ((g_pwr_vbus & 3U) == VBUS_UNKNOWN && !power_raw_5v())) &&
        !usb_service_link_present()) {
        uint8_t detach_limit = power_raw_5v() ? 20U : 3U;
        if (++missed_detach >= detach_limit) {
            missed_detach = 0;
            usb_service_notify_5v(false);
        }
    } else missed_detach = 0U;

    bool on_5v = portPowerOn5VSupply();
    /* Preserve an independently established source through an isolated DC_OK
     * dip, but do not run at its normal rate until the rail settles. Reuse
     * the existing temporary BO divider and recovery timer. */
    if (power_hold_confirmed_5v() && !HW_POWER_STS.B.DC_OK) {
        clkctrl_set_brownout_floor_isr(2U);
        if (g_pwr_bo_cooldown_100ms < 2U) g_pwr_bo_cooldown_100ms = 2U;
    }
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
                changed |= power_apply_profile(PWR_PERF_MID);
            } else if (g_pwr_profile == PWR_PERF_MID) {
                changed |= power_apply_profile(PWR_PERF_LOW);
            }
        }
        changed = true;
    }

    power_monitor_critical(portPowerBatterySupported());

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
    /* USB boot without cells: a later fresh battery measurement can prepare
     * unplug handoff. An ADC timeout must not undo a known-good policy. */
    if (batt_mv >= POWER_BATT_PRESENT_MIN_MV &&
        (HW_POWER_5VCTRL_RD() & (BM_POWER_5VCTRL_DCDC_XFER | BM_POWER_5VCTRL_VBUSVALID_5VDETECT)) ==
            BM_POWER_5VCTRL_VBUSVALID_5VDETECT) power_prepare_handoff(true);
    if (portPowerOn5VSupply()) {
        g_pwr_bo_locked_on_batt = 0U;
        g_pwr_bo_recover_secs = 0U;
        g_pwr_batt_miss_streak = 0U;
        return power_apply_profile(PWR_PERF_MID);
    }

    if (batt_mv < POWER_BATT_PRESENT_MIN_MV) {
        g_pwr_bo_recover_secs = 0U;
        if (g_pwr_batt_miss_streak < 3U && ++g_pwr_batt_miss_streak < 3U) {
            return false;
        }
        return power_apply_profile(PWR_PERF_LOW);
    }
    g_pwr_batt_miss_streak = 0U;

    if (g_pwr_bo_locked_on_batt != 0U) {
        if (batt_mv >= POWER_BATT_UP_HIGH_MV &&
            g_pwr_bo_cooldown_100ms == 0U &&
            g_pwr_bo_seq == g_pwr_bo_seen_seq) {
            if (++g_pwr_bo_recover_secs >= 30U) {
                g_pwr_bo_locked_on_batt = 0U;
                g_pwr_bo_recover_secs = 0U;
            }
        } else {
            g_pwr_bo_recover_secs = 0U;
        }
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

    if (next == PWR_PERF_HIGH &&
        (g_pwr_using_5v_rail || batt_mv >= POWER_VDDD_HIGH_MV + 100U)) next = PWR_PERF_MID;
    bool changed = power_apply_profile(next);
    if (g_pwr_bo_cooldown_100ms == 0U) {
        power_arm_healthy_bo_irqs(false, batt_mv);
    }
    return changed;
}
