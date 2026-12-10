#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "UI_Config.h"

#ifdef __cplusplus
extern "C" {
#endif

// 配置文件路径
#define CONFIG_FILE_PATH     "/existos_config.json"
#define CONFIG_TMP_FILE_PATH "/existos_config.tmp"
#define CONFIG_BACKUP_FILE_PATH "/existos_config.bak"

// Auto-start mode on boot
#define AUTO_START_OFF          0
#define AUTO_START_CALC         1
#define AUTO_START_KHICAS       2

// 配置项默认值
#define DEFAULT_LANGUAGE        UI_LANG_EN
#define DEFAULT_POWER_SAVE      ' '  // ' ' = off, 'S' = save, 'L' = low power
#define DEFAULT_ENABLE_CHARGE   false
#define DEFAULT_ENABLE_MEM_SWAP false
#define DEFAULT_AUTO_KHICAS     false
#define DEFAULT_AUTO_START      AUTO_START_OFF

// System configuration structure
typedef struct {
    int language;           // Language (0=EN, 1=CN)
    char power_save;        // Power save mode (' ' = off, 'S' = save, 'L' = low)
    bool enable_charge;     // USB charging enable (locked false when CONFIG_ENABLE_USB_CHARGING==0)
    bool charging;          // Runtime charging state (not persisted)
    bool enable_mem_swap;   // Enable memory swap
    bool mem_swap;          // Runtime memory swap status
    bool auto_khicas;       // Legacy compatibility flag (true when auto_start == AUTO_START_KHICAS)
    int auto_start;         // Boot auto-start mode (AUTO_START_OFF / CALC / KHICAS)
    bool dirty;             // Modified since last save
} SystemConfig;

// Config management
void config_init(void);
void config_load(void);
void config_save(void);
void config_reset_to_default(void);
SystemConfig *config_get(void);

// Config accessors
int config_get_language(void);
void config_set_language(int lang);
char config_get_power_save(void);
void config_set_power_save(char mode);
bool config_get_enable_charge(void);
void config_set_enable_charge(bool enable);
bool config_get_charging(void);
void config_set_charging(bool charging);
bool config_get_enable_mem_swap(void);
void config_set_enable_mem_swap(bool enable);
bool config_get_auto_khicas(void);
void config_set_auto_khicas(bool enable);
int config_get_auto_start(void);
void config_set_auto_start(int mode);

#ifdef __cplusplus
}
#endif
