#include "SystemConfig.h"
#include "UI_Config.h"
#include "SystemFs.h"
#include "filesystem/fatfs/ff.h"
#include "sys_llapi.h"
#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef CONFIG_ENABLE_USB_CHARGING
#define CONFIG_ENABLE_USB_CHARGING 0
#endif

static SystemConfig g_config = {0};
static SemaphoreHandle_t g_config_mutex = NULL;
static StaticSemaphore_t g_config_mutex_buf;
/* Keep large FIL (~2.1 KB) and JSON buffers off small FreeRTOS task stacks */
static FIL g_config_file;
static char g_config_io_buf[1024];

static void config_lock(void) {
    if (g_config_mutex == NULL) {
        g_config_mutex = xSemaphoreCreateMutexStatic(&g_config_mutex_buf);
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

    char search_key[64];
    int key_len = snprintf(search_key, sizeof(search_key), "\"%s\":", key);
    if (key_len <= 0 || (size_t)key_len >= sizeof(search_key)) {
        return -1;
    }

    const char *key_pos = strstr(json, search_key);
    if (key_pos == NULL) {
        return -1;
    }

    const char *value_start = key_pos + (size_t)key_len;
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
            len = (size_t)(max_len - 1);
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
            len = (size_t)(max_len - 1);
        }
        memcpy(value, value_start, len);
        value[len] = '\0';
        return 0;
    }
}

void config_reset_to_default(void) {
    config_lock();
    g_config.language = DEFAULT_LANGUAGE;
    g_config.power_save = DEFAULT_POWER_SAVE;
    g_config.enable_charge = DEFAULT_ENABLE_CHARGE;
    g_config.charging = false;
    g_config.enable_mem_swap = DEFAULT_ENABLE_MEM_SWAP;
    g_config.mem_swap = false;
    g_config.dirty = false;
    config_unlock();
}

void config_init(void) {
    config_reset_to_default();
    config_load();
}

void config_load(void) {
    if (!SystemFSIsMounted()) {
        return;
    }

    config_lock();
    FRESULT res = f_open(&g_config_file, CONFIG_FILE_PATH, FA_READ);
    if (res != FR_OK) {
        config_unlock();
        return;
    }

    UINT bytes_read = 0;
    res = f_read(&g_config_file, g_config_io_buf, sizeof(g_config_io_buf) - 1U, &bytes_read);
    (void)f_close(&g_config_file);

    if (res != FR_OK) {
        config_unlock();
        return;
    }
    g_config_io_buf[bytes_read] = '\0';

    char value[32];

    if (find_json_value(g_config_io_buf, "language", value, (int)sizeof(value)) == 0) {
        int lang = atoi(value);
        g_config.language = (lang == UI_LANG_EN || lang == UI_LANG_CN) ? lang : DEFAULT_LANGUAGE;
    }

    if (find_json_value(g_config_io_buf, "power_save", value, (int)sizeof(value)) == 0) {
        char ps = value[0];
        g_config.power_save = (ps == ' ' || ps == 'S' || ps == 'L') ? ps : DEFAULT_POWER_SAVE;
    }

    if (find_json_value(g_config_io_buf, "enable_charge", value, (int)sizeof(value)) == 0) {
#if CONFIG_ENABLE_USB_CHARGING
        g_config.enable_charge = (strcmp(value, "true") == 0);
#else
        g_config.enable_charge = false;
#endif
    }

    if (find_json_value(g_config_io_buf, "enable_mem_swap", value, (int)sizeof(value)) == 0) {
        g_config.enable_mem_swap = (strcmp(value, "true") == 0);
    }

    g_config.dirty = false;
    config_unlock();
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

    bool persist_charge = false;
#if CONFIG_ENABLE_USB_CHARGING
    persist_charge = g_config.enable_charge;
#endif

    int json_len = snprintf(
        g_config_io_buf,
        sizeof(g_config_io_buf),
        "{\n"
        "  \"language\": %d,\n"
        "  \"power_save\": \"%c\",\n"
        "  \"enable_charge\": %s,\n"
        "  \"enable_mem_swap\": %s\n"
        "}\n",
        g_config.language,
        g_config.power_save,
        persist_charge ? "true" : "false",
        g_config.enable_mem_swap ? "true" : "false"
    );

    if (json_len <= 0 || (size_t)json_len >= sizeof(g_config_io_buf)) {
        config_unlock();
        return;
    }

    /* Atomic save: write temp file -> sync -> close -> replace target */
    FRESULT res = f_open(&g_config_file, CONFIG_TMP_FILE_PATH, FA_CREATE_ALWAYS | FA_WRITE);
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

    if (res != FR_OK || close_res != FR_OK || bytes_written != (UINT)json_len) {
        (void)f_unlink(CONFIG_TMP_FILE_PATH);
        config_unlock();
        return;
    }

    (void)f_unlink(CONFIG_FILE_PATH);
    res = f_rename(CONFIG_TMP_FILE_PATH, CONFIG_FILE_PATH);
    if (res == FR_OK) {
        g_config.dirty = false;
        ll_flash_sync();
    } else {
        (void)f_unlink(CONFIG_TMP_FILE_PATH);
    }
    config_unlock();
}

SystemConfig *config_get(void) {
    return &g_config;
}

int config_get_language(void) {
    config_lock();
    int v = g_config.language;
    config_unlock();
    return v;
}

void config_set_language(int lang) {
    if (lang != UI_LANG_EN && lang != UI_LANG_CN) {
        return;
    }
    bool changed = false;
    config_lock();
    if (g_config.language != lang) {
        g_config.language = lang;
        g_config.dirty = true;
        changed = true;
    }
    config_unlock();
    if (changed) {
        config_save();
    }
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
    bool changed = false;
    config_lock();
    if (g_config.power_save != mode) {
        g_config.power_save = mode;
        g_config.dirty = true;
        changed = true;
    }
    config_unlock();
    if (changed) {
        config_save();
    }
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
    bool changed = false;
    config_lock();
    if (g_config.enable_charge != enable) {
        g_config.enable_charge = enable;
        g_config.dirty = true;
        changed = true;
    }
    config_unlock();
    if (changed) {
        config_save();
    }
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
    /* Transient runtime status: do NOT trigger flash wear via config_save() */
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
    bool changed = false;
    config_lock();
    if (g_config.enable_mem_swap != enable) {
        g_config.enable_mem_swap = enable;
        g_config.dirty = true;
        changed = true;
    }
    config_unlock();
    if (changed) {
        config_save();
    }
}
