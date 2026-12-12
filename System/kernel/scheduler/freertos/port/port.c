/*
 * FreeRTOS Kernel V10.4.3 LTS Patch 2 — ExistOS User-Mode ARM926EJ-S Port
 */

#include <stdlib.h>
#include <stdint.h>

#include "FreeRTOS.h"
#include "task.h"

#define portINITIAL_SPSR                ( ( StackType_t ) 0x10U ) /* User mode, ARM mode, interrupts enabled. */
#define portTHUMB_MODE_BIT              ( ( StackType_t ) 0x20U )
#define portINSTRUCTION_SIZE            ( ( StackType_t ) 4U )
#define portNO_CRITICAL_SECTION_NESTING ( ( StackType_t ) 0U )

static void prvSetupTimerInterrupt( void );
extern void vPortISRStartFirstTask( void );

StackType_t *pxPortInitialiseStack( StackType_t *pxTopOfStack, TaskFunction_t pxCode, void *pvParameters )
{
    StackType_t *pxOriginalTOS;

    /* Enforce ARM AAPCS 8-byte stack alignment */
    pxOriginalTOS = ( StackType_t * ) ( ( ( uintptr_t ) pxTopOfStack ) & ~( ( uintptr_t ) 7U ) );
    pxTopOfStack = pxOriginalTOS;

    /* Frame matches SysIRQ.c / vPortISRStartFirstTask (18 words = 72 bytes):
     *   [0]      ulCriticalNesting
     *   [1]      SPSR
     *   [2..16]  R0..R14
     *   [17]     ret_PC (pxCode + 4, restored via SUBS PC, LR, #4)
     */
    pxTopOfStack--;
    *pxTopOfStack = ( StackType_t ) ( ( ( uint32_t ) pxCode & ~1UL ) + portINSTRUCTION_SIZE ); /* ret_PC */
    pxTopOfStack--;

    *pxTopOfStack = ( StackType_t ) 0x14141414UL; /* R14 */
    pxTopOfStack--;
    *pxTopOfStack = ( StackType_t ) pxOriginalTOS; /* R13 (SP) */
    pxTopOfStack--;
    *pxTopOfStack = ( StackType_t ) 0x12121212UL; /* R12 */
    pxTopOfStack--;
    *pxTopOfStack = ( StackType_t ) 0x11111111UL; /* R11 */
    pxTopOfStack--;
    *pxTopOfStack = ( StackType_t ) 0x10101010UL; /* R10 */
    pxTopOfStack--;
    *pxTopOfStack = ( StackType_t ) 0x09090909UL; /* R9 */
    pxTopOfStack--;
    *pxTopOfStack = ( StackType_t ) 0x08080808UL; /* R8 */
    pxTopOfStack--;
    *pxTopOfStack = ( StackType_t ) 0x07070707UL; /* R7 */
    pxTopOfStack--;
    *pxTopOfStack = ( StackType_t ) 0x06060606UL; /* R6 */
    pxTopOfStack--;
    *pxTopOfStack = ( StackType_t ) 0x05050505UL; /* R5 */
    pxTopOfStack--;
    *pxTopOfStack = ( StackType_t ) 0x04040404UL; /* R4 */
    pxTopOfStack--;
    *pxTopOfStack = ( StackType_t ) 0x03030303UL; /* R3 */
    pxTopOfStack--;
    *pxTopOfStack = ( StackType_t ) 0x02020202UL; /* R2 */
    pxTopOfStack--;
    *pxTopOfStack = ( StackType_t ) 0x01010101UL; /* R1 */
    pxTopOfStack--;
    *pxTopOfStack = ( StackType_t ) pvParameters;  /* R0 */

    pxTopOfStack--;
    *pxTopOfStack = portINITIAL_SPSR;
    if( ( ( uint32_t ) pxCode & 0x01UL ) != 0x00UL )
    {
        *pxTopOfStack |= portTHUMB_MODE_BIT;
    }

    pxTopOfStack--;
    *pxTopOfStack = portNO_CRITICAL_SECTION_NESTING;

    return pxTopOfStack;
}

BaseType_t xPortStartScheduler( void )
{
    prvSetupTimerInterrupt();
    vPortISRStartFirstTask();
    return 0;
}

void vPortEndScheduler( void )
{
}

static void prvSetupTimerInterrupt( void )
{
}
