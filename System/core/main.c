#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>

#include "keyboard.h"
#include "llapi_code.h"
#include "sys_llapi.h"

#include "SysConf.h"

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#include "debug.h"
#include "crush/CrashLog.h"

#include "SystemFs.h"
#include "SystemUI.h"
#include "VROMLoader.h"
#include "filesystem/fatfs/ff.h"

extern bool isSwapHeapActive(void);
extern size_t getOnChipHeapAllocated(void);
extern size_t getSwapMemHeapAllocated(void);
extern uint32_t getHeapAllocateSize(void);
extern uint32_t getCurStackAdr(void);
extern void IRQ_ISR(void);
extern void SWI_ISR(void);
extern void SystemUIInit(void);
extern void UI_OOM(void);
extern void testcpp(void);

extern uint32_t SYSTEM_STACK;
extern bool g_system_in_emulator;

void check_emulator_status(void);

uint32_t OnChipMemorySize = BASIC_RAM_SIZE;
uint32_t SwapMemorySize = 0;
uint32_t TotalAllocatableSize = BASIC_RAM_SIZE;
bool MemorySwapEnable = false;

static uint32_t computeSwapCapacity(void) {
    uint32_t total_vm_ram = ll_mem_swap_size();
    if (total_vm_ram > OnChipMemorySize) {
        return total_vm_ram - OnChipMemorySize;
    }
    return 0U;
}

void enableMemSwap(bool enable) {
    if (!enable && isSwapHeapActive()) {
        printf("Cannot disable memory swap while swap heap is active; reboot required.\n");
        return;
    }

    MemorySwapEnable = enable;
    ll_mem_swap_enable(enable ? 1U : 0U);
    if (enable) {
        SwapMemorySize = computeSwapCapacity();
    } else {
        SwapMemorySize = 0U;
    }
    TotalAllocatableSize = OnChipMemorySize + SwapMemorySize;
}

volatile unsigned long ulHighFrequencyTimerTicks = 0;

void printTaskList(void) {
    char *pcWriteBuffer = (char *)pvPortMalloc(1024);
    if (pcWriteBuffer == NULL) {
        return;
    }

    pcWriteBuffer[0] = '\0';
    vTaskList(pcWriteBuffer);
    printf("=============SYSTEM STATUS=================\r\n");
    printf("Task Name         Task Status   Priority   Stack   ID\n");
    printf("%s\n", pcWriteBuffer);

    pcWriteBuffer[0] = '\0';
    vTaskGetRunTimeStats(pcWriteBuffer);
    printf("Task Name                Running Count         CPU %%\n");
    printf("%s\n", pcWriteBuffer);
    printf("Status:  X-Running  R-Ready  B-Block  S-Suspend  D-Delete\n");

    uint32_t free_mem = 0, total_mem = 0;
    float mem_cmpr = ll_mem_comprate();
    (void)ll_mem_phy_info(&free_mem, &total_mem);
    free_mem /= 1024U;
    total_mem /= 1024U;

    printf("Allocate MEM:%lu/%lu KB\n",
           (unsigned long)(getHeapAllocateSize() / 1024U),
           (unsigned long)(TotalAllocatableSize / 1024U));
    printf("ZRAM:%lu/%lu KB\n",
           (unsigned long)((total_mem >= free_mem) ? (total_mem - free_mem) : 0U),
           (unsigned long)total_mem);
    printf("Compression_rate: %.2f\n", (double)mem_cmpr);
    printf("SRAM Heap Pre-allocated: %lu KB\n", (unsigned long)(getOnChipHeapAllocated() / 1024U));
    printf("Swap Heap Pre-allocated: %lu KB\n", (unsigned long)(getSwapMemHeapAllocated() / 1024U));

    vPortFree(pcWriteBuffer);
}

static void vTask1(void *par1) {
    (void)par1;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(10000));
        printTaskList();
    }
}

void softDelayMs(uint32_t ms) {
    uint32_t cur = ll_get_time_ms();
    while ((uint32_t)(ll_get_time_ms() - cur) < ms) {
        ;
    }
}

void delay_ms(uint32_t ms) {
    vTaskDelay(pdMS_TO_TICKS(ms));
}

void vApplicationIdleHook(void) {
    ll_system_idle();
}

#define EMU_DATA_PORT       ((volatile uint8_t *)0x20000000)
#define EMU_DATA_MAX_FSIZE  (1024U * 1024U)

static volatile bool g_khicas_task_active = false;
static volatile bool g_cas_stack_busy = false;

/* Dedicated static framebuffer for UI_Display & Calc (31.75 KB) so UI/CrashScreen
 * never overlap any running task stack and never fragment the dynamic heap. */
static uint8_t g_ui_framebuffer[LCD_PIX_W * LCD_PIX_H] __attribute__((aligned(8)));

/* Shared static CAS stack + TCB (40 KB, down from 96 KB after YYINITDEPTH=200),
 * used mutually exclusively by native Calc's CAS eval worker or classic KhiCAS. */
static StaticTask_t g_cas_tcb;
static StackType_t g_cas_stack[KhiCAS_STACK_SIZE] __attribute__((aligned(8)));

uint8_t *SystemGetSharedUiBuffer(void) {
    return g_ui_framebuffer;
}

bool SystemAcquireCasStack(StackType_t **out_stack, uint32_t *out_words, StaticTask_t **out_tcb) {
    taskENTER_CRITICAL();
    if (g_cas_stack_busy) {
        taskEXIT_CRITICAL();
        return false;
    }
    g_cas_stack_busy = true;
    taskEXIT_CRITICAL();

    if (out_stack != NULL) *out_stack = g_cas_stack;
    if (out_words != NULL) *out_words = KhiCAS_STACK_SIZE;
    if (out_tcb != NULL) *out_tcb = &g_cas_tcb;
    return true;
}

void SystemReleaseCasStack(void) {
    taskENTER_CRITICAL();
    g_cas_stack_busy = false;
    taskEXIT_CRITICAL();
}

void NotifyKhiCASExit(void) {
    taskENTER_CRITICAL();
    g_khicas_task_active = false;
    g_cas_stack_busy = false;
    taskEXIT_CRITICAL();
}

static void khicasTask(void *arg) {
    (void)arg;

    SystemUISuspend();
    testcpp();
    NotifyKhiCASExit();
    SystemUIResume();

    vTaskDelete(NULL);
}

bool StartKhiCAS(void) {
    taskENTER_CRITICAL();
    if (g_khicas_task_active) {
        taskEXIT_CRITICAL();
        return true;
    }
    if (g_cas_stack_busy) {
        taskEXIT_CRITICAL();
        return false;
    }
    g_khicas_task_active = true;
    g_cas_stack_busy = true;
    taskEXIT_CRITICAL();

    TaskHandle_t h = xTaskCreateStatic(khicasTask, "KhiCAS", KhiCAS_STACK_SIZE, NULL,
                                       configMAX_PRIORITIES - 3, g_cas_stack, &g_cas_tcb);
    if (h == NULL) {
        taskENTER_CRITICAL();
        g_khicas_task_active = false;
        g_cas_stack_busy = false;
        taskEXIT_CRITICAL();
        printf("Failed to create KhiCAS task!\n");
        return false;
    }
    return true;
}

static void main_thread(void *arg) {
    (void)arg;

    /* Mount FATFS before initializing crash logger and UI to avoid boot race */
    SystemFSInit();
    crash_log_init();
    SystemUIInit();

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(3000));
    }
}

int main(void) {
    uintptr_t stack_top = ((uintptr_t)&SYSTEM_STACK) & ~(uintptr_t)7U;

    /* OSLoader LL_SWI_SET_IRQ_VECTOR stores para0 verbatim (restored via SUBS PC, LR, #4),
     * while LL_SWI_SET_SVC_VECTOR adds +4 inside OSLoader (llapi.c:358). */
    ll_set_irq_stack((uint32_t)stack_top);
    ll_set_irq_vector(((uint32_t)IRQ_ISR) + 4U);
    ll_set_svc_stack((uint32_t)(stack_top - 0x800U));
    ll_set_svc_vector((uint32_t)SWI_ISR);
    ll_enable_irq(false);

    ll_cpu_slowdown_enable(false);
#if !CONFIG_ENABLE_USB_CHARGING
    (void)ll_charge_enable(false);
#endif

    uint32_t phy_free = 0, phy_total = 0;
    uint32_t memsz = ll_mem_phy_info(&phy_free, &phy_total);
    if (memsz > OnChipMemorySize) {
        OnChipMemorySize = memsz;
    }
    SwapMemorySize = 0U;
    TotalAllocatableSize = OnChipMemorySize;

    VROMLoader_Initialize();

    printf("System Booting...\n");
    printf("SP:%08lx\n", (unsigned long)getCurStackAdr());

    /* Lower PrintTask priority so it never starves UI/KhiCAS, give adequate stacks */
    if (xTaskCreate(vTask1, "PrintTask", 640, NULL, tskIDLE_PRIORITY + 1, NULL) != pdPASS) {
        printf("Failed to create PrintTask\n");
    }
    if (xTaskCreate(main_thread, "System", 1024, NULL, configMAX_PRIORITIES - 3, NULL) != pdPASS) {
        PANIC("Failed to create System main_thread");
    }

    vTaskStartScheduler();

    for (;;) {
        ll_system_idle();
    }
    return 0;
}

void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName) {
    (void)xTask;
    crash_handler(CRASH_TYPE_STACK_OVERFLOW, __FILE__, __LINE__,
                  "SYS StackOverflowHook:%s", pcTaskName ? pcTaskName : "Unknown");
}

void vAssertCalled(const char *file, int line) {
    crash_handler(CRASH_TYPE_ASSERT, file, line,
                  "SYS ASSERTION FAILED AT %s:%d", file ? file : "Unknown", line);
}

void vApplicationGetTimerTaskMemory(StaticTask_t **ppxTimerTaskTCBBuffer,
                                    StackType_t **ppxTimerTaskStackBuffer,
                                    uint32_t *pulTimerTaskStackSize) {
    static StaticTask_t xTimerTaskTCB;
    static StackType_t uxTimerTaskStack[configTIMER_TASK_STACK_DEPTH] __attribute__((aligned(8)));

    *ppxTimerTaskTCBBuffer = &xTimerTaskTCB;
    *ppxTimerTaskStackBuffer = uxTimerTaskStack;
    *pulTimerTaskStackSize = configTIMER_TASK_STACK_DEPTH;
}

void vApplicationMallocFailedHook(void) {
    static volatile bool in_oom = false;
    if (in_oom) {
        ll_enable_irq(false);
        for (;;) {
            ll_system_idle();
        }
    }
    in_oom = true;

    UI_OOM();
    crash_handler(CRASH_TYPE_OUT_OF_MEMORY, __FILE__, __LINE__, "SYS ASSERT: Out of Memory.");
}

void check_emulator_status(void) {
    if (!g_system_in_emulator) {
        return;
    }
    if (EMU_DATA_PORT[0] == 0U) {
        return;
    }

    /* Copy volatile filename safely into bounded local buffer */
    char path[192];
    path[0] = '/';
    size_t i = 0;
    while (i < 189U) {
        uint8_t ch = EMU_DATA_PORT[10U + i];
        if (ch == 0U) {
            break;
        }
        path[1U + i] = (char)ch;
        i++;
    }
    path[1U + i] = '\0';

    uint32_t fsz = ((uint32_t)EMU_DATA_PORT[4]) |
                   ((uint32_t)EMU_DATA_PORT[5] << 8) |
                   ((uint32_t)EMU_DATA_PORT[6] << 16) |
                   ((uint32_t)EMU_DATA_PORT[7] << 24);

    if (i == 0U || fsz > EMU_DATA_MAX_FSIZE) {
        printf("Invalid emulator file packet (name_len=%u, size=%lu)\n",
               (unsigned)i, (unsigned long)fsz);
        EMU_DATA_PORT[0] = 0U;
        return;
    }

    printf("File send command detected.\n");
    printf("Receive file:%s\n", path);
    printf("file size:%lu\n", (unsigned long)fsz);

    FIL *savef = (FIL *)pvPortMalloc(sizeof(FIL));
    if (savef == NULL) {
        printf("Failed to allocate FIL for emulator transfer\n");
        EMU_DATA_PORT[0] = 0U;
        return;
    }

    FRESULT fr = f_open(savef, path, FA_CREATE_ALWAYS | FA_WRITE);
    if (fr != FR_OK) {
        printf("Failed to create file:%s (fr=%d)\n", path, (int)fr);
    } else {
        UINT bw = 0;
        fr = f_write(savef, (const void *)&EMU_DATA_PORT[200], fsz, &bw);
        if (fr != FR_OK || bw != fsz) {
            printf("File write failed:%s (fr=%d, bw=%u/%lu)\n",
                   path, (int)fr, (unsigned)bw, (unsigned long)fsz);
        } else {
            printf("File wrote to:%s, wsz:%u\n", path, (unsigned)bw);
        }
        (void)f_close(savef);
    }

    vPortFree(savef);
    EMU_DATA_PORT[0] = 0U;
}
