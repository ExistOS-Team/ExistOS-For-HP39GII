#include "CrashLog.h"
#include "SysConf.h"
#include "SystemFs.h"
#include "sys_llapi.h"
#include "FreeRTOS.h"
#include "task.h"

#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>

#ifndef FS_TYPE
    #error "SysConf.h must define FS_TYPE"
#endif

#if FS_TYPE == FS_FATFS
    #include "filesystem/fatfs/ff.h"
#else
    #include "filesystem/littlefs/lfs.h"
#endif

/* Keep only 2 in-RAM records (saves ~4 KB SRAM over previous 10-entry array) */
#define CRASH_LOG_MAX_COUNT      2
#define CRASH_LOG_FILE_PREFIX    "crash_"
#define CRASH_LOG_FILE_EXTENSION ".log"
#define CRASH_LOG_DIR            "/crash"

extern uint32_t TotalAllocatableSize;
extern void UI_CrashScreen(const char *desc, const char *task, uint32_t pc, uint32_t lr);

static crash_log_t crash_logs[CRASH_LOG_MAX_COUNT];
static int crash_log_count = 0;
static bool crash_log_initialized = false;
static uint32_t crash_seq_counter = 0;
static volatile bool g_in_crash_handler = false;

/* Static emergency I/O buffers so crash logging never puts 2.7 KB on a failing task stack */
#if FS_TYPE == FS_FATFS
static FIL g_crash_file;
#endif
static char g_crash_io_buf[512];
static char g_crash_desc_buf[128];
static char g_crash_task_buf[16];

static uint32_t get_timestamp(void) {
    uint32_t rtc = ll_rtc_get_sec();
    if (rtc != 0U) {
        return rtc;
    }
    return ll_get_time_ms() / 1000U;
}

void crash_log_init(void) {
    if (crash_log_initialized) {
        return;
    }

    memset(crash_logs, 0, sizeof(crash_logs));
    crash_log_count = 0;

    if (!SystemFSIsMounted()) {
        /* Leave uninitialized so a later mount can still create /crash */
        return;
    }

#if FS_TYPE == FS_FATFS
    FRESULT res = f_mkdir(CRASH_LOG_DIR);
    if (res != FR_OK && res != FR_EXIST) {
        printf("Failed to create crash directory: %d\n", (int)res);
        return;
    }
#else
    lfs_t *lfs = (lfs_t *)GetFsObj();
    if (lfs == NULL) {
        return;
    }
    int err = lfs_mkdir(lfs, CRASH_LOG_DIR);
    if (err != LFS_ERR_OK && err != LFS_ERR_EXIST) {
        printf("Failed to create crash directory: %d\n", err);
        return;
    }
#endif

    crash_log_initialized = true;
    printf("Crash log system initialized\n");
}

static uint32_t crash_copy_stack_from(uint32_t sp, uint8_t *buffer, uint32_t buffer_size) {
    if (buffer == NULL || buffer_size == 0U) {
        return 0U;
    }

    uintptr_t ram_lo = (uintptr_t)RAM_BASE;
    uintptr_t ram_hi = (uintptr_t)RAM_BASE + (uintptr_t)TotalAllocatableSize;
    if (sp < ram_lo || sp >= ram_hi) {
        return 0U;
    }

    uint32_t max_avail = (uint32_t)(ram_hi - sp);
    uint32_t stack_size = buffer_size;
    if (stack_size > 256U) {
        stack_size = 256U;
    }
    if (stack_size > max_avail) {
        stack_size = max_avail;
    }

    memcpy(buffer, (const void *)(uintptr_t)sp, stack_size);
    return stack_size;
}

uint32_t crash_log_get_stack_trace(uint8_t *buffer, uint32_t buffer_size) {
    uint32_t sp = 0U;
    __asm volatile("mov %0, sp" : "=r"(sp));
    return crash_copy_stack_from(sp, buffer, buffer_size);
}

static bool crash_log_write_buf(
#if FS_TYPE == FS_FATFS
    FIL *fp,
#else
    lfs_t *lfs, lfs_file_t *fp,
#endif
    const char *data, size_t len) {
    if (len == 0U) {
        return true;
    }
#if FS_TYPE == FS_FATFS
    UINT bw = 0;
    FRESULT res = f_write(fp, data, (UINT)len, &bw);
    return (res == FR_OK && bw == (UINT)len);
#else
    lfs_ssize_t written = lfs_file_write(lfs, fp, data, (lfs_size_t)len);
    return (written == (lfs_ssize_t)len);
#endif
}

bool crash_log_create_file(const crash_log_t *log) {
    if (log == NULL || !SystemFSIsMounted()) {
        return false;
    }
    if (!crash_log_initialized) {
        crash_log_init();
        if (!crash_log_initialized) {
            return false;
        }
    }

    char filename[64];
    crash_seq_counter++;
    snprintf(filename, sizeof(filename), "%s/%s%lu_%lu%s",
             CRASH_LOG_DIR, CRASH_LOG_FILE_PREFIX,
             (unsigned long)log->timestamp, (unsigned long)crash_seq_counter,
             CRASH_LOG_FILE_EXTENSION);

#if FS_TYPE == FS_FATFS
    FRESULT res = f_open(&g_crash_file, filename, FA_CREATE_ALWAYS | FA_WRITE);
    if (res != FR_OK) {
        printf("Failed to create crash log file: %s, error: %d\n", filename, (int)res);
        return false;
    }

    int hdr_len = snprintf(g_crash_io_buf, sizeof(g_crash_io_buf),
                           "=== ExistOS Crash Log ===\n"
                           "Timestamp: %lu\n"
                           "Type: %d\n"
                           "PC: 0x%08lX\n"
                           "LR: 0x%08lX\n"
                           "SP: 0x%08lX\n"
                           "PSR: 0x%08lX\n"
                           "Task: %s\n"
                           "File: %s\n"
                           "Line: %d\n"
                           "Description: %s\n"
                           "Stack Trace Size: %lu\n",
                           (unsigned long)log->timestamp, (int)log->type,
                           (unsigned long)log->pc, (unsigned long)log->lr,
                           (unsigned long)log->sp, (unsigned long)log->psr,
                           log->task_name, log->file, log->line, log->description,
                           (unsigned long)log->stack_trace_size);

    bool ok = true;
    if (hdr_len > 0) {
        size_t n = ((size_t)hdr_len < sizeof(g_crash_io_buf)) ? (size_t)hdr_len : (sizeof(g_crash_io_buf) - 1U);
        ok = crash_log_write_buf(&g_crash_file, g_crash_io_buf, n);
    }

    if (ok && log->stack_trace_size > 0U) {
        ok = crash_log_write_buf(&g_crash_file, "Stack Trace:\n", 13U);

        for (uint32_t i = 0U; ok && i < log->stack_trace_size; i += 16U) {
            size_t pos = 0U;
            int w = snprintf(g_crash_io_buf, sizeof(g_crash_io_buf), "%08lX: ",
                             (unsigned long)(log->sp + i));
            if (w > 0 && (size_t)w < sizeof(g_crash_io_buf)) {
                pos = (size_t)w;
            }
            for (uint32_t j = 0U; j < 16U && (i + j) < log->stack_trace_size; j++) {
                if (pos + 4U >= sizeof(g_crash_io_buf)) {
                    break;
                }
                w = snprintf(g_crash_io_buf + pos, sizeof(g_crash_io_buf) - pos,
                             "%02X ", (unsigned)log->stack_trace[i + j]);
                if (w > 0 && (size_t)w < (sizeof(g_crash_io_buf) - pos)) {
                    pos += (size_t)w;
                }
            }
            if (pos + 1U < sizeof(g_crash_io_buf)) {
                g_crash_io_buf[pos++] = '\n';
            }
            ok = crash_log_write_buf(&g_crash_file, g_crash_io_buf, pos);
        }
    }

    if (ok) {
        ok = f_sync(&g_crash_file) == FR_OK;
    }
    if (f_close(&g_crash_file) != FR_OK) {
        ok = false;
    }
    if (ok) {
        printf("Crash log file created: %s\n", filename);
    }
    return ok;
#else
    lfs_t *lfs = (lfs_t *)GetFsObj();
    if (lfs == NULL) {
        return false;
    }
    lfs_file_t file;
    int err = lfs_file_open(lfs, &file, filename, LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC);
    if (err != LFS_ERR_OK) {
        return false;
    }
    int hdr_len = snprintf(g_crash_io_buf, sizeof(g_crash_io_buf),
                           "=== ExistOS Crash Log ===\nTimestamp: %lu\nType: %d\n"
                           "PC: 0x%08lX\nLR: 0x%08lX\nSP: 0x%08lX\nPSR: 0x%08lX\n"
                           "Task: %s\nFile: %s\nLine: %d\nDescription: %s\n",
                           (unsigned long)log->timestamp, (int)log->type,
                           (unsigned long)log->pc, (unsigned long)log->lr,
                           (unsigned long)log->sp, (unsigned long)log->psr,
                           log->task_name, log->file, log->line, log->description);
    bool ok = true;
    if (hdr_len > 0) {
        size_t n = ((size_t)hdr_len < sizeof(g_crash_io_buf)) ? (size_t)hdr_len : (sizeof(g_crash_io_buf) - 1U);
        ok = crash_log_write_buf(lfs, &file, g_crash_io_buf, n);
    }
    if (lfs_file_close(lfs, &file) != LFS_ERR_OK) {
        ok = false;
    }
    return ok;
#endif
}

void crash_log_save(crash_type_t type, const char *file, int line, const char *description,
                    uint32_t pc, uint32_t lr, uint32_t sp, uint32_t psr, const char *task_name) {
    if (crash_log_count >= CRASH_LOG_MAX_COUNT) {
        for (int i = 0; i < CRASH_LOG_MAX_COUNT - 1; i++) {
            crash_logs[i] = crash_logs[i + 1];
        }
        crash_log_count = CRASH_LOG_MAX_COUNT - 1;
    }

    crash_log_t *log = &crash_logs[crash_log_count];
    memset(log, 0, sizeof(crash_log_t));

    log->timestamp = get_timestamp();
    log->type = type;
    log->pc = pc;
    log->lr = lr;
    log->sp = sp;
    log->psr = psr;
    log->line = line;

    if (file != NULL) {
        strncpy(log->file, file, sizeof(log->file) - 1U);
        log->file[sizeof(log->file) - 1U] = '\0';
    }
    if (description != NULL) {
        strncpy(log->description, description, sizeof(log->description) - 1U);
        log->description[sizeof(log->description) - 1U] = '\0';
    }
    if (task_name != NULL) {
        strncpy(log->task_name, task_name, sizeof(log->task_name) - 1U);
        log->task_name[sizeof(log->task_name) - 1U] = '\0';
    }

    log->stack_trace_size = crash_copy_stack_from(sp, log->stack_trace, sizeof(log->stack_trace));
    crash_log_count++;

    /* Never invoke heap-allocating FatFs LFN calls on OOM or when scheduler is not running */
    if (type != CRASH_TYPE_OUT_OF_MEMORY &&
        type != CRASH_TYPE_STACK_OVERFLOW &&
        xTaskGetSchedulerState() == taskSCHEDULER_RUNNING &&
        SystemFSIsMounted()) {
        (void)crash_log_create_file(log);
    }

    printf("Crash log saved: %s\n", (description != NULL) ? description : "(none)");
}

int crash_log_get_count(void) {
    return crash_log_count;
}

bool crash_log_get(int index, crash_log_t *log) {
    if (log == NULL || index < 0 || index >= crash_log_count) {
        return false;
    }
    memcpy(log, &crash_logs[index], sizeof(crash_log_t));
    return true;
}

void crash_log_clear_all(void) {
    crash_log_count = 0;
    memset(crash_logs, 0, sizeof(crash_logs));

    if (!SystemFSIsMounted()) {
        return;
    }

#if FS_TYPE == FS_FATFS
    DIR *dir = (DIR *)pvPortMalloc(sizeof(DIR));
    FILINFO *fno = (FILINFO *)pvPortMalloc(sizeof(FILINFO));
    char *filepath = (char *)pvPortMalloc(280);
    if (dir == NULL || fno == NULL || filepath == NULL) {
        vPortFree(dir);
        vPortFree(fno);
        vPortFree(filepath);
        return;
    }

    if (f_opendir(dir, CRASH_LOG_DIR) == FR_OK) {
        for (;;) {
            FRESULT res = f_readdir(dir, fno);
            if (res != FR_OK || fno->fname[0] == '\0') {
                break;
            }
            if (strncmp(fno->fname, CRASH_LOG_FILE_PREFIX, strlen(CRASH_LOG_FILE_PREFIX)) == 0) {
                int n = snprintf(filepath, 280, "%s/%s", CRASH_LOG_DIR, fno->fname);
                if (n > 0 && n < 280) {
                    (void)f_unlink(filepath);
                }
            }
        }
        (void)f_closedir(dir);
    }

    vPortFree(filepath);
    vPortFree(fno);
    vPortFree(dir);
#else
    lfs_t *lfs = (lfs_t *)GetFsObj();
    if (lfs == NULL) {
        return;
    }
    lfs_dir_t dir;
    struct lfs_info info;
    if (lfs_dir_open(lfs, &dir, CRASH_LOG_DIR) == LFS_ERR_OK) {
        while (lfs_dir_read(lfs, &dir, &info) > 0) {
            if (strncmp(info.name, CRASH_LOG_FILE_PREFIX, strlen(CRASH_LOG_FILE_PREFIX)) == 0) {
                char filepath[280];
                int n = snprintf(filepath, sizeof(filepath), "%s/%s", CRASH_LOG_DIR, info.name);
                if (n > 0 && (size_t)n < sizeof(filepath)) {
                    (void)lfs_remove(lfs, filepath);
                }
            }
        }
        (void)lfs_dir_close(lfs, &dir);
    }
#endif

    printf("All crash logs cleared\n");
}

void crash_handler(crash_type_t type, const char *file, int line, const char *description, ...) {
    if (g_in_crash_handler) {
        ll_enable_irq(false);
        for (;;) {
            ll_system_idle();
        }
    }
    g_in_crash_handler = true;

    uint32_t pc = 0U, lr = 0U, sp = 0U, psr = 0U;
    __asm volatile("mov %0, pc" : "=r"(pc));
    __asm volatile("mov %0, lr" : "=r"(lr));
    __asm volatile("mov %0, sp" : "=r"(sp));
    __asm volatile("mrs %0, cpsr" : "=r"(psr));

    strncpy(g_crash_task_buf, "Unknown", sizeof(g_crash_task_buf) - 1U);
    g_crash_task_buf[sizeof(g_crash_task_buf) - 1U] = '\0';

    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) {
        TaskHandle_t current_task = xTaskGetCurrentTaskHandle();
        if (current_task != NULL) {
            const char *name = pcTaskGetName(current_task);
            if (name != NULL) {
                strncpy(g_crash_task_buf, name, sizeof(g_crash_task_buf) - 1U);
                g_crash_task_buf[sizeof(g_crash_task_buf) - 1U] = '\0';
            }
        }
    }

    if (description != NULL) {
        va_list args;
        va_start(args, description);
        vsnprintf(g_crash_desc_buf, sizeof(g_crash_desc_buf), description, args);
        va_end(args);
    } else {
        g_crash_desc_buf[0] = '\0';
    }

    crash_log_save(type, file, line, g_crash_desc_buf, pc, lr, sp, psr, g_crash_task_buf);

    /* Now disable virtual IRQs and halt cleanly in low-power idle */
    ll_enable_irq(false);

    if (type != CRASH_TYPE_OUT_OF_MEMORY) {
        UI_CrashScreen(g_crash_desc_buf, g_crash_task_buf, pc, lr);
    }

    printf("\n\n=== SYSTEM CRASH ===\n");
    printf("Type: %d\n", (int)type);
    printf("Description: %s\n", g_crash_desc_buf);
    printf("File: %s:%d\n", (file != NULL) ? file : "Unknown", line);
    printf("Task: %s\n", g_crash_task_buf);
    printf("PC: 0x%08lX\n", (unsigned long)pc);
    printf("LR: 0x%08lX\n", (unsigned long)lr);
    printf("SP: 0x%08lX\n", (unsigned long)sp);
    printf("PSR: 0x%08lX\n", (unsigned long)psr);
    printf("===================\n\n");

    for (;;) {
        ll_system_idle();
    }
}
