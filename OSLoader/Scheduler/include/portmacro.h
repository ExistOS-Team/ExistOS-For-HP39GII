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


#ifndef PORTMACRO_H
#define PORTMACRO_H
#include <stdint.h>
#include "FreeRTOSConfig.h"
#ifdef __cplusplus
extern "C" {
#endif

/*-----------------------------------------------------------
 * Port specific definitions.
 *
 * The settings in this file configure FreeRTOS correctly for the
 * given hardware and compiler.
 *
 * These settings should not be altered.
 *-----------------------------------------------------------
 */

/* Type definitions. */
#define portCHAR        char
#define portFLOAT       float
#define portDOUBLE      double
#define portLONG        long
#define portSHORT       short
#define portSTACK_TYPE  uint32_t
#define portBASE_TYPE   uint32_t

typedef portSTACK_TYPE StackType_t;
typedef long BaseType_t;
typedef uint32_t UBaseType_t;

#if ( configUSE_16_BIT_TICKS == 1 )
    typedef uint16_t TickType_t;
    #define portMAX_DELAY ( TickType_t ) 0xffff
#else
    typedef uint32_t TickType_t;
    #define portMAX_DELAY ( TickType_t ) 0xffffffffUL
#endif
/*-----------------------------------------------------------*/

/* Hardware specifics. */
#define portSTACK_GROWTH            ( -1 )
#define portTICK_PERIOD_MS          ( ( TickType_t ) 1000 / configTICK_RATE_HZ )
#define portBYTE_ALIGNMENT          8
#define portNOP()                   __asm volatile ( "NOP" )
#define portYIELD_FROM_ISR( x )     do { if( x ) { vTaskSwitchContext(); } } while( 0 )
/*-----------------------------------------------------------*/

#if ( portCONTEXT_REGS_IN_TCB == 1 )

#define portRESTORE_CONTEXT()                                               \
do {                                                                        \
    extern volatile void *pxCurrentTCB;                                     \
    extern volatile uint32_t ulCriticalNesting;                             \
                                                                            \
    __asm volatile (                                                        \
        "LDR    R0, =pxCurrentTCB       \n\t"                               \
        "LDR    R0, [R0]                \n\t"                               \
        "ADD    R3, R0, #4              \n\t"                               \
        "LDR    R1, [R3]                \n\t"                               \
        "SUB    R0, R1, #72             \n\t"                               \
        "STR    R0, [R3]                \n\t"                               \
        "LDR    R2, =ulCriticalNesting  \n\t"                               \
        "LDR    R1, [R0], #4            \n\t"                               \
        "STR    R1, [R2]                \n\t"                               \
        "LDR    R1, [R0], #4            \n\t"                               \
        "MSR    SPSR_cxsf, R1           \n\t"                               \
        "MOV    LR, R0                  \n\t"                               \
        "LDMIA  LR, {R0-R14}^           \n\t"                               \
        "NOP                            \n\t"                               \
        "LDR    LR, [LR, #+60]          \n\t"                               \
        "SUBS   PC, LR, #4              \n\t"                               \
        :                                                                   \
        :                                                                   \
        : "r0", "r1", "r2", "r3", "memory"                                  \
    );                                                                      \
                                                                            \
    ( void ) ulCriticalNesting;                                             \
    ( void ) pxCurrentTCB;                                                  \
} while( 0 )

#else

#define portRESTORE_CONTEXT()                                               \
do {                                                                        \
    extern volatile void * volatile pxCurrentTCB;                           \
    extern volatile uint32_t ulCriticalNesting;                             \
                                                                            \
    __asm volatile (                                                        \
        /* Set the LR to the task stack. */                                 \
        "LDR    R0, =pxCurrentTCB       \n\t"                               \
        "LDR    R0, [R0]                \n\t"                               \
        "LDR    LR, [R0]                \n\t"                               \
                                                                            \
        /* Load critical nesting depth into ulCriticalNesting. */           \
        "LDR    R0, =ulCriticalNesting  \n\t"                               \
        "LDMFD  LR!, {R1}               \n\t"                               \
        "STR    R1, [R0]                \n\t"                               \
                                                                            \
        /* Get the SPSR from the stack. */                                  \
        "LDMFD  LR!, {R0}               \n\t"                               \
        "MSR    SPSR_cxsf, R0           \n\t"                               \
                                                                            \
        /* Restore all system mode registers for the task. */               \
        "LDMFD  LR, {R0-R14}^           \n\t"                               \
        "NOP                            \n\t"                               \
                                                                            \
        /* Restore the return address and return. */                        \
        "LDR    LR, [LR, #+60]          \n\t"                               \
        "SUBS   PC, LR, #4              \n\t"                               \
        :                                                                   \
        :                                                                   \
        : "r0", "r1", "memory"                                              \
    );                                                                      \
    ( void ) ulCriticalNesting;                                             \
    ( void ) pxCurrentTCB;                                                  \
} while( 0 )

#endif

#if ( portCONTEXT_REGS_IN_TCB == 1 )

#else

#define portSAVE_CONTEXT()                                                  \
do {                                                                        \
    extern volatile void *pxCurrentTCB;                                     \
    extern volatile uint32_t ulCriticalNesting;                             \
                                                                            \
    __asm volatile (                                                        \
        "STMDB  SP!, {R0}               \n\t"                               \
        "STMDB  SP, {SP}^               \n\t"                               \
        "SUB    SP, SP, #4              \n\t"                               \
        "LDMIA  SP!, {R0}               \n\t"                               \
        "STMDB  R0!, {LR}               \n\t"                               \
        "MOV    LR, R0                  \n\t"                               \
        "LDMIA  SP!, {R0}               \n\t"                               \
        "STMDB  LR, {R0-LR}^            \n\t"                               \
        "SUB    LR, LR, #60             \n\t"                               \
        "MRS    R0, SPSR                \n\t"                               \
        "STMDB  LR!, {R0}               \n\t"                               \
        "LDR    R0, =ulCriticalNesting  \n\t"                               \
        "LDR    R0, [R0]                \n\t"                               \
        "STMDB  LR!, {R0}               \n\t"                               \
        "LDR    R0, =pxCurrentTCB       \n\t"                               \
        "LDR    R0, [R0]                \n\t"                               \
        "STR    LR, [R0]                \n\t"                               \
        :                                                                   \
        :                                                                   \
        : "r0", "memory"                                                    \
    );                                                                      \
    ( void ) ulCriticalNesting;                                             \
    ( void ) pxCurrentTCB;                                                  \
} while( 0 )

#endif

extern void vTaskSwitchContext( void );

/* Critical section & yield helpers.
 * ARM-mode helpers in portISR.c are used when compiling Thumb code (or when
 * THUMB_INTERWORK is defined) because Thumb-1 lacks MRS/MSR CPSR and 16-bit SWI
 * cannot encode the 24-bit ARM SWI yield comment 0xECFE. */
extern void vPortYieldFromThumb( void );
extern void vPortDisableInterruptsFromThumb( void );
extern void vPortEnableInterruptsFromThumb( void );

#if defined( __thumb__ ) || defined( THUMB_INTERWORK )

    #define portYIELD()                 vPortYieldFromThumb()
    #define portDISABLE_INTERRUPTS()    vPortDisableInterruptsFromThumb()
    #define portENABLE_INTERRUPTS()     vPortEnableInterruptsFromThumb()

#else

    #define portYIELD()                 __asm volatile ( "SWI 0xECFE" ::: "memory" )

    #define portDISABLE_INTERRUPTS()                                        \
        do {                                                                \
            uint32_t ulPortCpsr;                                            \
            __asm volatile (                                                \
                "MRS    %0, CPSR        \n\t"                               \
                "ORR    %0, %0, #0xC0   \n\t"                               \
                "MSR    CPSR_c, %0"                                         \
                : "=&r"( ulPortCpsr )                                       \
                :                                                           \
                : "memory"                                                  \
            );                                                              \
        } while( 0 )

    #define portENABLE_INTERRUPTS()                                         \
        do {                                                                \
            uint32_t ulPortCpsr;                                            \
            __asm volatile (                                                \
                "MRS    %0, CPSR        \n\t"                               \
                "BIC    %0, %0, #0xC0   \n\t"                               \
                "MSR    CPSR_c, %0"                                         \
                : "=&r"( ulPortCpsr )                                       \
                :                                                           \
                : "memory"                                                  \
            );                                                              \
        } while( 0 )

#endif /* __thumb__ || THUMB_INTERWORK */

extern void vTaskEnterCritical( void );
extern void vTaskExitCritical( void );
extern void vPortEnterCritical( void );
extern void vPortExitCritical( void );

#define portENTER_CRITICAL()        vTaskEnterCritical()
#define portEXIT_CRITICAL()         vTaskExitCritical()
/*-----------------------------------------------------------*/

/* Task utilities. */
#define portEND_SWITCHING_ISR( xSwitchRequired )                            \
do {                                                                        \
    extern void vTaskSwitchContext( void );                                 \
                                                                            \
    if( xSwitchRequired )                                                   \
    {                                                                       \
        vTaskSwitchContext();                                               \
    }                                                                       \
} while( 0 )
/*-----------------------------------------------------------*/

/* Task function macros as described on the FreeRTOS.org WEB site. */
#define portTASK_FUNCTION_PROTO( vFunction, pvParameters ) void vFunction( void * pvParameters )
#define portTASK_FUNCTION( vFunction, pvParameters ) void vFunction( void * pvParameters )

#if configUSE_PORT_OPTIMISED_TASK_SELECTION == 1

    /* Store/clear the ready priorities in a bit map. */
    #define portRECORD_READY_PRIORITY( uxPriority, uxReadyPriorities ) ( uxReadyPriorities ) |= ( 1UL << ( uxPriority ) )
    #define portRESET_READY_PRIORITY( uxPriority, uxReadyPriorities ) ( uxReadyPriorities ) &= ~( 1UL << ( uxPriority ) )

    /*-----------------------------------------------------------*/

    #define portGET_HIGHEST_PRIORITY( uxTopPriority, uxReadyPriorities ) uxTopPriority = ( 31UL - ( uint32_t ) __builtin_clz( uxReadyPriorities ) )

#endif /* configUSE_PORT_OPTIMISED_TASK_SELECTION */

#ifdef __cplusplus
}
#endif

#endif /* PORTMACRO_H */
