#include <stdbool.h>
#include <stdint.h>

#include "regs.h"
#include "regsclkctrl.h"
#include "regsuartdbg.h"

#include "uart_up.h"
#include "stmp_uartdbg.h"

#define UARTDBG_DEFAULT_BAUD        115200U
#define UARTDBG_XTAL_CLK_HZ         24000000U
#define UARTDBG_BUSY_TIMEOUT_LOOPS  100000U

static void uartdbg_wait_not_busy(void)
{
    uint32_t timeout = UARTDBG_BUSY_TIMEOUT_LOOPS;

    while (HW_UARTDBGFR.B.BUSY != 0U) {
        if (--timeout == 0U) {
            break;
        }
    }
}

void uartdbg_init(void)
{
    /* Ensure UART clock is running */
    BF_CLR(CLKCTRL_XTAL, UART_CLK_GATE);

    uint32_t div_uart = BF_RD(CLKCTRL_XTAL, DIV_UART);
    if (div_uart == 0U) {
        BF_WR(CLKCTRL_XTAL, DIV_UART, 1U);
        div_uart = 1U;
    }

    bool already_enabled = (HW_UARTDBGCR.B.UARTEN != 0U) &&
                           ((HW_UARTDBGIBRD.B.BAUD_DIVINT != 0U) ||
                            (HW_UARTDBGFBRD.B.BAUD_DIVFRAC != 0U));

    if (already_enabled) {
        /* Preserve ROM-configured baud rate; only enable TX/FIFO if needed. */
        if (HW_UARTDBGLCR_H.B.FEN == 0U) {
            uartdbg_wait_not_busy();
            uint32_t cr = HW_UARTDBGCR_RD();
            HW_UARTDBGCR_WR(cr & ~BM_UARTDBGCR_UARTEN);
            HW_UARTDBGLCR_H_SET(BM_UARTDBGLCR_H_FEN);
            HW_UARTDBGCR_WR(cr | BM_UARTDBGCR_UARTEN | BM_UARTDBGCR_TXE);
        } else if (HW_UARTDBGCR.B.TXE == 0U) {
            HW_UARTDBGCR_SET(BM_UARTDBGCR_TXE);
        }
        return;
    }

    /* UARTDBG is disabled (or unconfigured): set up 115200 8N1 with FIFO enabled. */
    uartdbg_wait_not_busy();
    HW_UARTDBGCR_WR(0U);

    /* Clear any stale receive errors and pending interrupts. */
    HW_UARTDBGRSR_ECR_WR(0U);
    HW_UARTDBGICR_WR(0x7FFU);

    /* PL011 divisor scaled by 64: (UARTCLK * 4 + baud / 2) / baud */
    uint32_t uart_clk = UARTDBG_XTAL_CLK_HZ / div_uart;
    uint32_t div64 = (uart_clk * 4U + (UARTDBG_DEFAULT_BAUD / 2U)) / UARTDBG_DEFAULT_BAUD;
    uint32_t ibrd = div64 >> 6;
    uint32_t fbrd = div64 & 0x3FU;
    if (ibrd == 0U) {
        ibrd = 1U;
    }

    HW_UARTDBGIBRD_WR(BF_UARTDBGIBRD_BAUD_DIVINT(ibrd));
    HW_UARTDBGFBRD_WR(BF_UARTDBGFBRD_BAUD_DIVFRAC(fbrd));

    /* 8 data bits (WLEN=3), 1 stop bit, no parity, FIFO enabled. */
    HW_UARTDBGLCR_H_WR(BF_UARTDBGLCR_H_WLEN(3U) | BM_UARTDBGLCR_H_FEN);

    /* Enable UART, TX, and RX. */
    HW_UARTDBGCR_WR(BM_UARTDBGCR_UARTEN | BM_UARTDBGCR_TXE | BM_UARTDBGCR_RXE);
}

unsigned int is_uartdbg_busy(void)
{
    return BF_RD(UARTDBGFR, BUSY);
}

void uartdbg_putc(unsigned char c)
{
    if (HW_CLKCTRL_XTAL.B.UART_CLK_GATE != 0U) {
        return;
    }
    if ((HW_UARTDBGCR.B.UARTEN == 0U) || (HW_UARTDBGCR.B.TXE == 0U)) {
        return;
    }

    /* Non-blocking TX: never stall boot or services waiting on an unplugged debug UART.
     * Diagnostics remain captured in log_buf (stub.c) for USB CDC inspection. */
    if (HW_UARTDBGFR.B.TXFF != 0U) {
        return;
    }

    HW_UARTDBGDR_WR((reg32_t)c);
}

void uart_putc(unsigned char c)
{
    uartdbg_putc(c);
}
