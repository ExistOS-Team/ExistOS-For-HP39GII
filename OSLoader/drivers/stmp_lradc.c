#include <stdint.h>
#include <stdbool.h>

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#include "hw_irq.h"
#include "regslradc.h"
#include "../debug.h"

#include "interrupt_up.h"
#include "board_up.h"

#define LRADC_NUM_CHANNELS        (8U)
#define LRADC_SFTRST_TIMEOUT      (100000U)
#define LRADC_CONV_TIMEOUT_US     (5000U)
#define LRADC_MAX_SAMPLES         (1024U)
#define LRADC_MUTEX_TIMEOUT_MS    (50U)

static StaticSemaphore_t g_lradc_mutex_buf;
static SemaphoreHandle_t g_lradc_mutex = NULL;

static volatile uint32_t g_lradc_last_val[LRADC_NUM_CHANNELS] = {0};
static volatile uint32_t g_lradc_irq_cnt[LRADC_NUM_CHANNELS] = {0};

static uint32_t __attribute__((target("arm"), noinline)) lradc_read_cpsr(void)
{
    uint32_t cpsr;
    __asm volatile("mrs %0, cpsr" : "=r"(cpsr));
    return cpsr;
}

void portLRADC_init(void)
{
    uint32_t timeout = LRADC_SFTRST_TIMEOUT;

    /* Reset and un-gate LRADC block before configuring channels */
    BF_CLR(LRADC_CTRL0, SFTRST);
    BF_CLR(LRADC_CTRL0, CLKGATE);

    BF_SET(LRADC_CTRL0, SFTRST);
    while ((BF_RD(LRADC_CTRL0, CLKGATE) == 0U) && (--timeout > 0U)) {
        ;
    }

    BF_CLR(LRADC_CTRL0, SFTRST);
    BF_CLR(LRADC_CTRL0, CLKGATE);

    if (g_lradc_mutex == NULL) {
        g_lradc_mutex = xSemaphoreCreateMutexStatic(&g_lradc_mutex_buf);
    }

    HW_LRADC_CONVERSION.B.AUTOMATIC = 1;

    INFO("LRADC_STATUS:%08x\n", HW_LRADC_STATUS_RD());

    HW_LRADC_CTRL4.B.LRADC5SELECT = BV_LRADC_CTRL4_LRADC7SELECT__CHANNEL15; /* VDD5V */

    HW_LRADC_CTRL2.B.TEMPSENSE_PWD = 0;

    HW_LRADC_CTRL4.B.LRADC4SELECT = BV_LRADC_CTRL4_LRADC7SELECT__CHANNEL9;
    HW_LRADC_CTRL4.B.LRADC3SELECT = BV_LRADC_CTRL4_LRADC7SELECT__CHANNEL8;
    HW_LRADC_CTRL4.B.LRADC2SELECT = BV_LRADC_CTRL4_LRADC7SELECT__CHANNEL14;
}

void portLRADCEnable(bool enable, uint32_t ch)
{
    if (ch >= LRADC_NUM_CHANNELS) {
        return;
    }

    INFO("Enable LRADC:%lu,%d\n", (unsigned long)ch, (int)enable);

    if (enable) {
        HW_LRADC_CTRL1_CLR(1U << ch);
        HW_LRADC_CTRL1_SET((1U << 16) << ch);
        portEnableIRQ(HW_IRQ_LRADC_CH0 + ch, true);
    } else {
        portEnableIRQ(HW_IRQ_LRADC_CH0 + ch, false);
        HW_LRADC_CTRL1_CLR((1U << 16) << ch);
        HW_LRADC_CTRL1_CLR(1U << ch);
    }
}

uint32_t portLRADCConvCh(uint32_t ch, uint32_t samples)
{
    if (ch >= LRADC_NUM_CHANNELS || samples == 0U) {
        return 0U;
    }
    if (samples > LRADC_MAX_SAMPLES) {
        samples = LRADC_MAX_SAMPLES;
    }

    bool use_mutex = false;
    if ((g_lradc_mutex != NULL) &&
        (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) &&
        (xTaskGetCurrentTaskHandle() != NULL)) {
        uint32_t cpsr = lradc_read_cpsr();
        uint32_t mode = cpsr & 0x1FU;
        if ((mode == 0x1FU || mode == 0x10U) && ((cpsr & 0x80U) == 0U)) {
            use_mutex = true;
        }
    }

    if (use_mutex) {
        if (xSemaphoreTake(g_lradc_mutex, pdMS_TO_TICKS(LRADC_MUTEX_TIMEOUT_MS)) != pdTRUE) {
            return 0U;
        }
    }

    uint32_t acc_val = 0;
    uint32_t completed = 0;

    for (uint32_t i = 0; i < samples; i++) {
        /* Clear result, toggle, and configure single-sample mode (ACCUMULATE=0, NUM_SAMPLES=0) */
        HW_LRADC_CHn_CLR(ch, BM_LRADC_CHn_VALUE |
                             BM_LRADC_CHn_NUM_SAMPLES |
                             BM_LRADC_CHn_ACCUMULATE |
                             BM_LRADC_CHn_TOGGLE);
        HW_LRADC_CTRL1_CLR(1U << ch);

        /* Atomically schedule only this channel without disturbing other SCHEDULE bits */
        HW_LRADC_CTRL0_SET(1U << ch);

        uint32_t start_us = portBoardGetTime_us();
        bool timed_out = false;
        while (BF_RDn(LRADC_CHn, ch, TOGGLE) == 0U) {
            if ((uint32_t)(portBoardGetTime_us() - start_us) >= LRADC_CONV_TIMEOUT_US) {
                timed_out = true;
                break;
            }
        }
        if (timed_out) {
            break;
        }

        acc_val += BF_RDn(LRADC_CHn, ch, VALUE);
        completed++;
    }

    if (use_mutex) {
        (void)xSemaphoreGive(g_lradc_mutex);
    }

    return (completed > 0U) ? (acc_val / completed) : 0U;
}

void port_LRADC_IRQ(uint32_t ch)
{
    if (ch >= LRADC_NUM_CHANNELS) {
        return;
    }

    g_lradc_last_val[ch] = BF_RDn(LRADC_CHn, ch, VALUE);
    g_lradc_irq_cnt[ch]++;
    HW_LRADC_CTRL1_CLR(1U << ch);
}
