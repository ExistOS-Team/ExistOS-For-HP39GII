#include "SystemConfig.h"
#include "SystemFs.h"
#include "filesystem/fatfs/ff.h"
#include "sys_llapi.h"
#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef CONFIG_ENABLE_USB_CHARGING
#define CONFIG_ENABLE_USB_CHARGING 0
#endif

static SystemConfig g_config = {0};
static SemaphoreHandle_t g_config_mutex = NULL;
static StaticSemaphore_t g_config_mutex_buf;
/* Only explicit edits override the newest durable config when a boot
 * read was incomplete. The other bits retain the existing slot and
 * flash-sync state without a second resident SystemConfig. */
enum {
    CFG_POWER = 1U << 0, CFG_CHARGE = 1U << 1, CFG_SWAP = 1U << 2,
    CFG_START = 1U << 3, CFG_CONTRAST = 1U << 4, CFG_OFF = 1U << 5,
    CFG_DEG = 1U << 6, CFG_APPROX = 1U << 7, CFG_PRETTY = 1U << 8,
    CFG_DIGITS = 1U << 9, CFG_SCI = 1U << 10, CFG_ALPHA = 1U << 11,
    CFG_EDITS = (1U << 12) - 1U,
    CFG_KNOWN = 1U << 12, CFG_SYNC = 1U << 13
};
static uint16_t g_config_flags;
static uint32_t g_last_generation = 0U;
static int g_last_slot = -1;
/* Tiny FIL (~44 B with FF_FS_TINY=1) and compact 384 B JSON buffer */
static FIL g_config_file;
static char g_config_io_buf[384];

static void config_lock(void) {
    if (g_config_mutex == NULL) {
        taskENTER_CRITICAL();
        if (g_config_mutex == NULL) {
            g_config_mutex = xSemaphoreCreateMutexStatic(&g_config_mutex_buf);
        }
        taskEXIT_CRITICAL();
    }
    if (g_config_mutex != NULL && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        (void)xSemaphoreTake(g_config_mutex, portMAX_DELAY);
    }
}

static void config_unlock(void) {
    if (g_config_mutex != NULL && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        (void)xSemaphoreGive(g_config_mutex);
    }
}

static int find_json_value(const char *json, const char *key, char *value, int max_len) {
    if (json == NULL || key == NULL || value == NULL || max_len <= 1) {
        return -1;
    }

    const size_t key_len = strlen(key);
    const char *key_pos = strstr(json, key);
    if (key_pos == NULL) {
        return -1;
    }

    const char *value_start = key_pos + (size_t)key_len;
    while (isspace((unsigned char)*value_start)) {
        value_start++;
    }
    if (*value_start++ != ':') {
        return -1;
    }
    while (*value_start != '\0' && isspace((unsigned char)*value_start)) {
        value_start++;
    }

    if (*value_start == '"') {
        value_start++;
        const char *value_end = strchr(value_start, '"');
        if (value_end == NULL) {
            return -1;
        }
        size_t len = (size_t)(value_end - value_start);
        if (len >= (size_t)max_len) {
            return -1;
        }
        memcpy(value, value_start, len);
        value[len] = '\0';
        return 0;
    } else {
        const char *value_end = value_start;
        while (*value_end != '\0' &&
               *value_end != ',' &&
               *value_end != '}' &&
               *value_end != ']' &&
               !isspace((unsigned char)*value_end)) {
            value_end++;
        }
        size_t len = (size_t)(value_end - value_start);
        if (len == 0U) {
            return -1;
        }
        if (len >= (size_t)max_len) {
            return -1;
        }
        memcpy(value, value_start, len);
        value[len] = '\0';
        return 0;
    }
}

static SystemConfig default_config(void) {
    return (SystemConfig){
        .power_save = DEFAULT_POWER_SAVE,
        .enable_charge = DEFAULT_ENABLE_CHARGE,
        .enable_mem_swap = DEFAULT_ENABLE_MEM_SWAP,
        .auto_start = DEFAULT_AUTO_START,
        .contrast = DEFAULT_CONTRAST,
        .auto_off_min = DEFAULT_AUTO_OFF_MIN,
        .calc_deg = DEFAULT_CALC_DEG,
        .calc_approx = DEFAULT_CALC_APPROX,
        .calc_pretty = DEFAULT_CALC_PRETTY,
        .calc_alpha_once = DEFAULT_CALC_ALPHA_ONCE
    };
}

void config_reset_to_default(void) {
    config_lock();
    g_config = default_config();
    g_config_flags &= CFG_SYNC;
    config_unlock();
}

void config_init(void) {
    config_reset_to_default();
    config_load();
}

static bool valid_display_digits(long n) {
    return n == 0 || n == 6 || n == 9 || n == 12 || n == 13;
}

// Opt in only on a single, literal true. Unlike the legacy value reader,
// do not confuse a quoted "true" with a boolean. An absent or malformed
// optional setting must not change the meaning of established key sequences.
static bool read_alpha_once(const char *json) {
    static const char key[] = "\"calc_alpha_once\"";
    const char *p = strstr(json, key);
    if (!p) return DEFAULT_CALC_ALPHA_ONCE;
    p += sizeof(key) - 1;
    if (strstr(p, key)) return false;
    while (isspace((unsigned char)*p)) ++p;
    if (*p++ != ':') return false;
    while (isspace((unsigned char)*p)) ++p;
    if (strncmp(p, "true", 4)) return false;
    p += 4;
    while (isspace((unsigned char)*p)) ++p;
    return *p == ',' || *p == '}';
}

/* A malformed or absent file may be replaced, but an unreadable one
 * may still be the newest valid generation. Keep those states separate. */
typedef enum { SLOT_VALID, SLOT_EMPTY, SLOT_UNREADABLE } SlotState;

static SlotState read_config_file(const char *path, SystemConfig *config, uint32_t *generation) {
    FRESULT res = f_open(&g_config_file, path, FA_READ);
    if (res != FR_OK) {
        return res == FR_NO_FILE || res == FR_NO_PATH ? SLOT_EMPTY : SLOT_UNREADABLE;
    }

    const FSIZE_t size = f_size(&g_config_file);
    const bool plausible = size > 0 && size < sizeof(g_config_io_buf);
    UINT bytes_read = 0;
    if (plausible) res = f_read(&g_config_file, g_config_io_buf, (UINT)size, &bytes_read);
    const FRESULT close_res = f_close(&g_config_file);
    if (res != FR_OK || close_res != FR_OK || (plausible && bytes_read != size)) {
        return SLOT_UNREADABLE;
    }
    if (!plausible || memchr(g_config_io_buf, '\0', bytes_read) != NULL) {
        return SLOT_EMPTY;
    }
    g_config_io_buf[bytes_read] = '\0';

    const char *json = g_config_io_buf;
    while (isspace((unsigned char)*json)) {
        ++json;
    }
    while (bytes_read > 0 && isspace((unsigned char)g_config_io_buf[bytes_read - 1])) {
        --bytes_read;
    }
    if (bytes_read < 2 || *json != '{' || g_config_io_buf[bytes_read - 1] != '}') {
        return SLOT_EMPTY;
    }

    char value[32];
    *generation = 0;
    bool versioned = find_json_value(json, "\"generation\"", value, sizeof(value)) == 0;
    if (!versioned && strstr(json, "\"generation\"") != NULL) {
        return SLOT_EMPTY;
    }
    if (versioned) {
        char *end = NULL;
        errno = 0;
        unsigned long number = strtoul(value, &end, 10);
        if (!isdigit((unsigned char)value[0]) || *end != '\0' ||
            errno == ERANGE || number > UINT32_MAX) {
            return SLOT_EMPTY;
        }
        *generation = (uint32_t)number;
    }

    unsigned fields = 0;
    unsigned core_fields = 0;
    /* Read the legacy field for config-format validation only. The UI is English. */
    if (find_json_value(json, "\"language\"", value, sizeof(value)) == 0) {
        char *end = NULL;
        (void)strtol(value, &end, 10);
        if (end == value || *end != '\0') {
            return SLOT_EMPTY;
        }
        ++fields;
        ++core_fields;
    }
    if (find_json_value(json, "\"power_save\"", value, sizeof(value)) == 0) {
        if (value[0] == '\0' || value[1] != '\0') {
            return SLOT_EMPTY;
        }
        char mode = value[0];
        config->power_save = (mode == ' ' || mode == 'S' || mode == 'L') ? mode : DEFAULT_POWER_SAVE;
        ++fields;
        ++core_fields;
    }
    if (find_json_value(json, "\"enable_charge\"", value, sizeof(value)) == 0) {
        if (strcmp(value, "true") != 0 && strcmp(value, "false") != 0) {
            return SLOT_EMPTY;
        }
        config->enable_charge = CONFIG_ENABLE_USB_CHARGING && strcmp(value, "true") == 0;
        ++fields;
        ++core_fields;
    }
    if (find_json_value(json, "\"enable_mem_swap\"", value, sizeof(value)) == 0) {
        if (strcmp(value, "true") != 0 && strcmp(value, "false") != 0) {
            return SLOT_EMPTY;
        }
        config->enable_mem_swap = strcmp(value, "true") == 0;
        ++fields;
        ++core_fields;
    }
    if (find_json_value(json, "\"auto_khicas\"", value, sizeof(value)) == 0) {
        if (strcmp(value, "true") != 0 && strcmp(value, "false") != 0) {
            return SLOT_EMPTY;
        }
        /* Legacy flag mapped gracefully to Calc auto-start */
        config->auto_start = (strcmp(value, "true") == 0) ? AUTO_START_CALC : AUTO_START_OFF;
        ++fields;
    } else if (strstr(json, "\"auto_khicas\"") != NULL) {
        return SLOT_EMPTY;
    }
    if (find_json_value(json, "\"auto_start\"", value, sizeof(value)) == 0) {
        char *end = NULL;
        long mode = strtol(value, &end, 10);
        if (end == value || *end != '\0' || mode < 0 || mode > 2) {
            return SLOT_EMPTY;
        }
        config->auto_start = (mode == AUTO_START_OFF) ? AUTO_START_OFF : AUTO_START_CALC;
        ++fields;
    } else if (strstr(json, "\"auto_start\"") != NULL) {
        return SLOT_EMPTY;
    }
    if (find_json_value(json, "\"contrast\"", value, sizeof(value)) == 0) {
        char *end = NULL;
        long c = strtol(value, &end, 10);
        if (end != value && *end == '\0' && c >= 20 && c <= 110) {
            config->contrast = (int)c;
        }
    }
    if (find_json_value(json, "\"auto_off_min\"", value, sizeof(value)) == 0) {
        char *end = NULL;
        long m = strtol(value, &end, 10);
        if (end != value && *end == '\0' && (m == 0 || m == 5 || m == 10 || m == 15)) {
            config->auto_off_min = (int)m;
        }
    }
    if (find_json_value(json, "\"calc_deg\"", value, sizeof(value)) == 0) {
        config->calc_deg = (strcmp(value, "true") == 0);
    }
    if (find_json_value(json, "\"calc_approx\"", value, sizeof(value)) == 0) {
        config->calc_approx = (strcmp(value, "true") == 0);
    }
    if (find_json_value(json, "\"calc_pretty\"", value, sizeof(value)) == 0) {
        config->calc_pretty = (strcmp(value, "true") == 0);
    }

    // Older configurations have neither field. A malformed optional
    // display preference must not invalidate the other system settings.
    if (find_json_value(json, "\"calc_digits\"", value, sizeof(value)) == 0) {
        char *end = NULL;
        long n = strtol(value, &end, 10);
        if (end != value && *end == '\0' && valid_display_digits(n))
            config->calc_digits = (uint8_t)n;
    }
    if (find_json_value(json, "\"calc_scientific\"", value, sizeof(value)) == 0)
        config->calc_scientific = strcmp(value, "true") == 0;
    config->calc_alpha_once = read_alpha_once(json);

    /* Legacy files may omit settings. Versioned files must contain the 4 core fields
     * (auto_khicas / auto_start are optional for full backward compatibility). */
    return fields != 0 && (!versioned || (core_fields == 4 && fields >= 4)) ? SLOT_VALID : SLOT_EMPTY;
}

static const char *const config_slots[] = {CONFIG_FILE_PATH, CONFIG_BACKUP_FILE_PATH};

static bool read_config_slots(SystemConfig *config, uint32_t *generation, int *latest_slot) {
    int slot = -1;
    uint32_t latest = 0;
    bool complete = true;
    for (int i = 0; i < 2; ++i) {
        SystemConfig candidate = default_config();
        uint32_t number;
        const SlotState state = read_config_file(config_slots[i], &candidate, &number);
        if (state == SLOT_VALID) {
            /* Adjacent generations differ by one, including after wraparound. */
            uint32_t distance = number - latest;
            if (slot < 0 || (distance != 0 && distance < UINT32_C(0x80000000))) {
                latest = number;
                slot = i;
                *config = candidate;
            }
        } else if (state == SLOT_UNREADABLE) {
            complete = false;
        }
    }
    if (complete && slot < 0) {
        /* Recover the old rename protocol only if neither normal slot is valid.
         * A read failure on the only possible snapshot still blocks writes. */
        SystemConfig candidate = default_config();
        uint32_t number;
        const SlotState state = read_config_file(CONFIG_TMP_FILE_PATH, &candidate, &number);
        if (state == SLOT_VALID) {
            latest = number;
            *config = candidate;
        } else if (state == SLOT_UNREADABLE) {
            complete = false;
        }
    }
    *latest_slot = slot;
    *generation = latest;
    return complete;
}

void config_load(void) {
    if (!SystemFSIsMounted()) return;

    config_lock();
    SystemConfig config = default_config();
    uint32_t generation;
    int slot;
    const bool complete = read_config_slots(&config, &generation, &slot);
    g_config = config;
    g_last_generation = generation;
    g_last_slot = slot;
    g_config_flags &= CFG_SYNC;
    if (complete) g_config_flags |= CFG_KNOWN;
    config_unlock();
}

static void merge_config_edits(SystemConfig *cfg, uint16_t flags) {
    if (flags & CFG_POWER) cfg->power_save = g_config.power_save;
    if (flags & CFG_CHARGE) cfg->enable_charge = g_config.enable_charge;
    if (flags & CFG_SWAP) cfg->enable_mem_swap = g_config.enable_mem_swap;
    if (flags & CFG_START) cfg->auto_start = g_config.auto_start;
    if (flags & CFG_CONTRAST) cfg->contrast = g_config.contrast;
    if (flags & CFG_OFF) cfg->auto_off_min = g_config.auto_off_min;
    if (flags & CFG_DEG) cfg->calc_deg = g_config.calc_deg;
    if (flags & CFG_APPROX) cfg->calc_approx = g_config.calc_approx;
    if (flags & CFG_PRETTY) cfg->calc_pretty = g_config.calc_pretty;
    if (flags & CFG_DIGITS) cfg->calc_digits = g_config.calc_digits;
    if (flags & CFG_SCI) cfg->calc_scientific = g_config.calc_scientific;
    if (flags & CFG_ALPHA) cfg->calc_alpha_once = g_config.calc_alpha_once;
}

void config_save(void) {
    if (!SystemFSIsMounted()) {
        return;
    }

    config_lock();
    if (!g_config.dirty) {
        config_unlock();
        return;
    }

    /* A failed save may be visible in FTL before its journal is durable. */
    if ((g_config_flags & CFG_SYNC) && ll_flash_sync() != 0) {
        config_unlock();
        return;
    }
    uint32_t generation = g_last_generation;
    int slot = g_last_slot;
    SystemConfig merged;
    const SystemConfig *out = &g_config;
    if (!(g_config_flags & CFG_KNOWN)) {
        merged = default_config();
        if (!read_config_slots(&merged, &generation, &slot)) {
            config_unlock();
            return;
        }
        merge_config_edits(&merged, g_config_flags);
        // Keep the session settings shown at boot (and their hardware effects)
        // stable. Until a clean boot, re-merge only fresh edits on every save.
        out = &merged;
    }

    bool persist_charge = false;
#if CONFIG_ENABLE_USB_CHARGING
    persist_charge = out->enable_charge;
#endif

    int json_len = snprintf(
        g_config_io_buf,
        sizeof(g_config_io_buf),
        "{\n"
        "  \"generation\": %" PRIu32 ",\n"
        "  \"language\": 0,\n" /* Compatibility with older firmware. */
        "  \"power_save\": \"%c\",\n"
        "  \"enable_charge\": %s,\n"
        "  \"enable_mem_swap\": %s,\n"
        "  \"auto_start\": %d,\n"
        "  \"contrast\": %d,\n"
        "  \"auto_off_min\": %d,\n"
        "  \"calc_deg\": %s,\n"
        "  \"calc_approx\": %s,\n"
        "  \"calc_pretty\": %s,\n"
        "  \"calc_digits\": %u,\n"
        "  \"calc_scientific\": %s%s\n"
        "}\n",
        generation + 1U,
        out->power_save,
        persist_charge ? "true" : "false",
        out->enable_mem_swap ? "true" : "false",
        out->auto_start,
        out->contrast,
        out->auto_off_min,
        out->calc_deg ? "true" : "false",
        out->calc_approx ? "true" : "false",
        out->calc_pretty ? "true" : "false",
        (unsigned)out->calc_digits,
        out->calc_scientific ? "true" : "false",
        out->calc_alpha_once ? ",\n  \"calc_alpha_once\": true" : ""
    );

    if (json_len <= 0 || (size_t)json_len >= sizeof(g_config_io_buf)) {
        config_unlock();
        return;
    }

    /* Rewrite the inactive slot while leaving the latest valid file intact. */
    int next_slot = (slot == 0) ? 1 : 0;
    const char *path = config_slots[next_slot];
    g_config_flags |= CFG_SYNC;
    FRESULT res = f_open(&g_config_file, path, FA_CREATE_ALWAYS | FA_WRITE);
    if (res != FR_OK) {
        config_unlock();
        return;
    }

    UINT bytes_written = 0;
    res = f_write(&g_config_file, g_config_io_buf, (UINT)json_len, &bytes_written);
    if (res == FR_OK && bytes_written == (UINT)json_len) {
        res = f_sync(&g_config_file);
    }
    FRESULT close_res = f_close(&g_config_file);

    if (res == FR_OK && close_res == FR_OK && bytes_written == (UINT)json_len) {
        g_config_flags &= ~(CFG_SYNC | CFG_EDITS);
        g_config.dirty = false;
        g_last_generation = generation + 1U;
        g_last_slot = next_slot;
    }
    config_unlock();
}

void config_flush_if_dirty(void) {
    config_save();
}

SystemConfig *config_get(void) {
    return &g_config;
}

char config_get_power_save(void) {
    config_lock();
    char v = g_config.power_save;
    config_unlock();
    return v;
}

void config_set_power_save(char mode) {
    if (mode != ' ' && mode != 'S' && mode != 'L') {
        return;
    }
    config_lock();
    if (g_config.power_save != mode) {
        g_config.power_save = mode;
        g_config_flags |= CFG_POWER;
        g_config.dirty = true;
    }
    config_unlock();
}

bool config_get_enable_charge(void) {
#if CONFIG_ENABLE_USB_CHARGING
    config_lock();
    bool v = g_config.enable_charge;
    config_unlock();
    return v;
#else
    return false;
#endif
}

void config_set_enable_charge(bool enable) {
#if CONFIG_ENABLE_USB_CHARGING
    config_lock();
    if (g_config.enable_charge != enable) {
        g_config.enable_charge = enable;
        g_config_flags |= CFG_CHARGE;
        g_config.dirty = true;
    }
    config_unlock();
#else
    (void)enable;
    config_lock();
    g_config.enable_charge = false;
    g_config.charging = false;
    config_unlock();
    (void)ll_charge_enable(false);
#endif
}

bool config_get_charging(void) {
#if CONFIG_ENABLE_USB_CHARGING
    config_lock();
    bool v = g_config.charging;
    config_unlock();
    return v;
#else
    return false;
#endif
}

void config_set_charging(bool charging) {
    config_lock();
#if CONFIG_ENABLE_USB_CHARGING
    g_config.charging = charging;
#else
    (void)charging;
    g_config.charging = false;
#endif
    config_unlock();
}

bool config_get_enable_mem_swap(void) {
    config_lock();
    bool v = g_config.enable_mem_swap;
    config_unlock();
    return v;
}

void config_set_enable_mem_swap(bool enable) {
    config_lock();
    if (g_config.enable_mem_swap != enable) {
        g_config.enable_mem_swap = enable;
        g_config_flags |= CFG_SWAP;
        g_config.dirty = true;
    }
    config_unlock();
}

int config_get_auto_start(void) {
    config_lock();
    int v = g_config.auto_start;
    config_unlock();
    return v;
}

void config_set_auto_start(int mode) {
    int normalized = (mode == AUTO_START_OFF) ? AUTO_START_OFF : AUTO_START_CALC;
    config_lock();
    if (g_config.auto_start != normalized) {
        g_config.auto_start = normalized;
        g_config_flags |= CFG_START;
        g_config.dirty = true;
    }
    config_unlock();
}

int config_get_contrast(void) {
    config_lock();
    int v = g_config.contrast;
    config_unlock();
    return v;
}

void config_set_contrast(int contrast) {
    if (contrast < 20) contrast = 20;
    if (contrast > 110) contrast = 110;
    config_lock();
    if (g_config.contrast != contrast) {
        g_config.contrast = contrast;
        g_config_flags |= CFG_CONTRAST;
        g_config.dirty = true;
    }
    config_unlock();
}

int config_get_auto_off_min(void) {
    config_lock();
    int v = g_config.auto_off_min;
    config_unlock();
    return v;
}

void config_set_auto_off_min(int minutes) {
    if (minutes != 0 && minutes != 5 && minutes != 10 && minutes != 15) {
        return;
    }
    config_lock();
    if (g_config.auto_off_min != minutes) {
        g_config.auto_off_min = minutes;
        g_config_flags |= CFG_OFF;
        g_config.dirty = true;
    }
    config_unlock();
}

bool config_get_calc_deg(void) {
    config_lock();
    bool v = g_config.calc_deg;
    config_unlock();
    return v;
}

void config_set_calc_deg(bool deg) {
    config_lock();
    if (g_config.calc_deg != deg) {
        g_config.calc_deg = deg;
        g_config_flags |= CFG_DEG;
        g_config.dirty = true;
    }
    config_unlock();
}

bool config_get_calc_approx(void) {
    config_lock();
    bool v = g_config.calc_approx;
    config_unlock();
    return v;
}

void config_set_calc_approx(bool approx) {
    config_lock();
    if (g_config.calc_approx != approx) {
        g_config.calc_approx = approx;
        g_config_flags |= CFG_APPROX;
        g_config.dirty = true;
    }
    config_unlock();
}

uint8_t config_get_calc_digits(void) {
    config_lock();
    uint8_t value = g_config.calc_digits;
    config_unlock();
    return value;
}

bool config_get_calc_scientific(void) {
    config_lock();
    bool value = g_config.calc_scientific;
    config_unlock();
    return value;
}

void config_set_calc_display(uint8_t digits, bool scientific) {
    if (!valid_display_digits(digits)) return;
    config_lock();
    if (g_config.calc_digits != digits || g_config.calc_scientific != scientific) {
        if (g_config.calc_digits != digits) g_config_flags |= CFG_DIGITS;
        if (g_config.calc_scientific != scientific) g_config_flags |= CFG_SCI;
        g_config.calc_digits = digits;
        g_config.calc_scientific = scientific;
        g_config.dirty = true;
    }
    config_unlock();
}

bool config_get_calc_alpha_once(void) {
    config_lock();
    bool v = g_config.calc_alpha_once;
    config_unlock();
    return v;
}

void config_set_calc_alpha_once(bool once) {
    config_lock();
    if (g_config.calc_alpha_once != once) {
        g_config.calc_alpha_once = once;
        g_config_flags |= CFG_ALPHA;
        g_config.dirty = true;
    }
    config_unlock();
}

bool config_get_calc_pretty(void) {
    config_lock();
    bool v = g_config.calc_pretty;
    config_unlock();
    return v;
}

void config_set_calc_pretty(bool pretty) {
    config_lock();
    if (g_config.calc_pretty != pretty) {
        g_config.calc_pretty = pretty;
        g_config_flags |= CFG_PRETTY;
        g_config.dirty = true;
    }
    config_unlock();
}
