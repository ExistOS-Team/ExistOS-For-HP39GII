#pragma once
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
extern bool ui_language_zh;
#ifdef __cplusplus
}
__attribute__((noinline)) inline const char *ui_tr_pick(const char *s) {
    if (!ui_language_zh) return s;
    while (*s++) {}
    return s;
}
#else
static inline const char *ui_tr_pick(const char *s) {
    if (!ui_language_zh) return s;
    while (*s++) {}
    return s;
}
#endif
#define UI_TR(en,zh) ui_tr_pick(en "\0\x1f" zh)
