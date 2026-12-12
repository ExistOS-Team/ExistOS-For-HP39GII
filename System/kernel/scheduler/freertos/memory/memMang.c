#include <stdlib.h>

#define MPU_WRAPPERS_INCLUDED_FROM_API_FILE
#include "FreeRTOS.h"
#include "task.h"
#undef MPU_WRAPPERS_INCLUDED_FROM_API_FILE

#if ( configSUPPORT_DYNAMIC_ALLOCATION == 0 )
    #error This file must not be used if configSUPPORT_DYNAMIC_ALLOCATION is 0
#endif

/* Newlib malloc/free/realloc are thread-safe via __malloc_lock/__malloc_unlock
 * implemented in System/utils/newlib_stub.c. */
void *pvPortMalloc( size_t xWantedSize )
{
    void *pvReturn = malloc( xWantedSize );
    traceMALLOC( pvReturn, xWantedSize );

    #if ( configUSE_MALLOC_FAILED_HOOK == 1 )
    {
        if( ( pvReturn == NULL ) && ( xWantedSize != 0U ) )
        {
            extern void vApplicationMallocFailedHook( void );
            vApplicationMallocFailedHook();
        }
    }
    #endif

    return pvReturn;
}

void vPortFree( void *pv )
{
    if( pv != NULL )
    {
        free( pv );
        traceFREE( pv, 0 );
    }
}

void *pvPortRealloc( void *pv, size_t size )
{
    void *pvReturn = realloc( pv, size );

    #if ( configUSE_MALLOC_FAILED_HOOK == 1 )
    {
        if( ( pvReturn == NULL ) && ( size != 0U ) )
        {
            extern void vApplicationMallocFailedHook( void );
            vApplicationMallocFailedHook();
        }
    }
    #endif

    return pvReturn;
}

void vApplicationGetIdleTaskMemory( StaticTask_t **ppxIdleTaskTCBBuffer,
                                    StackType_t **ppxIdleTaskStackBuffer,
                                    uint32_t *pulIdleTaskStackSize )
{
    static StaticTask_t xIdleTaskTCB;
    static StackType_t uxIdleTaskStack[ configMINIMAL_STACK_SIZE ] __attribute__( ( aligned( 8 ) ) );

    *ppxIdleTaskTCBBuffer = &xIdleTaskTCB;
    *ppxIdleTaskStackBuffer = uxIdleTaskStack;
    *pulIdleTaskStackSize = configMINIMAL_STACK_SIZE;
}
