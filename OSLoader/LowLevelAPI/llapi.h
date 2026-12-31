#ifndef __LLAPI_H__
#define __LLAPI_H__

#include <stdbool.h>
#include <stdint.h>
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"

#define L_SWI               0
#define L_IRQ               1
#define L_PAB               2
#define L_DAB               3
#define L_UND               4

#define EXCEPTION_IRQ       1
#define EXCEPTION_SWI       2

typedef struct LLAPI_CallInfo_t
{
    TaskHandle_t task;
    uint32_t SWINum;
    uint32_t para0;
    uint32_t para1;
    uint32_t para2;
    uint32_t para3;
    uint32_t *pRet;
    uint32_t sp;
} LLAPI_CallInfo_t;

typedef struct LLIRQ_Info_t
{
    uint32_t IRQNum;
    uint32_t r1;
    uint32_t r2;
    uint32_t r3;
} LLIRQ_Info_t;

extern QueueHandle_t LLAPI_Queue;
extern QueueHandle_t LLIRQ_Queue;

extern volatile bool vm_enable_irq;
extern volatile bool vm_in_exception;
extern volatile bool g_llapi_fin;

void LLAPI_init(TaskHandle_t upSys);
void LLAPI_Task(void);
void LLIRQ_task(void *pvParameters);

void LLIO_NotifySerialRxAvailable(void);
void LLIO_NotifySerialTxAvailable(void);

void LLIRQ_ClearIRQs(void);
void LLAPI_ClearAPIs(void);
bool LLIRQ_enable(bool enable);

bool llapi_vm_timer_tick_isr(void);
uint32_t llapi_idle_sleep_ticks(void);
bool llapi_try_fast_swi_in_svc(uint32_t SWINum, uint32_t *pRegFram);

#endif /* __LLAPI_H__ */
