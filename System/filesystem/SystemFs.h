#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

void SystemFSInit(void);
void SystemFSDeInit(void);
void *GetFsObj(void);
bool SystemFSIsMounted(void);
void SystemFSSetMounted(bool mounted);

#ifdef __cplusplus
}
#endif

#define FS_FLASH_PATH        "/"
#define FS_LVGL_FLASH_PATH   "A:"

#define FS_SYSTEM_PATH       "System"
#define FS_FONTS_PATH        "fonts"
