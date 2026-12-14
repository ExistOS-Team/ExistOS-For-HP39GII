#ifndef _BOOT_MANAGER_H_
#define _BOOT_MANAGER_H_

#include "SystemConfig.h"

/* Assembly startup and exception vector entry points (boot_asm.S) */
void _init(void);
void _boot(void);
void arm_vector_und(void);
void arm_vector_swi(void);
void arm_vector_pab(void);
void arm_vector_dab(void);
void arm_vector_irq(void);
void arm_vector_fiq(void);
void arm_restore_context(void);

/* C startup entry called from _boot */
void _startup(void);

/* Persistent boot counter in .init */
extern int bootTimes;
int boot_get_reboot_count(void);

/* Fallback 8-byte aligned mode stack addresses if not supplied by SystemConfig.h */
#ifndef ABT_STACK_ADDR
#define ABT_STACK_ADDR 0x00080000
#endif

#ifndef UND_STACK_ADDR
#define UND_STACK_ADDR (ABT_STACK_ADDR - 0x400)
#endif

#ifndef FIQ_STACK_ADDR
#define FIQ_STACK_ADDR (UND_STACK_ADDR - 0x400)
#endif

#ifndef IRQ_STACK_ADDR
#define IRQ_STACK_ADDR (FIQ_STACK_ADDR - 0x200)
#endif

#ifndef SVC_STACK_ADDR
#define SVC_STACK_ADDR (IRQ_STACK_ADDR - 0x800)
#endif

#ifndef SYS_STACK_ADDR
#define SYS_STACK_ADDR (SVC_STACK_ADDR - 0x800)
#endif

#endif /* _BOOT_MANAGER_H_ */
