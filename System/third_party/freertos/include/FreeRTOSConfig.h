#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#include "sys_llapi.h"

#define configUSE_TIME_SLICING                  1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 1
#define configUSE_PREEMPTION                    1
#define configUSE_IDLE_HOOK                     1
#define configUSE_TICK_HOOK                     0
#define configTICK_RATE_HZ                      ( ( TickType_t ) 100 )
#define configMAX_PRIORITIES                    ( 5 )
#define configMINIMAL_STACK_SIZE                ( ( unsigned short ) 400 )
#define configMAX_TASK_NAME_LEN                 ( 16 )
#define configUSE_TRACE_FACILITY                1
#define configUSE_16_BIT_TICKS                  0
#define configIDLE_SHOULD_YIELD                 1
#define configUSE_MUTEXES                       1

#define configUSE_TIMERS                        0
#define configTIMER_TASK_PRIORITY               ( configMAX_PRIORITIES - 1 )
#define configTIMER_QUEUE_LENGTH                16
#define configTIMER_TASK_STACK_DEPTH            configMINIMAL_STACK_SIZE

#define configCHECK_FOR_STACK_OVERFLOW          2

#define configUSE_NEWLIB_REENTRANT              1
#define configGENERATE_RUN_TIME_STATS           1

/* Critical nesting is tracked via ulCriticalNesting in portISR.c and SysIRQ.c */
#define portCRITICAL_NESTING_IN_TCB             0

/* 62.5 kHz runtime stats counter (625x tick rate) derived from hardware microsecond timer */
#define portCONFIGURE_TIMER_FOR_RUN_TIME_STATS() ( ( void ) 0 )
#define portGET_RUN_TIME_COUNTER_VALUE()         ( ll_get_time_us() >> 4 )

#define configAPPLICATION_ALLOCATED_HEAP        1
#define configSUPPORT_STATIC_ALLOCATION         1
#define configSUPPORT_DYNAMIC_ALLOCATION        1
#define configUSE_MALLOC_FAILED_HOOK            1

/* Co-routine definitions. */
#define configUSE_CO_ROUTINES                   0
#define configMAX_CO_ROUTINE_PRIORITIES         ( 2 )

#ifdef __cplusplus
extern "C" {
#endif
void vAssertCalled( const char *file, int line );
#ifdef __cplusplus
}
#endif
#define configASSERT( x ) if( ( x ) == 0 ) vAssertCalled( ( __FILE__ ), ( __LINE__ ) )

#define configPRINTF( X ) printf( X )

#define INCLUDE_vTaskPrioritySet                1
#define INCLUDE_uxTaskPriorityGet               1
#define INCLUDE_vTaskDelete                     1
#define INCLUDE_vTaskSuspend                    1
#define INCLUDE_vTaskDelayUntil                 1
#define INCLUDE_vTaskDelay                      1
#define INCLUDE_xTaskGetSchedulerState          1
#define INCLUDE_xTaskGetCurrentTaskHandle       1
#define INCLUDE_uxTaskGetStackHighWaterMark     1
#define INCLUDE_xTaskGetIdleTaskHandle          0
#define INCLUDE_eTaskGetState                   0
#define INCLUDE_xEventGroupSetBitFromISR        1
#define INCLUDE_xTimerPendFunctionCall          1
#define INCLUDE_xTaskAbortDelay                 0
#define INCLUDE_xTaskGetHandle                  1
#define INCLUDE_xTaskResumeFromISR              1

#define configUSE_STATS_FORMATTING_FUNCTIONS    1

#endif /* FREERTOS_CONFIG_H */
