#include <stdio.h>
#include <stdbool.h>

#include "FreeRTOS.h"
#include "task.h"

#include "SysConf.h"
#include "sys_llapi.h"

#if FS_TYPE == FS_FATFS
    #include "ff.h"
#else
    #include "filesystem/littlefs/lfs.h"
#endif

#include "SystemFs.h"

static volatile bool g_fs_mounted = false;

#if FS_TYPE == FS_FATFS
static FATFS g_fatfs;
#else
static lfs_t g_lfs;
#endif

void *GetFsObj(void) {
#if FS_TYPE == FS_FATFS
    return (void *)&g_fatfs;
#else
    return (void *)&g_lfs;
#endif
}

bool SystemFSIsMounted(void) {
    return g_fs_mounted;
}

void SystemFSSetMounted(bool mounted) {
    g_fs_mounted = mounted;
}

void SystemFSInit(void) {
#if FS_TYPE == FS_FATFS
    if (g_fs_mounted) {
        return;
    }
    FRESULT fres = f_mount(&g_fatfs, FS_FLASH_PATH, 1);
    if (fres == FR_OK) {
        g_fs_mounted = true;
        printf("FATFS mounted successfully.\n");
    } else {
        g_fs_mounted = false;
        printf("FATFS initial mount returned %d (UI checkFS will handle format).\n", (int)fres);
    }
#else
    g_fs_mounted = false;
#endif
}

void SystemFSDeInit(void) {
#if FS_TYPE == FS_FATFS
    if (g_fs_mounted) {
        (void)f_mount(NULL, FS_FLASH_PATH, 0);
        ll_flash_sync();
        g_fs_mounted = false;
    }
#endif
}
