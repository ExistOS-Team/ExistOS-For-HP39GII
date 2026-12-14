#include "uart_up.h"

extern void uartdbg_init(void);

void uartInit(void)
{
    uartdbg_init();
}
