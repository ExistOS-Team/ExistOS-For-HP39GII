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
 * ARM-mode porting helpers for FreeRTOS on ARM926EJ-S.
 * Compiled in ARM mode (kernel target uses -marm) and callable
 * safely from both ARM and Thumb code via ARMv5TE interworking.
 *----------------------------------------------------------*/

/* Scheduler includes. */
#include "FreeRTOS.h"
#include "task.h"

/* Constants required to handle critical sections. */
#define portNO_CRITICAL_NESTING     ( ( uint32_t ) 0UL )

volatile uint32_t ulCriticalNesting = 9999UL;

/*-----------------------------------------------------------*/

void vPortISRStartFirstTask( void );

void __attribute__((target("arm"))) vPortISRStartFirstTask( void )
{
    /* Simply start the scheduler. Executed in ARM SVC mode. */
    __asm volatile (
        "LDR    R0, =pxCurrentTCB       \n\t"
        "LDR    R0, [R0]                \n\t"
        "LDR    LR, [R0]                \n\t"
        "LDR    R0, =ulCriticalNesting  \n\t"
        "LDMFD  LR!, {R1}               \n\t"
        "STR    R1, [R0]                \n\t"
        "LDMFD  LR!, {R0}               \n\t"
        "MSR    SPSR_cxsf, R0           \n\t"
        "LDMFD  LR, {R0-R14}^           \n\t"
        "NOP                            \n\t"
        "LDR    LR, [LR, #+60]          \n\t"
        "SUBS   PC, LR, #4              \n\t"
        :
        :
        : "r0", "r1", "memory"
    );
}

/*-----------------------------------------------------------
 * ARM-mode helpers unconditionally provided for Thumb callers
 * (HAL, drivers, TinyUSB, Dhara, VmMgr are compiled with -mthumb).
 *----------------------------------------------------------*/

void __attribute__((target("arm"), noinline)) vPortYieldFromThumb( void )
{
    __asm volatile ( "SWI 0xECFE" ::: "memory" );
}

void __attribute__((target("arm"), noinline)) vPortDisableInterruptsFromThumb( void )
{
    uint32_t ulCpsr;
    __asm volatile (
        "MRS    %0, CPSR        \n\t"
        "ORR    %0, %0, #0xC0   \n\t"
        "MSR    CPSR_c, %0"
        : "=&r"( ulCpsr )
        :
        : "memory"
    );
}

void __attribute__((target("arm"), noinline)) vPortEnableInterruptsFromThumb( void )
{
    uint32_t ulCpsr;
    __asm volatile (
        "MRS    %0, CPSR        \n\t"
        "BIC    %0, %0, #0xC0   \n\t"
        "MSR    CPSR_c, %0"
        : "=&r"( ulCpsr )
        :
        : "memory"
    );
}

/*-----------------------------------------------------------*/

void __attribute__((target("arm"))) vPortEnterCritical( void )
{
    uint32_t ulCpsr;
    __asm volatile (
        "MRS    %0, CPSR        \n\t"
        "ORR    %0, %0, #0xC0   \n\t"
        "MSR    CPSR_c, %0"
        : "=&r"( ulCpsr )
        :
        : "memory"
    );

    ulCriticalNesting++;
}

void __attribute__((target("arm"))) vPortExitCritical( void )
{
    if( ulCriticalNesting > portNO_CRITICAL_NESTING )
    {
        ulCriticalNesting--;

        if( ulCriticalNesting == portNO_CRITICAL_NESTING )
        {
            uint32_t ulCpsr;
            __asm volatile (
                "MRS    %0, CPSR        \n\t"
                "BIC    %0, %0, #0xC0   \n\t"
                "MSR    CPSR_c, %0"
                : "=&r"( ulCpsr )
                :
                : "memory"
            );
        }
    }
}
