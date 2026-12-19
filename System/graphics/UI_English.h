// Coding: UTF-8 (pure ASCII)

#pragma once
#include "UILang.h"

#define UI_APP_TITLE             "ExistOS"

/* Top-level 6-key tabs */
#define UI_TAB_APPS              UI_TR("Apps","应用")
#define UI_TAB_FILES             UI_TR("Files","文件")
#define UI_TAB_TERM              UI_TR("Term","终端")
#define UI_TAB_SYS               UI_TR("Sys","系统")
#define UI_TAB_SET               UI_TR("Set","设置")
#define UI_TAB_INFO              UI_TR("Info","关于")

/* Contextual softkeys */
#define UI_SK_TOP                UI_TR("Top","页首")
#define UI_SK_PGUP               UI_TR("PgUp","上页")
#define UI_SK_PGDN               UI_TR("PgDn","下页")
#define UI_SK_BACK               UI_TR("Back","返回")
#define UI_SK_DONE               UI_TR("Done","完成")

/* Common */
#define UI_YES                   UI_TR("Yes","是")
#define UI_NO                    UI_TR("No","否")

/* Home launcher */
#define UI_APPS_SUB_CAS          "CAS & Plot"

/* File manager & text viewer */
#define UI_FILES_ITEMS           "items"
#define UI_FILES_EMPTY           UI_TR("Empty folder","文件夹为空")
#define UI_FILES_NO_FS           UI_TR("Storage not mounted","存储未挂载")
#define UI_FILES_READ_ERR        UI_TR("Unable to read folder","无法读取文件夹")
#define UI_FILES_PATH_LONG       UI_TR("Path is too long","路径过长")
#define UI_FILES_DELETE_ERR      UI_TR("Delete failed","删除失败")
#define UI_FILES_OOM             UI_TR("Not enough memory","内存不足")
#define UI_DEL_FILE_TITLE        UI_TR("Delete File","删除文件")
#define UI_DEL_DIR_TITLE         UI_TR("Delete Folder","删除文件夹及全部文件")
#define UI_DEL_CONFIRM_HINT      UI_TR("[ENTER] Delete  [F6] Cancel","ENTER 删除  F6 取消")
#define UI_WAIT_TEXT             UI_TR("Please wait...","请稍候")
#define UI_VIEWER_EMPTY          UI_TR("(Empty file)","空文件")
#define UI_VIEWER_ERR            UI_TR("Unable to preview file","无法预览文件")

/* System dashboard */
#define UI_SYS_RAM               "RAM"
#define UI_SYS_ZRAM              "ZRAM"
#define UI_SYS_DISK              UI_TR("Disk","存储")
#define UI_SYS_CPU               "CPU"
#define UI_SYS_TEMP              UI_TR("Temp","温度")
#define UI_SYS_BATT              UI_TR("Batt","电池")
#define UI_SYS_HEAP              UI_TR("Heap","堆")

/* Settings */
#define UI_SET_PWR               UI_TR("Power","电源模式")
#define UI_SET_PWR_OFF           "Off"
#define UI_SET_PWR_SAVE          UI_TR("Save (S)","省电 (S)")
#define UI_SET_PWR_LOW           UI_TR("Low (L)","低功耗 (L)")
#define UI_SET_CONTRAST          UI_TR("LCD Contrast","屏幕对比度")
#define UI_SET_AUTOOFF           UI_TR("Auto Off","自动关机")
#define UI_SET_SWAP              UI_TR("Memory Swap","内存交换")
#define UI_SET_SWAP_REBOOT       UI_TR("Reboot","重启生效")
#define UI_SET_AUTO_CAS          UI_TR("Auto Start","开机启动")
#define UI_SET_CLOCK             UI_TR("Clock","时钟")
#define UI_SET_CHARGE            UI_TR("USB Charge","USB 充电")
#define UI_SET_LOCKED_OFF        UI_TR("Locked OFF","锁定关闭")

/* Shutdown & storage */
#define UI_SHUTDOWN_MSG          UI_TR("Shutting down...","正在关机")
#define UI_SYNC_FAIL_MSG         UI_TR("Flash sync failed","存储同步失败")
#define UI_RETRY_CANCEL          UI_TR("[ENTER] Retry  [VIEWS] Cancel","ENTER 重试  VIEWS 取消")

/* About */
#define UI_INFO_PROJECT          UI_TR("Open Source Firmware","开源固件")
