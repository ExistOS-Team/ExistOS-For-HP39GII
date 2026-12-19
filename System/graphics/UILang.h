#pragma once
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
extern bool ui_language_zh;
#ifdef __cplusplus
}
#endif
#define UI_TR(en,zh) (ui_language_zh ? ("\x1f" zh) : (en))
