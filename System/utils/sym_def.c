#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "basic_api.h"

/* Retain API/libc symbols in ExistOS.sys symbol table without executable branch stubs */
static const void * const g_exported_syms[] __attribute__((used)) = {
    (const void *)api_vram_initialize,
    (const void *)api_vram_get_current,
    (const void *)api_vram_flush,
    (const void *)api_vram_clear,
    (const void *)api_vram_put_char,
    (const void *)api_vram_put_string,
    (const void *)api_vram_set_pixel,
    (const void *)api_vram_draw_HLine,
    (const void *)api_vram_draw_VLine,
    (const void *)api_vram_draw_line,
    (const void *)api_vram_fill_rect,
    (const void *)api_get_key,
    (const void *)snprintf,
    (const void *)remove,
    (const void *)rename,
    (const void *)strrchr,
    (const void *)atof,
    (const void *)strstr,
    (const void *)strcasecmp,
    (const void *)strdup,
};
