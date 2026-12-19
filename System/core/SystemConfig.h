#pragma once

#include <stdint.h>
#include <stdbool.h>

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

// 配置项默认值
#define DEFAULT_POWER_SAVE      'S'  // ' ' = off, 'S' = CPU divider at least 2, 'L' = at least 3
#define DEFAULT_ENABLE_CHARGE   false
#define DEFAULT_ENABLE_MEM_SWAP false
#define DEFAULT_AUTO_START      AUTO_START_CALC
#define DEFAULT_CONTRAST        62
#define DEFAULT_AUTO_OFF_MIN    10
#define DEFAULT_CALC_DEG        false
#define DEFAULT_CALC_APPROX     false
#define DEFAULT_CALC_PRETTY     true
#define DEFAULT_CALC_NATURAL    false
#define DEFAULT_CALC_AUTO_SOLVE true
#define DEFAULT_CALC_ALPHA_ONCE false

// System configuration structure
typedef struct {
    char power_save;        // Power save mode (' ' = off, 'S' = save, 'L' = low)
    bool enable_charge;     // USB charging enable (locked false when CONFIG_ENABLE_USB_CHARGING==0)
    bool charging;          // Runtime charging state (not persisted)
    bool enable_mem_swap;   // Enable memory swap
    bool mem_swap;          // Runtime memory swap status
    uint8_t calc_digits;    // 0 follows Giac (default 12), or a fixed display cap
    bool calc_scientific;   // Force scientific notation for scalar decimal results
    bool language_zh;       // Display only; old and unknown values use English
    bool calc_alpha_once;   // Opt in to one letter (lower or upper case); never persist a lock
    int auto_start;         // Boot auto-start mode (AUTO_START_OFF / AUTO_START_CALC)
    int contrast;           // LCD contrast (20..110)
    int auto_off_min;       // Auto power-off timeout in minutes (0=Off, 5, 10, 15)
    bool calc_deg;          // Persisted Calc angle mode (false=RAD, true=DEG)
    bool calc_approx;       // Persisted Calc numeric mode (false=EXACT, true=DEC)
    bool calc_pretty;       // Persisted Calc inline 2D natural display (default true)
    bool calc_natural;      // Input layout, independent of 2D answer display
    bool calc_auto_solve;   // Auto equation solving when Natural is active
    bool dirty;             // Modified since last save
} SystemConfig;

// Config management
void config_init(void);
void config_load(void);
void config_save(void);
void config_flush_if_dirty(void);
void config_reset_to_default(void);
SystemConfig *config_get(void);

// Config accessors
char config_get_power_save(void);
void config_set_power_save(char mode);
bool config_get_enable_charge(void);
void config_set_enable_charge(bool enable);
bool config_get_charging(void);
void config_set_charging(bool charging);
bool config_get_enable_mem_swap(void);
void config_set_enable_mem_swap(bool enable);
int config_get_auto_start(void);
void config_set_auto_start(int mode);
int config_get_contrast(void);
void config_set_contrast(int contrast);
int config_get_auto_off_min(void);
void config_set_auto_off_min(int minutes);
bool config_get_calc_deg(void);
void config_set_calc_deg(bool deg);
bool config_get_calc_approx(void);
void config_set_calc_approx(bool approx);
uint8_t config_get_calc_digits(void);
bool config_get_calc_scientific(void);
void config_set_calc_display(uint8_t digits, bool scientific);
void config_set_language_zh(bool zh);
bool config_get_calc_alpha_once(void);
void config_set_calc_alpha_once(bool once);
bool config_get_calc_pretty(void);
void config_set_calc_pretty(bool pretty);
bool config_get_calc_natural(void);
void config_set_calc_natural(bool enabled);
bool config_get_calc_auto_solve(void);
void config_set_calc_auto_solve(bool enabled);

#ifdef __cplusplus
}
#endif
