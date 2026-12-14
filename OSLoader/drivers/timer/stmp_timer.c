#include <stdbool.h>
#include <stdint.h>

#include "hw_irq.h"
#include "timer_up.h"
#include "interrupt_up.h"

#include "regsclkctrl.h"
#include "regstimrot.h"

#define TIMROT_NUM_TIMERS           4
#define TIMROT_RESET_TIMEOUT_LOOPS  100000U

static uint32_t timerReloadVal[TIMROT_NUM_TIMERS] = {1U, 1U, 1U, 1U};

static const unsigned int timerIrqMap[TIMROT_NUM_TIMERS] = {
    HW_IRQ_TIMER0,
    HW_IRQ_TIMER1,
    HW_IRQ_TIMER2,
    HW_IRQ_TIMER3
};

void portTimerInit(void)
{
    uint32_t timeout;

    BF_CLR(CLKCTRL_XTAL, TIMROT_CLK32K_GATE);

    BF_CLR(TIMROT_ROTCTRL, SFTRST);
    BF_CLR(TIMROT_ROTCTRL, CLKGATE);

    BF_SET(TIMROT_ROTCTRL, SFTRST);
    timeout = TIMROT_RESET_TIMEOUT_LOOPS;
    while (BF_RD(TIMROT_ROTCTRL, CLKGATE) == 0U) {
        if (--timeout == 0U) {
            break;
        }
    }

    BF_CLR(TIMROT_ROTCTRL, SFTRST);
    BF_CLR(TIMROT_ROTCTRL, CLKGATE);

    for (int i = 0; i < 3; i++) {
        BF_WRn(TIMROT_TIMCTRLn, i, SELECT, BV_TIMROT_TIMCTRLn_SELECT__32KHZ_XTAL);
        BF_WRn(TIMROT_TIMCTRLn, i, PRESCALE, BV_TIMROT_TIMCTRLn_PRESCALE__DIV_BY_1);
    }
    BF_WR(TIMROT_TIMCTRL3, SELECT, BV_TIMROT_TIMCTRL3_SELECT__32KHZ_XTAL);
    BF_WR(TIMROT_TIMCTRL3, PRESCALE, BV_TIMROT_TIMCTRL3_PRESCALE__DIV_BY_1);
}

void portAckTimerIRQ(void)
{
    BF_CLRn(TIMROT_TIMCTRLn, 0, IRQ);
    up_TimerTick();
}

bool portEnableTimerIRQ(int timer, bool enable)
{
    if ((timer < 0) || (timer >= TIMROT_NUM_TIMERS)) {
        return false;
    }

    if (timer == 3) {
        BF_CLR(TIMROT_TIMCTRL3, IRQ);
        BF_CS1(TIMROT_TIMCTRL3, IRQ_EN, enable ? 1U : 0U);
    } else {
        BF_CLRn(TIMROT_TIMCTRLn, timer, IRQ);
        BF_CS1n(TIMROT_TIMCTRLn, timer, IRQ_EN, enable ? 1U : 0U);
    }

    portEnableIRQ(timerIrqMap[timer], enable ? 1U : 0U);
    return true;
}

bool portEnableTimer(int timer, bool enable)
{
    if ((timer < 0) || (timer >= TIMROT_NUM_TIMERS)) {
        return false;
    }

    if (timer == 3) {
        if (enable) {
            /* Per STMP3770 TIMROT spec, set RELOAD and UPDATE before writing FIXED_COUNT. */
            BF_CLR(TIMROT_TIMCTRL3, IRQ);
            BF_WR(TIMROT_TIMCTRL3, SELECT, BV_TIMROT_TIMCTRL3_SELECT__32KHZ_XTAL);
            HW_TIMROT_TIMCTRL3_SET(BM_TIMROT_TIMCTRL3_RELOAD | BM_TIMROT_TIMCTRL3_UPDATE);
            HW_TIMROT_TIMCOUNT3_WR(BF_TIMROT_TIMCOUNT3_HIGH_FIXED_COUNT(timerReloadVal[3]));
        } else {
            HW_TIMROT_TIMCTRL3_CLR(BM_TIMROT_TIMCTRL3_RELOAD |
                                   BM_TIMROT_TIMCTRL3_UPDATE |
                                   BM_TIMROT_TIMCTRL3_IRQ);
            BF_WR(TIMROT_TIMCTRL3, SELECT, BV_TIMROT_TIMCTRL3_SELECT__NEVER_TICK);
            HW_TIMROT_TIMCOUNT3_WR(0U);
        }
    } else {
        if (enable) {
            /* Per STMP3770 TIMROT spec, set RELOAD and UPDATE before writing FIXED_COUNT. */
            BF_CLRn(TIMROT_TIMCTRLn, timer, IRQ);
            BF_WRn(TIMROT_TIMCTRLn, timer, SELECT, BV_TIMROT_TIMCTRLn_SELECT__32KHZ_XTAL);
            HW_TIMROT_TIMCTRLn_SET(timer, BM_TIMROT_TIMCTRLn_RELOAD | BM_TIMROT_TIMCTRLn_UPDATE);
            HW_TIMROT_TIMCOUNTn_WR(timer, BF_TIMROT_TIMCOUNTn_FIXED_COUNT(timerReloadVal[timer]));
        } else {
            HW_TIMROT_TIMCTRLn_CLR(timer, BM_TIMROT_TIMCTRLn_RELOAD |
                                          BM_TIMROT_TIMCTRLn_UPDATE |
                                          BM_TIMROT_TIMCTRLn_IRQ);
            BF_WRn(TIMROT_TIMCTRLn, timer, SELECT, BV_TIMROT_TIMCTRLn_SELECT__NEVER_TICK);
            HW_TIMROT_TIMCOUNTn_WR(timer, 0U);
        }
    }

    return true;
}

bool portSetTimerPeriod(int timer, unsigned int us)
{
    if ((timer < 0) || (timer >= TIMROT_NUM_TIMERS)) {
        return false;
    }

    uint64_t ticks = ((uint64_t)us * 32768ULL + 500000ULL) / 1000000ULL;
    uint64_t reload = (ticks > 0ULL) ? (ticks - 1ULL) : 0ULL;

    if (reload < 1ULL) {
        reload = 1ULL;
    } else if (reload > 0xFFFFULL) {
        reload = 0xFFFFULL;
    }

    timerReloadVal[timer] = (uint32_t)reload;
    return true;
}

int portGetTimerNum(void)
{
    return TIMROT_NUM_TIMERS;
}

int portGetTimer(void)
{
    return 0;
}
