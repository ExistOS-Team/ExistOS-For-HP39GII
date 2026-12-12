/*
 * FreeRTOS Kernel V10.3.1
 * Copyright (C) 2020 Amazon.com, Inc. or its affiliates.  All Rights Reserved.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy of
 * this software and associated documentation files (the "Software"), to deal in
 * the Software without restriction, including without limitation the rights to
 * use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of
 * the Software, and to permit persons to whom the Software is furnished to do so,
 * subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS
 * FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
 * COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER
 * IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
 * CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 *
 * http://www.FreeRTOS.org
 * http://aws.amazon.com/freertos
 *
 * 1 tab == 4 spaces!
 */

/*-----------------------------------------------------------
 * Implementation of functions defined in portable.h for ARM926EJ-S.
 *----------------------------------------------------------*/

/* Library includes. */
#include "portmacro.h"

/* Scheduler includes. */
#include "FreeRTOS.h"
#include "task.h"

#include "timer_up.h"

/* Constants required to setup the initial stack. */
#define portINITIAL_SPSR            ( ( StackType_t ) ( 0x1FUL ) ) /* SYS mode, ARM mode, interrupts enabled. */
#define portTHUMB_MODE_BIT          ( ( StackType_t ) ( 0x20UL ) )
#define portINSTRUCTION_SIZE        ( ( StackType_t ) 4UL )

/* Constants required to handle critical sections. */
#define portNO_CRITICAL_NESTING     ( ( uint32_t ) 0UL )

#if ( portCONTEXT_REGS_IN_TCB == 1 )
_Static_assert( portCONTEXT_FRAME_SIZE == ( 18U * 4U * 4U ),
                "portCONTEXT_FRAME_SIZE must hold 4 x 18-word frames matching boot_asm.S" );
#endif

/*-----------------------------------------------------------*/

/*
 * Initialise the stack/context frame of a task to look exactly as if a call to
 * context save had been executed.
 */
#if ( portCONTEXT_REGS_IN_TCB == 1 )

StackType_t *pxPortInitialiseStack( StackType_t *pxREGSFrameStack, StackType_t *pxTopOfStack, TaskFunction_t pxCode, void *pvParameters )
{
    StackType_t xInitialSPSR = portINITIAL_SPSR;
    uint32_t ulCodeAddr = ( uint32_t ) pxCode;
    StackType_t *pxAlignedTOS = ( StackType_t * ) ( ( ( uint32_t ) pxTopOfStack ) & ~7UL );

    if( ( ulCodeAddr & 1UL ) != 0UL )
    {
        /* Thumb task entry: set T bit in SPSR and clear bit 0 of entry PC. */
        xInitialSPSR |= portTHUMB_MODE_BIT;
        ulCodeAddr &= ~1UL;
    }

    *pxREGSFrameStack = ( StackType_t ) portNO_CRITICAL_NESTING;
    pxREGSFrameStack++;
    *pxREGSFrameStack = xInitialSPSR;
    pxREGSFrameStack++;
    *pxREGSFrameStack = ( StackType_t ) pvParameters; /* R0 */
    pxREGSFrameStack++;
    *pxREGSFrameStack = ( StackType_t ) 0x01010101UL; /* R1 */
    pxREGSFrameStack++;
    *pxREGSFrameStack = ( StackType_t ) 0x02020202UL; /* R2 */
    pxREGSFrameStack++;
    *pxREGSFrameStack = ( StackType_t ) 0x03030303UL; /* R3 */
    pxREGSFrameStack++;
    *pxREGSFrameStack = ( StackType_t ) 0x04040404UL; /* R4 */
    pxREGSFrameStack++;
    *pxREGSFrameStack = ( StackType_t ) 0x05050505UL; /* R5 */
    pxREGSFrameStack++;
    *pxREGSFrameStack = ( StackType_t ) 0x06060606UL; /* R6 */
    pxREGSFrameStack++;
    *pxREGSFrameStack = ( StackType_t ) 0x07070707UL; /* R7 */
    pxREGSFrameStack++;
    *pxREGSFrameStack = ( StackType_t ) 0x08080808UL; /* R8 */
    pxREGSFrameStack++;
    *pxREGSFrameStack = ( StackType_t ) 0x09090909UL; /* R9 */
    pxREGSFrameStack++;
    *pxREGSFrameStack = ( StackType_t ) 0x10101010UL; /* R10 */
    pxREGSFrameStack++;
    *pxREGSFrameStack = ( StackType_t ) 0x11111111UL; /* R11 */
    pxREGSFrameStack++;
    *pxREGSFrameStack = ( StackType_t ) 0x12121212UL; /* R12 */
    pxREGSFrameStack++;
    *pxREGSFrameStack = ( StackType_t ) pxAlignedTOS; /* R13 (8-byte aligned) */
    pxREGSFrameStack++;
    *pxREGSFrameStack = ( StackType_t ) 0x14141414UL; /* R14 */
    pxREGSFrameStack++;
    *pxREGSFrameStack = ( StackType_t ) ( ulCodeAddr + portINSTRUCTION_SIZE ); /* ret_PC */
    pxREGSFrameStack++;

    return pxREGSFrameStack;
}

#else

StackType_t *pxPortInitialiseStack( StackType_t *pxTopOfStack, TaskFunction_t pxCode, void *pvParameters )
{
    StackType_t *pxOriginalTOS;
    StackType_t xInitialSPSR = portINITIAL_SPSR;
    uint32_t ulCodeAddr = ( uint32_t ) pxCode;

    pxTopOfStack = ( StackType_t * ) ( ( ( uint32_t ) pxTopOfStack ) & ~7UL );
    pxOriginalTOS = pxTopOfStack;

    if( ( ulCodeAddr & 1UL ) != 0UL )
    {
        xInitialSPSR |= portTHUMB_MODE_BIT;
        ulCodeAddr &= ~1UL;
    }

    /* To ensure asserts in tasks.c don't fail. */
    pxTopOfStack--;

    *pxTopOfStack = ( StackType_t ) ( ulCodeAddr + portINSTRUCTION_SIZE );
    pxTopOfStack--;

    *pxTopOfStack = ( StackType_t ) 0x14141414UL; /* R14 */
    pxTopOfStack--;
    *pxTopOfStack = ( StackType_t ) pxOriginalTOS; /* R13 */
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
    *pxTopOfStack = ( StackType_t ) pvParameters; /* R0 */
    pxTopOfStack--;
    *pxTopOfStack = xInitialSPSR;
    pxTopOfStack--;
    *pxTopOfStack = portNO_CRITICAL_NESTING;

    return pxTopOfStack;
}

#endif

BaseType_t xPortStartScheduler( void )
{
    extern void vPortISRStartFirstTask( void );

    /* Start the timer that generates the tick ISR. Interrupts are disabled here already. */
    up_TimerSetup();

    /* Start the first task (executed in SVC mode). */
#if ( portCONTEXT_REGS_IN_TCB == 1 )
    __asm volatile (
        "LDR    R0, =pxCurrentTCB       \n\t"
        "LDR    R0, [R0]                \n\t"
        "ADD    R3, R0, #4              \n\t"
        "LDR    R1, [R3]                \n\t"
        "SUB    R0, R1, #72             \n\t"
        "STR    R0, [R3]                \n\t"
        "LDR    R2, =ulCriticalNesting  \n\t"
        "LDR    R1, [R0], #4            \n\t"
        "STR    R1, [R2]                \n\t"
        "LDR    R1, [R0], #4            \n\t"
        "MSR    SPSR_cxsf, R1           \n\t"
        "MOV    LR, R0                  \n\t"
        "LDMIA  LR, {R0-R14}^           \n\t"
        "NOP                            \n\t"
        "LDR    LR, [LR, #+60]          \n\t"
        "SUBS   PC, LR, #4              \n\t"
        :
        :
        : "r0", "r1", "r2", "r3", "memory"
    );
#else
    vPortISRStartFirstTask();
#endif

    /* Should not get here! */
    return 0;
}
/*-----------------------------------------------------------*/

void vPortEndScheduler( void )
{
    /* Nothing to return to on bare-metal ARM926EJ-S. */
}
/*-----------------------------------------------------------*/
