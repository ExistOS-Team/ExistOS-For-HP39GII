/*
 * FreeRTOS Kernel V10.4.3 LTS Patch 2 — ExistOS User-Mode ARM926EJ-S Port ISR/Critical
 */

#include "FreeRTOS.h"
#include "task.h"
#include "sys_llapi.h"

#define portNO_CRITICAL_NESTING ( ( uint32_t ) 0U )

volatile uint32_t ulCriticalNesting = 9999UL;

extern volatile void *volatile pxCurrentTCB;

void vPortISRStartFirstTask( void )
{
    uint32_t *cur_task_sp = ( uint32_t * ) ( ( ( volatile uint32_t * ) pxCurrentTCB )[ 0 ] );
    ( ( volatile uint32_t * ) pxCurrentTCB )[ 0 ] += 18U * sizeof( uint32_t );
    ulCriticalNesting = *cur_task_sp;
    ll_set_tmp_storage_val( 0, ulCriticalNesting );
    cur_task_sp++;

    ll_set_timer( true, ( 1000U ) / configTICK_RATE_HZ );
    ll_set_context( ( uint32_t ) cur_task_sp, ulCriticalNesting == 0U );

    for( ;; )
    {
        ll_system_idle();
    }
}

void vPortEnterCritical( void )
{
    ll_enable_irq( false );
    ulCriticalNesting++;
}

void vPortExitCritical( void )
{
    if( ulCriticalNesting > portNO_CRITICAL_NESTING )
    {
        ulCriticalNesting--;
        if( ulCriticalNesting == portNO_CRITICAL_NESTING )
        {
            ll_enable_irq( true );
        }
    }
}
