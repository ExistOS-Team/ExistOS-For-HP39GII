#include <errno.h>
#include <fcntl.h>
#include <reent.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/times.h>
#include <sys/types.h>
#include <unistd.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#include "SysConf.h"
#include "SystemFs.h"
#include "sys_llapi.h"
#include "filesystem/fatfs/ff.h"

#define POSIX_FD_BASE   3
#define POSIX_MAX_FDS   16

typedef struct {
    bool in_use;
    bool append;
    FIL *fp;
} PosixFdEntry;

static PosixFdEntry g_fd_table[POSIX_MAX_FDS];
static SemaphoreHandle_t g_fs_fd_mutex = NULL;
static StaticSemaphore_t g_fs_fd_mutex_buf;
static SemaphoreHandle_t g_console_mutex = NULL;
static StaticSemaphore_t g_console_mutex_buf;

static void fd_lock(void) {
    if (g_fs_fd_mutex == NULL) {
        taskENTER_CRITICAL();
        if (g_fs_fd_mutex == NULL) {
            g_fs_fd_mutex = xSemaphoreCreateMutexStatic(&g_fs_fd_mutex_buf);
        }
        taskEXIT_CRITICAL();
    }
    if (g_fs_fd_mutex != NULL && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        (void)xSemaphoreTake(g_fs_fd_mutex, portMAX_DELAY);
    }
}

static void fd_unlock(void) {
    if (g_fs_fd_mutex != NULL && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        (void)xSemaphoreGive(g_fs_fd_mutex);
    }
}

static void console_lock(void) {
    if (g_console_mutex == NULL) {
        taskENTER_CRITICAL();
        if (g_console_mutex == NULL) {
            g_console_mutex = xSemaphoreCreateMutexStatic(&g_console_mutex_buf);
        }
        taskEXIT_CRITICAL();
    }
    if (g_console_mutex != NULL && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        (void)xSemaphoreTake(g_console_mutex, portMAX_DELAY);
    }
}

static void console_unlock(void) {
    if (g_console_mutex != NULL && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        (void)xSemaphoreGive(g_console_mutex);
    }
}

static int fresult_to_errno(FRESULT fr) {
    switch (fr) {
    case FR_OK:              return 0;
    case FR_NO_FILE:
    case FR_NO_PATH:         return ENOENT;
    case FR_INVALID_NAME:
    case FR_INVALID_PARAMETER: return EINVAL;
    case FR_DENIED:
    case FR_WRITE_PROTECTED: return EACCES;
    case FR_EXIST:           return EEXIST;
    case FR_NOT_ENOUGH_CORE: return ENOMEM;
    case FR_TOO_MANY_OPEN_FILES: return EMFILE;
    default:                 return EIO;
    }
}

static void set_reent_errno(struct _reent *pReent, int err) {
    if (pReent != NULL) {
        pReent->_errno = err;
    }
}

static PosixFdEntry *get_fd_entry(int fd) {
    if (fd < POSIX_FD_BASE || fd >= (POSIX_FD_BASE + POSIX_MAX_FDS)) {
        return NULL;
    }
    PosixFdEntry *e = &g_fd_table[fd - POSIX_FD_BASE];
    if (!e->in_use || e->fp == NULL) {
        return NULL;
    }
    return e;
}

int _fcntl_r(struct _reent *pReent, int fd, int cmd, int arg) {
    (void)fd;
    (void)cmd;
    (void)arg;
    set_reent_errno(pReent, ENOTSUP);
    return -1;
}

int _link_r(struct _reent *pReent, const char *oldfile, const char *newfile) {
    (void)oldfile;
    (void)newfile;
    set_reent_errno(pReent, ENOTSUP);
    return -1;
}

int _open_r(struct _reent *pReent, const char *file, int flags, int mode) {
    (void)mode;
    if (file == NULL) {
        set_reent_errno(pReent, EFAULT);
        return -1;
    }
    if (!SystemFSIsMounted()) {
        set_reent_errno(pReent, ENODEV);
        return -1;
    }

    BYTE fa_mode = 0;
    int acc = flags & O_ACCMODE;
    if (acc == O_RDONLY) {
        fa_mode |= FA_READ;
    } else if (acc == O_WRONLY) {
        fa_mode |= FA_WRITE;
    } else if (acc == O_RDWR) {
        fa_mode |= (FA_READ | FA_WRITE);
    } else {
        set_reent_errno(pReent, EINVAL);
        return -1;
    }
    if ((flags & O_TRUNC) != 0 && (fa_mode & FA_WRITE) == 0) {
        set_reent_errno(pReent, EINVAL);
        return -1;
    }

    if ((flags & O_CREAT) != 0) {
        if ((flags & O_EXCL) != 0) {
            fa_mode |= FA_CREATE_NEW;
        } else if ((flags & O_TRUNC) != 0) {
            fa_mode |= FA_CREATE_ALWAYS;
        } else {
            fa_mode |= FA_OPEN_ALWAYS;
        }
    } else {
        fa_mode |= FA_OPEN_EXISTING;
    }

    /* Keep the slot available to this caller until the file is ready. */
    fd_lock();
    int slot = -1;
    for (int i = 0; i < POSIX_MAX_FDS; i++) {
        if (!g_fd_table[i].in_use) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        fd_unlock();
        set_reent_errno(pReent, EMFILE);
        return -1;
    }

    FIL *fp = (FIL *)pvPortMalloc(sizeof(FIL));
    if (fp == NULL) {
        fd_unlock();
        set_reent_errno(pReent, ENOMEM);
        return -1;
    }

    FRESULT fr = f_open(fp, file, fa_mode);
    bool append = (flags & O_APPEND) != 0;
    if (fr == FR_OK) {
        if ((flags & O_TRUNC) != 0 && (flags & O_CREAT) == 0) {
            fr = f_truncate(fp);
        }
        if (fr == FR_OK && append) {
            fr = f_lseek(fp, f_size(fp));
        }
        if (fr != FR_OK) {
            (void)f_close(fp);
        }
    }
    if (fr != FR_OK) {
        vPortFree(fp);
        fd_unlock();
        set_reent_errno(pReent, fresult_to_errno(fr));
        return -1;
    }

    g_fd_table[slot] = (PosixFdEntry){.in_use = true, .append = append, .fp = fp};
    fd_unlock();
    return POSIX_FD_BASE + slot;
}

int _close_r(struct _reent *pReent, int fd) {
    if (fd >= 0 && fd < POSIX_FD_BASE) {
        return 0;
    }

    fd_lock();
    PosixFdEntry *e = get_fd_entry(fd);
    if (e == NULL) {
        fd_unlock();
        set_reent_errno(pReent, EBADF);
        return -1;
    }

    FRESULT fr = f_close(e->fp);
    vPortFree(e->fp);
    *e = (PosixFdEntry){0};
    fd_unlock();
    if (fr != FR_OK) {
        set_reent_errno(pReent, fresult_to_errno(fr));
        return -1;
    }
    return 0;
}

_ssize_t _read_r(struct _reent *pReent, int fd, void *ptr, size_t len) {
    if (ptr == NULL && len > 0U) {
        set_reent_errno(pReent, EFAULT);
        return -1;
    }
    if (len == 0U) {
        return 0;
    }

    fd_lock();
    PosixFdEntry *e = get_fd_entry(fd);
    if (e == NULL) {
        fd_unlock();
        set_reent_errno(pReent, EBADF);
        return -1;
    }
    UINT br = 0;
    FRESULT fr = f_read(e->fp, ptr, (UINT)len, &br);
    fd_unlock();

    if (fr != FR_OK) {
        set_reent_errno(pReent, fresult_to_errno(fr));
        return -1;
    }
    return (_ssize_t)br;
}

_ssize_t _write_r(struct _reent *pReent, int fd, const void *buf, size_t nbytes) {
    if (buf == NULL && nbytes > 0U) {
        set_reent_errno(pReent, EFAULT);
        return -1;
    }
    if (nbytes == 0U) {
        return 0;
    }

    /* Strictly accept stdout (1) and stderr (2) for console output; reject negative FDs and stdin */
    if (fd == STDOUT_FILENO || fd == STDERR_FILENO) {
        console_lock();
        ll_put_str2((char *)buf, (uint32_t)nbytes);
        console_unlock();
        return (_ssize_t)nbytes;
    }

    fd_lock();
    PosixFdEntry *e = get_fd_entry(fd);
    if (e == NULL) {
        fd_unlock();
        set_reent_errno(pReent, EBADF);
        return -1;
    }
    UINT bw = 0;
    FRESULT fr = e->append ? f_lseek(e->fp, f_size(e->fp)) : FR_OK;
    if (fr == FR_OK) {
        fr = f_write(e->fp, buf, (UINT)nbytes, &bw);
    }
    fd_unlock();

    if (fr != FR_OK) {
        set_reent_errno(pReent, fresult_to_errno(fr));
        return -1;
    }
    return (_ssize_t)bw;
}

_off_t _lseek_r(struct _reent *pReent, int fd, _off_t offset, int whence) {
    fd_lock();
    PosixFdEntry *e = get_fd_entry(fd);
    if (e == NULL) {
        fd_unlock();
        set_reent_errno(pReent, EBADF);
        return (_off_t)-1;
    }

    int64_t base = 0;
    if (whence == SEEK_SET) {
        base = 0;
    } else if (whence == SEEK_CUR) {
        base = (int64_t)f_tell(e->fp);
    } else if (whence == SEEK_END) {
        base = (int64_t)f_size(e->fp);
    } else {
        fd_unlock();
        set_reent_errno(pReent, EINVAL);
        return (_off_t)-1;
    }

    int64_t target = base + (int64_t)offset;
    if (target < 0 || target > (int64_t)UINT32_MAX) {
        fd_unlock();
        set_reent_errno(pReent, EINVAL);
        return (_off_t)-1;
    }

    FRESULT fr = f_lseek(e->fp, (FSIZE_t)target);
    _off_t new_pos = (_off_t)f_tell(e->fp);
    fd_unlock();

    if (fr != FR_OK) {
        set_reent_errno(pReent, fresult_to_errno(fr));
        return (_off_t)-1;
    }
    return new_pos;
}

int _mkdir_r(struct _reent *pReent, const char *pathname, int mode) {
    (void)mode;
    if (pathname == NULL) {
        set_reent_errno(pReent, EFAULT);
        return -1;
    }
    if (!SystemFSIsMounted()) {
        set_reent_errno(pReent, ENODEV);
        return -1;
    }
    FRESULT fr = f_mkdir(pathname);
    if (fr != FR_OK) {
        set_reent_errno(pReent, fresult_to_errno(fr));
        return -1;
    }
    return 0;
}

int _rename_r(struct _reent *pReent, const char *oldname, const char *newname) {
    if (oldname == NULL || newname == NULL) {
        set_reent_errno(pReent, EFAULT);
        return -1;
    }
    if (!SystemFSIsMounted()) {
        set_reent_errno(pReent, ENODEV);
        return -1;
    }
    FRESULT fr = f_rename(oldname, newname);
    if (fr != FR_OK) {
        set_reent_errno(pReent, fresult_to_errno(fr));
        return -1;
    }
    return 0;
}

int _fstat_r(struct _reent *pReent, int fd, struct stat *st) {
    if (st == NULL) {
        set_reent_errno(pReent, EFAULT);
        return -1;
    }
    memset(st, 0, sizeof(*st));

    if (fd >= 0 && fd < POSIX_FD_BASE) {
        st->st_mode = S_IFCHR;
        return 0;
    }

    fd_lock();
    PosixFdEntry *e = get_fd_entry(fd);
    if (e == NULL) {
        fd_unlock();
        set_reent_errno(pReent, EBADF);
        return -1;
    }
    st->st_mode = S_IFREG | 0666;
    st->st_size = (off_t)f_size(e->fp);
    fd_unlock();
    return 0;
}

int _stat_r(struct _reent *pReent, const char *__restrict path, struct stat *__restrict st) {
    if (path == NULL || st == NULL) {
        set_reent_errno(pReent, EFAULT);
        return -1;
    }
    if (!SystemFSIsMounted()) {
        set_reent_errno(pReent, ENODEV);
        return -1;
    }
    memset(st, 0, sizeof(*st));

    if (strcmp(path, "/") == 0) {
        st->st_mode = S_IFDIR | 0777;
        return 0;
    }

    FILINFO *fno = (FILINFO *)pvPortMalloc(sizeof(FILINFO));
    if (fno == NULL) {
        set_reent_errno(pReent, ENOMEM);
        return -1;
    }
    FRESULT fr = f_stat(path, fno);
    if (fr != FR_OK) {
        vPortFree(fno);
        set_reent_errno(pReent, fresult_to_errno(fr));
        return -1;
    }

    st->st_mode = ((fno->fattrib & AM_DIR) != 0U) ? (S_IFDIR | 0777) : (S_IFREG | 0666);
    st->st_size = (off_t)fno->fsize;
    vPortFree(fno);
    return 0;
}

int _unlink_r(struct _reent *pReent, const char *filename) {
    if (filename == NULL) {
        set_reent_errno(pReent, EFAULT);
        return -1;
    }
    if (!SystemFSIsMounted()) {
        set_reent_errno(pReent, ENODEV);
        return -1;
    }
    FRESULT fr = f_unlink(filename);
    if (fr != FR_OK) {
        set_reent_errno(pReent, fresult_to_errno(fr));
        return -1;
    }
    return 0;
}

int fsync(int fd) {
    if (fd >= 0 && fd < POSIX_FD_BASE) {
        return 0;
    }

    fd_lock();
    PosixFdEntry *e = get_fd_entry(fd);
    if (e == NULL) {
        fd_unlock();
        errno = EBADF;
        return -1;
    }
    FRESULT fr = f_sync(e->fp);
    if (fr == FR_OK && ll_flash_sync() != 0) {
        fr = FR_DISK_ERR;
    }
    fd_unlock();

    if (fr != FR_OK) {
        errno = fresult_to_errno(fr);
        return -1;
    }
    return 0;
}
