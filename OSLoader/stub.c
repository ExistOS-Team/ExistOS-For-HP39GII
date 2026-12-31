#include <errno.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/times.h>
#include <sys/types.h>
#include <unistd.h>

#include "FreeRTOS.h"
#include "task.h"

#include "SystemConfig.h"
#include "uart_up.h"

#undef errno
extern int errno;

extern unsigned int __HEAP_START;
static uint8_t *volatile heap = NULL;
static uint32_t malloc_lock_depth = 0U;

static inline uint32_t cpsr_read(void)
{
    uint32_t cpsr;
    __asm volatile("mrs %0, cpsr" : "=r"(cpsr) :: "memory");
    return cpsr;
}

static uint32_t __attribute__((target("arm"),noinline)) irq_save(void)
{
    uint32_t cpsr;
    uint32_t tmp;
    __asm volatile(
        "mrs %0, cpsr\n\t"
        "orr %1, %0, #0x80\n\t"
        "msr cpsr_c, %1\n\t"
        : "=&r"(cpsr), "=&r"(tmp)
        :
        : "memory"
    );
    return cpsr;
}

static void __attribute__((target("arm"),noinline)) irq_restore(uint32_t cpsr)
{
    __asm volatile(
        "msr cpsr_c, %0\n\t"
        :
        : "r"(cpsr)
        : "memory"
    );
}

static inline bool is_task_context(void)
{
    uint32_t mode = cpsr_read() & 0x1FU;
    /* OSLoader tasks run in SYS (0x1F) or USR (0x10) mode;
     * boot (_startup) and exceptions execute in SVC/IRQ/FIQ/ABT/UND. */
    return ((mode == 0x1FU) || (mode == 0x10U)) && (xTaskGetCurrentTaskHandle() != NULL);
}

void __malloc_lock(struct _reent *r)
{
    (void)r;
    if (is_task_context()) {
        vTaskSuspendAll();
        malloc_lock_depth++;
    }
}

void __malloc_unlock(struct _reent *r)
{
    (void)r;
    if (is_task_context() && (malloc_lock_depth > 0U)) {
        malloc_lock_depth--;
        (void)xTaskResumeAll();
    }
}

caddr_t _sbrk(int incr)
{
    uint32_t saved_cpsr = irq_save();
    const uintptr_t heap_start = (uintptr_t)&__HEAP_START;
    const uintptr_t heap_end = (uintptr_t)HEAP_END;

    if (heap == NULL) {
        heap = (uint8_t *)heap_start;
    }

    uintptr_t cur = (uintptr_t)heap;
    if ((cur < heap_start) || (cur > heap_end)) {
        irq_restore(saved_cpsr);
        errno = ENOMEM;
        return (caddr_t)-1;
    }

    ptrdiff_t delta = (ptrdiff_t)incr;
    if (delta > 0) {
        if ((uintptr_t)delta > (heap_end - cur)) {
            irq_restore(saved_cpsr);
            errno = ENOMEM;
            return (caddr_t)-1;
        }
        heap = (uint8_t *)(cur + (uintptr_t)delta);
    } else if (delta < 0) {
        /* Compute unsigned magnitude without signed overflow on INT_MIN. */
        uintptr_t dec = (uintptr_t)(-(delta + 1)) + 1U;
        if (dec > (cur - heap_start)) {
            irq_restore(saved_cpsr);
            errno = ENOMEM;
            return (caddr_t)-1;
        }
        heap = (uint8_t *)(cur - dec);
    }

    irq_restore(saved_cpsr);
    return (caddr_t)cur;
}

size_t __attribute__((target("thumb"))) xPortGetFreeHeapSize(void)
{
    /* One aligned snapshot, just like the former value read before IRQ
     * restore. A diagnostic query has no reason to initialize allocator state. */
    uintptr_t cur = (uintptr_t)heap;
    if (!cur) cur = (uintptr_t)&__HEAP_START;
    return cur < (uintptr_t)HEAP_END ? (uintptr_t)HEAP_END-cur : 0U;
}

int _close_r(struct _reent *pReent, int fd)
{
    (void)fd;
    pReent->_errno = ENOTSUP;
    return -1;
}

int _execve_r(struct _reent *pReent, const char *filename, char *const *argv, char *const *envp)
{
    (void)filename;
    (void)argv;
    (void)envp;
    pReent->_errno = ENOTSUP;
    return -1;
}

int _fcntl_r(struct _reent *pReent, int fd, int cmd, int arg)
{
    (void)fd;
    (void)cmd;
    (void)arg;
    pReent->_errno = ENOTSUP;
    return -1;
}

int _fork_r(struct _reent *pReent)
{
    pReent->_errno = ENOTSUP;
    return -1;
}

int _fstat_r(struct _reent *pReent, int file, struct stat *st)
{
    (void)file;
    (void)st;
    pReent->_errno = ENOTSUP;
    return -1;
}

int _getpid_r(struct _reent *pReent)
{
    pReent->_errno = ENOTSUP;
    return -1;
}

int _isatty_r(struct _reent *pReent, int file)
{
    (void)file;
    pReent->_errno = ENOTSUP;
    return -1;
}

int _kill_r(struct _reent *pReent, int pid, int signal)
{
    (void)pid;
    (void)signal;
    pReent->_errno = ENOTSUP;
    return -1;
}

int _link_r(struct _reent *pReent, const char *oldfile, const char *newfile)
{
    (void)oldfile;
    (void)newfile;
    pReent->_errno = ENOTSUP;
    return -1;
}

_off_t _lseek_r(struct _reent *pReent, int file, _off_t offset, int whence)
{
    (void)file;
    (void)offset;
    (void)whence;
    pReent->_errno = ENOTSUP;
    return -1;
}

int _mkdir_r(struct _reent *pReent, const char *pathname, int mode)
{
    (void)pathname;
    (void)mode;
    pReent->_errno = ENOTSUP;
    return -1;
}

int _open_r(struct _reent *pReent, const char *file, int flags, int mode)
{
    (void)file;
    (void)flags;
    (void)mode;
    pReent->_errno = ENOTSUP;
    return -1;
}

_ssize_t _read_r(struct _reent *pReent, int fd, void *ptr, size_t len)
{
    (void)fd;
    (void)ptr;
    (void)len;
    pReent->_errno = ENOTSUP;
    return -1;
}

_ssize_t _rename_r(struct _reent *pReent, const char *oldname, const char *newname)
{
    (void)oldname;
    (void)newname;
    pReent->_errno = ENOTSUP;
    return -1;
}

int _stat_r(struct _reent *pReent, const char *__restrict __path, struct stat *__restrict __sbuf)
{
    (void)__path;
    (void)__sbuf;
    pReent->_errno = ENOTSUP;
    return -1;
}

_CLOCK_T_ _times_r(struct _reent *pReent, struct tms *tbuf)
{
    (void)tbuf;
    pReent->_errno = ENOTSUP;
    return -1;
}

int _unlink_r(struct _reent *pReent, const char *filename)
{
    (void)filename;
    pReent->_errno = ENOTSUP;
    return -1;
}

int _wait_r(struct _reent *pReent, int *wstat)
{
    (void)wstat;
    pReent->_errno = ENOTSUP;
    return -1;
}

char log_buf[SYS_LOG_BUFSIZE] __attribute__((section(".usb_work_bss")));
uint32_t log_i = 0, log_j = 0;

_ssize_t __attribute__((target("thumb"))) _write_r(struct _reent *pReent, int fd, const void *buf, size_t nbytes)
{
    if ((fd < 0) || (fd >= 3)) {
        if (pReent != NULL) {
            pReent->_errno = EBADF;
        }
        return -1;
    }

    if ((buf == NULL) && (nbytes > 0U)) {
        if (pReent != NULL) {
            pReent->_errno = EFAULT;
        }
        return -1;
    }

    if (pReent != NULL) {
        pReent->_errno = 0;
    }

    const unsigned char *p = (const unsigned char *)buf;

    uint32_t saved_cpsr = irq_save();
    uint32_t idx = *(volatile uint32_t *)&log_i;
    if (idx >= SYS_LOG_BUFSIZE) {
        idx = 0U;
    }
    for (size_t k = 0U; k < nbytes; k++) {
        log_buf[idx] = (char)p[k];
        idx++;
        if (idx >= SYS_LOG_BUFSIZE) {
            idx = 0U;
        }
    }
    *(volatile uint32_t *)&log_i = idx;
    irq_restore(saved_cpsr);

    for (size_t i = 0U; i < nbytes; i++) {
        uart_putc(p[i]);
    }

    return (_ssize_t)nbytes;
}

int _gettimeofday_r(struct _reent *pReent, struct timeval *__tp, void *__tzp)
{
    (void)__tp;
    (void)__tzp;
    pReent->_errno = ENOTSUP;
    return -1;
}

int fsync(int __fd)
{
    (void)__fd;
    return 0;
}

char *getcwd(char *buf, size_t size)
{
    (void)buf;
    (void)size;
    return NULL;
}

void abort(void)
{
    while (1) {
        ;
    }
}

void _exit(int i)
{
    (void)i;
    while (1) {
        ;
    }
}
