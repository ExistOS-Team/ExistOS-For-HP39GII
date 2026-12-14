#include "interrupt_up.h"
#include "regs.h"
#include "hw_irq.h"
#include "regsicoll.h"
#include <stdint.h>

#define ICOLL_RESET_TIMEOUT_LOOPS  100000U

void portIRQCtrlInit(void)
{
    uint32_t timeout;

    BF_CLR(ICOLL_CTRL, SFTRST);
    BF_CLR(ICOLL_CTRL, CLKGATE);
    BF_SET(ICOLL_CTRL, SFTRST);

    timeout = ICOLL_RESET_TIMEOUT_LOOPS;
    while (!BF_RD(ICOLL_CTRL, CLKGATE)) {
        if (--timeout == 0U) {
            break;
        }
    }

    BF_CLR(ICOLL_CTRL, SFTRST);
    BF_CLR(ICOLL_CTRL, CLKGATE);

    HW_ICOLL_CTRL_CLR(BM_ICOLL_CTRL_BYPASS_FSM |
                      BM_ICOLL_CTRL_NO_NESTING |
                      BM_ICOLL_CTRL_ARM_RSE_MODE);

    HW_ICOLL_CTRL_SET(BM_ICOLL_CTRL_FIQ_FINAL_ENABLE |
                      BM_ICOLL_CTRL_IRQ_FINAL_ENABLE |
                      BM_ICOLL_CTRL_ARM_RSE_MODE |
                      BM_ICOLL_CTRL_NO_NESTING);

    BF_CS1(ICOLL_VBASE, TABLE_ADDRESS, 0);
    BW_ICOLL_CTRL_VECTOR_PITCH(BV_ICOLL_CTRL_VECTOR_PITCH__DEFAULT_BY4);
}

void portAckIRQ(IRQNumber IRQNum)
{
    (void)IRQNum;

    uint32_t vec = HW_ICOLL_STAT.B.VECTOR_NUMBER;
    uint32_t level = 0U;

    if (vec <= MAX_IRQ_NUM) {
        uint32_t prio_reg = HW_ICOLL_PRIORITYn_RD(vec / 4U);
        level = (prio_reg >> (8U * (vec % 4U))) & 0x03U;
    }

    uint32_t ack_mask = (level <= 3U) ? (1U << level) : 1U;
    HW_ICOLL_LEVELACK_WR(BF_ICOLL_LEVELACK_IRQLEVELACK(ack_mask));
}

void portEnableIRQ(unsigned int IRQNum, unsigned int enable)
{
    if (IRQNum > MAX_IRQ_NUM) {
        return;
    }

    uint32_t reg_idx = IRQNum / 4U;
    uint32_t mask = 0x4U << ((IRQNum % 4U) * 8U);

    if (enable) {
        HW_ICOLL_PRIORITYn_SET(reg_idx, mask);
    } else {
        HW_ICOLL_PRIORITYn_CLR(reg_idx, mask);
    }
}
